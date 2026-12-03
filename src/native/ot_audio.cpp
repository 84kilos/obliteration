#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "ot_audio.h"
#include "render_profile.h"

namespace OtAudio {
using Byte=unsigned char;
struct Clip {uint32_t offset,size,rate;uint16_t channels,block;};
enum class Bus:uint16_t { PlayerEffects, Receiver, RyuVoice, Contact };
struct Cue {uint16_t action,frame,id,clip;Bus bus;uint8_t takes,oneIn;float gain;};
static_assert(sizeof(Clip)==16&&sizeof(Cue)==16);
static constexpr std::array<uint16_t,123> actions{
    1218,1210,1212,1216,1178,1286,1288,1278,3056,4107,4106,4109,4108,4101,4102,4103,4104,4105,
    1448,1452,1344,1346,1350,1428,1472,1348,1000,1001,1002,1003,1004,1005,1424,1474,1214,1180,1280,2178,2180,1290,
    1450,1462,1464,1454,1456,1202,1204,2202,2204,1476,
    1198,1200,1182,1184,1352,2198,2200,2182,2184,1438,1440,1366,1368,1430,1432,1358,1360,1426,1470,1446,1370,1480,1482,2478,2480,3478,3480,4478,5478,5480,501,503,505,511,6501,
    6525,6526,6502,6503,6570,6572,6574,6576,6577,6578,6579,
    6600,6601,6602,6603,6604,6605,6606,6607,6608,6609,6610,
    6611,6612,6613,6614,6615,6616,6617,6618,6619,6620,
    6621,6622,6623,6624,6625,6626
};
static constexpr size_t requiredTimelineCount=13;
struct AudioData {
    std::vector<Byte> bytes;
    std::vector<Clip> clips;
    std::vector<uint16_t> lastTake;
    std::array<std::array<std::vector<Cue>,2>,actions.size()> timelines;
    Cue cut{};
};
static AudioData data;
struct ChainLoop {
    std::vector<Byte> bytes;
    Clip clip{};
    uint32_t begin=0,length=0;
};
static ChainLoop chainLoop;
static Logger logMessage=nullptr;
static HMODULE module=nullptr;
static IXAudio2* engine=nullptr;
static IXAudio2MasteringVoice* master=nullptr;
static bool playing=false;
static bool ryuSpeaking=false;
static std::minstd_rand takeRandom,cueRandom;
struct Voice {
    IXAudio2SourceVoice* voice=nullptr;
    uint64_t owner=0;
    Bus bus=Bus::PlayerEffects;
    float gain=0;
    unsigned chainsawSlot=64;
    uint64_t heartbeat=0,release=0;
};
static std::array<Voice,24> voices;

template<class T> static T read(const Byte* bytes){
    T value;
    std::memcpy(&value,bytes,sizeof(value));
    return value;
}
static unsigned samplesPerBlock(const Clip& clip){
    return 2+2*(clip.block-7*clip.channels)/clip.channels;
}
static bool loadChainsaw(std::vector<Byte> bytes){
    constexpr uint32_t header=20;
    if(bytes.size()<=header||memcmp(bytes.data(),"SOL1",4))return false;
    Clip clip{header,static_cast<uint32_t>(bytes.size()-header),read<uint32_t>(bytes.data()+4),
              read<uint16_t>(bytes.data()+8),read<uint16_t>(bytes.data()+10)};
    const auto begin=read<uint32_t>(bytes.data()+12),length=read<uint32_t>(bytes.data()+16);
    if(clip.rate<8000||clip.rate>65535||!clip.channels||clip.channels>2||
       clip.block<=7*clip.channels||clip.size%clip.block)return false;
    const auto blockSamples=samplesPerBlock(clip);
    const auto total=(clip.size/clip.block)*blockSamples;
    if(!length||begin>=total||length!=total-begin||begin%blockSamples||length%blockSamples)return false;
    chainLoop={std::move(bytes),clip,begin,length};
    return true;
}
static bool load(std::vector<Byte> bytes){
    if(bytes.size()<12)return false;
    const bool legacy=std::memcmp(bytes.data(),"SOA1",4)==0;
    const bool conditional=std::memcmp(bytes.data(),"SOA3",4)==0;
    if(!legacy&&!conditional&&std::memcmp(bytes.data(),"SOA2",4))return false;
    const auto clipCount=read<uint32_t>(bytes.data()+4),cueCount=read<uint32_t>(bytes.data()+8);
    if(!clipCount||clipCount>256||!cueCount||cueCount>768)return false;
    size_t next=12+sizeof(Clip)*clipCount+sizeof(Cue)*cueCount;
    if(next>bytes.size())return false;
    AudioData parsed;
    for(unsigned i=0;i<clipCount;++i){
        const auto clip=read<Clip>(bytes.data()+12+sizeof(Clip)*i);
        if(clip.offset!=next||!clip.size||clip.size>bytes.size()-next||
           clip.rate<8000||clip.rate>65535||!clip.channels||clip.channels>2||
           clip.block<=7*clip.channels||clip.size%clip.block||
           samplesPerBlock(clip)<32||samplesPerBlock(clip)>512)return false;
        next+=clip.size;
        parsed.clips.push_back(clip);
    }
    if(next!=bytes.size())return false;
    for(unsigned i=0;i<cueCount;++i){
        auto cue=read<Cue>(bytes.data()+12+sizeof(Clip)*clipCount+sizeof(Cue)*i);
        const auto action=std::find(actions.begin(),actions.end(),cue.action);
        if((!conditional&&cue.oneIn)||cue.oneIn==1)return false;
        if(legacy){
            if(cue.takes||cue.bus>Bus::Receiver)return false;
            cue.takes=1;
        }
        if(cue.bus>Bus::Contact||!cue.takes||cue.takes>8||cue.clip+cue.takes>clipCount||
           !std::isfinite(cue.gain)||cue.gain<=0||cue.gain>2)return false;
        if(!cue.action){
            if(cue.frame||cue.bus!=Bus::Contact||cue.id!=0x147||cue.oneIn||parsed.cut.takes)return false;
            parsed.cut=cue;
            continue;
        }
        if(action==actions.end()||!cue.frame||cue.frame>200)return false;
        const auto role=cue.bus==Bus::Receiver||cue.bus==Bus::Contact?1:0;
        auto& timeline=parsed.timelines[action-actions.begin()][role];
        if(!timeline.empty()&&timeline.back().frame>cue.frame)return false;
        timeline.push_back(cue);
    }
    // Existing packs contain complete sword/right-arm pairs. The new knee
    // cues are optional and several of their source phases use one actor.
    for(size_t i=0;i<requiredTimelineCount;++i){
        const auto& roles=parsed.timelines[i];
        if(roles[0].empty()||roles[1].empty())return false;
    }
    parsed.lastTake.resize(clipCount,UINT16_MAX);
    parsed.bytes=std::move(bytes);
    data=std::move(parsed);
    return true;
}
static bool startOutput(float volume){
    module=LoadLibraryExW(L"xaudio2_9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!module)return false;
    const auto symbol=GetProcAddress(module,"XAudio2Create");
    using Create=HRESULT(WINAPI*)(IXAudio2**,UINT32,XAUDIO2_PROCESSOR);
    Create create=nullptr;
    static_assert(sizeof(create)==sizeof(symbol));
    std::memcpy(&create,&symbol,sizeof(create));
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HRESULT result=apartment;
    // XAUDIO2_USE_DEFAULT_PROCESSOR for the system XAudio 2.9 DLL.
    if(SUCCEEDED(apartment)||apartment==RPC_E_CHANGED_MODE)
        result=create?create(&engine,0,static_cast<XAUDIO2_PROCESSOR>(0)):E_NOINTERFACE;
    if(SUCCEEDED(result))
        result=engine->CreateMasteringVoice(&master,XAUDIO2_DEFAULT_CHANNELS,XAUDIO2_DEFAULT_SAMPLERATE,
                                            0,nullptr,nullptr,AudioCategory_GameEffects);
    if(SUCCEEDED(result))result=master->SetVolume(volume);
    if(FAILED(result)){
        char line[120];
        std::snprintf(line,sizeof(line),"OT audio output initialization failed: 0x%08lx",
                      static_cast<unsigned long>(result));
        if(logMessage)logMessage(line);
        shutdown();
    }else{
        engine->StopEngine();
    }
    if(SUCCEEDED(apartment))CoUninitialize();
    return SUCCEEDED(result);
}
static std::vector<Byte> readAudio(const std::wstring& path,LONGLONG limit){
    HANDLE file=CreateFileW(path.c_str(),
                             GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return {};
    LARGE_INTEGER size{};
    DWORD count=0;
    std::vector<Byte> bytes;
    if(GetFileSizeEx(file,&size)&&size.QuadPart>=12&&size.QuadPart<=limit){
        bytes.resize(static_cast<size_t>(size.QuadPart));
        if(!ReadFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)||
           count!=bytes.size())bytes.clear();
    }
    CloseHandle(file);
    return bytes;
}
void initialize(const wchar_t* directory,Logger logger){
    logMessage=logger;
    const std::wstring root(directory);
    const auto volume=std::min(100u,GetPrivateProfileIntW(L"Combat",L"OtAudioVolume",65,
                                                         (root+L"\\Obliteration.ini").c_str()));
    if(!volume)return;
    auto bytes=readAudio(root+L"\\ObliterationCombatData\\dragon-sword-ot.soa",8*1024*1024);
    if(bytes.empty())return;
    if(!load(std::move(bytes))||!startOutput(volume/100.0f)){
        logger("Imported OT audio unavailable. Native audio retained.");
        return;
    }
    const auto seed=static_cast<unsigned>(GetTickCount64());
    takeRandom.seed(seed);
    cueRandom.seed(seed^0xa83d519bu);
    auto motor=readAudio(root+L"\\ObliterationCombatData\\arioch-motor.sol",512*1024);
    if(!motor.empty()&&!loadChainsaw(std::move(motor)))logger("Arioch audio: invalid chainsaw loop.");
    logger("Imported Dragon Sword OT audio enabled.");
}
static void destroy(Voice& entry){
    entry.voice->DestroyVoice();
    entry={};
}
static float mixedGain(const Voice& voice){
    if(voice.bus==Bus::RyuVoice)return voice.gain;
    if(voice.bus==Bus::Receiver)return voice.gain*(ryuSpeaking?0.32f:0.48f);
    if(voice.bus==Bus::Contact)return voice.gain*0.50f;
    return voice.gain*0.80f;
}
static void updateMix(){
    const bool active=std::any_of(voices.begin(),voices.end(),[](const Voice& entry){
        return entry.voice&&entry.bus==Bus::RyuVoice;
    });
    if(active==ryuSpeaking)return;
    ryuSpeaking=active;
    for(auto& entry:voices)
        if(entry.voice&&entry.bus==Bus::Receiver)entry.voice->SetVolume(mixedGain(entry));
}
void update(){
    if(!playing)return;
    RenderProfile::Scope profile(RenderProfile::AudioPlayback);
    bool active=false;
    const auto now=GetTickCount64();
    for(auto& entry:voices){
        if(!entry.voice)continue;
        if(entry.chainsawSlot<64){
            if(!entry.release&&now-entry.heartbeat>150)entry.release=now;
            if(entry.release){
                // The source stop program carries a 20-frame release.
                constexpr uint64_t releaseMilliseconds=334;
                const auto elapsed=now-entry.release;
                if(elapsed>=releaseMilliseconds){destroy(entry);continue;}
                entry.voice->SetVolume(mixedGain(entry)*(1.0f-float(elapsed)/releaseMilliseconds));
            }
        }
        XAUDIO2_VOICE_STATE state{};
        entry.voice->GetState(&state,XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if(!state.BuffersQueued)destroy(entry);
        else active=true;
    }
    updateMix();
    if(!active){engine->StopEngine();playing=false;}
}
void cancel(uint64_t owner){
    for(auto& entry:voices)
        if(entry.voice&&entry.chainsawSlot>=64&&entry.owner==owner)destroy(entry);
    update();
}
void shutdown(){
    for(auto& entry:voices)
        if(entry.voice)destroy(entry);
    if(master){master->DestroyVoice();master=nullptr;}
    if(engine){engine->Release();engine=nullptr;}
    if(module){FreeLibrary(module);module=nullptr;}
    playing=false;
    ryuSpeaking=false;
    chainLoop={};
}
static unsigned selectClip(const Cue& cue){
    if(cue.takes==1)return cue.clip;
    const auto last=data.lastTake[cue.clip];
    const bool skipLast=last<cue.takes;
    const auto candidate=std::uniform_int_distribution<unsigned>(0,cue.takes-1-skipLast)(takeRandom);
    return cue.clip+candidate+(skipLast&&candidate>=last);
}
static bool playVoice(const Cue& cue,uint64_t owner,const Clip& clip,const Byte* bytes,unsigned slot=64){
    const auto entry=std::find_if(voices.begin(),voices.end(),[](const Voice& voice){return !voice.voice;});
    if(entry==voices.end())return false;
    RenderProfile::Scope profile(RenderProfile::AudioPlayback);
    struct Format {WAVEFORMATEX wave;WORD samples,coefficients;ADPCMCOEFSET table[7];};
    static_assert(sizeof(Format)==50);
    const auto samples=static_cast<WORD>(samplesPerBlock(clip));
    const Format format{{WAVE_FORMAT_ADPCM,clip.channels,clip.rate,clip.rate*clip.block/samples,
                         clip.block,4,32},samples,7,
                        {{256,0},{512,-256},{0,0},{192,64},{240,0},{460,-208},{392,-232}}};
    if(FAILED(engine->CreateSourceVoice(&entry->voice,&format.wave,XAUDIO2_VOICE_NOPITCH,1.0f)))return false;
    entry->owner=owner;
    entry->bus=cue.bus;
    entry->gain=cue.gain;
    entry->chainsawSlot=slot;
    if(slot<64)entry->heartbeat=GetTickCount64();
    if(cue.bus==Bus::RyuVoice)entry->gain*=cue.id==78||cue.id==71?1.40f:1.15f;
    XAUDIO2_BUFFER buffer{};
    buffer.Flags=XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes=clip.size;
    buffer.pAudioData=bytes+clip.offset;
    if(slot<64){
        buffer.LoopBegin=chainLoop.begin;
        buffer.LoopLength=chainLoop.length;
        buffer.LoopCount=XAUDIO2_LOOP_INFINITE;
    }
    if(FAILED(entry->voice->SetVolume(mixedGain(*entry)))||FAILED(entry->voice->SubmitSourceBuffer(&buffer))||
       FAILED(entry->voice->Start())||(!playing&&FAILED(engine->StartEngine()))){
        destroy(*entry);
        return false;
    }
    playing=true;
    updateMix();
    return true;
}
void sustainChainsaw(unsigned slot,uint64_t generation){
    if(!engine||chainLoop.bytes.empty()||slot>=64)return;
    for(auto& entry:voices)if(entry.voice&&entry.chainsawSlot==slot){
        if(entry.owner!=generation){destroy(entry);break;}
        entry.heartbeat=GetTickCount64();
        if(entry.release){entry.release=0;entry.voice->SetVolume(mixedGain(entry));}
        return;
    }
    const Cue cue{0,0,1622,0,Bus::PlayerEffects,1,0,1.0f};
    playVoice(cue,generation,chainLoop.clip,chainLoop.bytes.data(),slot);
}
void stopChainsaw(unsigned slot,bool playRelease){
    if(!playing||slot>=64)return;
    for(auto& entry:voices)if(entry.voice&&entry.chainsawSlot==slot&&!entry.release){
        entry.release=GetTickCount64();
        if(playRelease){
            std::size_t cue=0;
            advance(6620,1,1,0,cue);
        }
        return;
    }
}
void stopChainsaws(){
    if(!playing)return;
    for(auto& entry:voices)if(entry.voice&&entry.chainsawSlot<64)destroy(entry);
}
static void enqueue(const Cue& cue,unsigned action,unsigned role,unsigned frame,uint64_t owner){
    const auto clip=selectClip(cue);
    const bool queued=playVoice(cue,owner,data.clips[clip],data.bytes.data());
    if(queued)data.lastTake[cue.clip]=static_cast<uint16_t>(clip-cue.clip);
    char line[160];
    const bool wounded=(action>=1000&&action<=1005)||(action>=6600&&action<=6626);
    const auto channel=wounded?"Wounded attack":action?"OT":"Wound";
    std::snprintf(line,sizeof(line),"%s audio: action=%u role=%u frame=%u cue=%u queued=%u take=%u/%u bus=%u",
                  channel,action,role,frame,cue.id,queued?1u:0u,clip-cue.clip+1,cue.takes,
                  static_cast<unsigned>(cue.bus));
    logMessage(line);
}
void advance(unsigned action,unsigned role,float frame,uint64_t owner,size_t& next,unsigned firstFrame){
    if(!engine||role>1||!std::isfinite(frame)||frame<1)return;
    const auto entry=std::find(actions.begin(),actions.end(),action);
    if(entry==actions.end())return;
    const auto& timeline=data.timelines[entry-actions.begin()][role];
    while(next<timeline.size()&&frame>=timeline[next].frame){
        const auto& cue=timeline[next++];
        if(cue.frame>=firstFrame&&
           (!cue.oneIn||std::uniform_int_distribution<unsigned>(0,cue.oneIn-1)(cueRandom)==0))
            enqueue(cue,action,role,cue.frame,owner);
    }
}
void sever(unsigned action,unsigned frame,uint64_t owner){
    const bool hasPairedContact=action==1344||action==1346||action==1348||action==1350||
        action==1428||action==1472||action==1424||action==1474;
    if(hasPairedContact){
        const auto entry=std::find(actions.begin(),actions.end(),action);
        const auto& cues=data.timelines[entry-actions.begin()][1];
        if(std::any_of(cues.begin(),cues.end(),[frame](const Cue& cue){
            return cue.frame==frame&&cue.bus==Bus::Contact;
        }))return;
    }
    if(engine&&data.cut.takes)enqueue(data.cut,action,1,frame,owner);
}
}
