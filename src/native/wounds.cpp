// Exact-model cuts with model-local meshes and connector trees.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <array>
#include <bitset>
#include <vector>
#include <memory>
#include <string>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cwchar>
#include <atomic>
#include <limits>
#include "wounds.h"
#include "cap_gpu_trace.h"
#include "actor_lifetime.h"
#include "render_profile.h"
#include "memory_read.h"

namespace Wounds {
static CutEffect publishCutEffect=nullptr;
static CapSurface registerCapSurface=nullptr;
static SamuraiCap queueSamuraiCap=nullptr;
using Byte=unsigned char;
template<class T> static T& at(Byte* p,size_t o=0){return *reinterpret_cast<T*>(p+o);}
static Byte* base;
static void(*logLine)(const char*);
static Byte*(*nodeAt)(Byte*,uint32_t);
static void(*hide)(Byte*,uint16_t,uint16_t,uint16_t);
static float(*randomUnit)();
static uint8_t(*ownerOf)(uint8_t);
static void(*spawn)(Byte*,Byte**,uint16_t,uint8_t,uint16_t,uint16_t);
static Byte*(*frameAllocate)(uint32_t);
static bool(*nativeHeadSever)(Byte*,unsigned);
static bool(*nativeFatalAerialHead)(Byte*,unsigned);
static bool(*nativeLivingHeadSever)(Byte*,unsigned);
static bool gallaArmsEnabled=false;
static bool(*samuraiTerrain)(Byte*);
static uint64_t(*requestChildMode)(uint8_t,uint8_t,uint16_t);
static Byte* actor(unsigned i){return base+0xcc0ab0+i*0x2890;}
static Byte* stats(Byte* a){return base+0xd63000+a[0x288c]*0x240;}
static bool readable(Byte* p,size_t n){
    const auto bytes=NativeMemory::readableBytes(p);
    return bytes&&n<=bytes;
}
static unsigned woundFamily(Byte* model,uint16_t kind) {
    if(!woundKind(kind)||!readable(model,24))return WoundProfileCount;
    auto raw=at<Byte*>(model);
    if(!readable(raw,96)||memcmp(raw,"TMC\0",4))return WoundProfileCount;
    for(unsigned i=0;i<WoundProfileCount;++i) {
        auto& profile=woundProfiles[i];
        if(matchingWoundKind(i,kind)&&
           ((i==0&&kind==14)||at<uint32_t>(raw,16)==profile.modelSize)&&
           !memcmp(raw+80,profile.name.data(),profile.name.size())&&!raw[80+profile.name.size()])return i;
    }
    return WoundProfileCount;
}
const WoundProfile* profileForModel(Byte* model,uint16_t kind){
    const unsigned family=woundFamily(model,kind);
    return family<WoundProfileCount?&woundProfiles[family]:nullptr;
}
struct CapData {std::vector<Byte> vertices;std::vector<uint16_t> indices;unsigned stride=52;};
static constexpr unsigned JoninNeckCapStart=CapCount*WoundProfileCount;
static constexpr unsigned MechWristCap=JoninNeckCapStart+6;
static constexpr unsigned EnhancedKneeBodyShell=MechWristCap+1;
static constexpr unsigned EnhancedKneeFragmentShell=MechWristCap+2;
static constexpr unsigned ForearmCapStart=EnhancedKneeFragmentShell+1;
static std::array<CapData,ForearmCapStart+6> capData;
static WoundSurface::Palette capPalette(unsigned which){
    using WoundSurface::Palette;
    if(which>=MechWristCap||which<CapCount)return Palette::Stock;
    if(which>=JoninNeckCapStart)return Palette::Neck;
    const auto& rig=woundProfiles[which/CapCount];
    if(rig.kind==92||rig.kind==33||rig.kind==77||rig.kind==85||rig.kind==109)return Palette::Stock;
    return Palette::Neck;
}
static bool mechWristReady=false;
static std::array<bool,3> joninNeckReady{};
struct CachedCapBuffers {
    ID3D11Device* device=nullptr;
    ID3D11Buffer* vertex=nullptr,*index=nullptr;
    ~CachedCapBuffers(){if(vertex)vertex->Release();if(index)index->Release();if(device)device->Release();}
};
// Geometry is immutable and shared by actors of the same fitted model. Keep
// one buffer pair per model cap on the first device; queued descriptors still have
// their original lifetime. A different device gets an uncached owned pair.
// The ASI remains loaded until exit. Windows reclaims these resources
// without calling the D3D driver after the renderer threads are stopped.
static auto& cachedCapBuffers=*new std::array<CachedCapBuffers,capData.size()>{};
static bool acquireCapBuffers(ID3D11Device* device,unsigned which,
        ID3D11Buffer** vertex,ID3D11Buffer** index,bool& reused){
    *vertex=nullptr;*index=nullptr;reused=false;
    if(!device||which>=cachedCapBuffers.size())return false;
    auto& cache=cachedCapBuffers[which];
    if(cache.device==device){
        cache.vertex->AddRef();cache.index->AddRef();
        *vertex=cache.vertex;*index=cache.index;reused=true;return true;
    }
    auto& data=capData[which];
    if(data.vertices.empty()||data.indices.empty())return false;
    RenderProfile::Scope profile(RenderProfile::CapGpuBuffer);
    D3D11_BUFFER_DESC desc{};desc.Usage=D3D11_USAGE_IMMUTABLE;
    desc.ByteWidth=static_cast<UINT>(data.vertices.size());desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data.vertices.data();
    ID3D11Buffer* vb=nullptr,*ib=nullptr;
    HRESULT hr=device->CreateBuffer(&desc,&init,&vb);
    if(SUCCEEDED(hr)){
        desc.ByteWidth=static_cast<UINT>(data.indices.size()*2);desc.BindFlags=D3D11_BIND_INDEX_BUFFER;
        init.pSysMem=data.indices.data();hr=device->CreateBuffer(&desc,&init,&ib);
    }
    if(FAILED(hr)){if(vb)vb->Release();if(ib)ib->Release();return false;}
    if(!cache.device){
        device->AddRef();cache.device=device;cache.vertex=vb;cache.index=ib;
        vb->AddRef();ib->AddRef();
    }
    *vertex=vb;*index=ib;return true;
}
struct Mesh {
    alignas(16) std::array<Byte,0x1e0> node{};
    std::vector<Byte> geo;
    alignas(16) std::array<Byte,32> vertex{};
    alignas(16) std::array<Byte,96> vb{};
    alignas(16) std::array<Byte,112> ib{};
    std::array<Byte,24> material{};
    // Only caps exceeding the original bound need a private ObjInfo clone.
    // Retained mesh ownership keeps it alive through native render queues.
    std::vector<Byte> info,sourceInfo;
    // Exact original descriptor bytes identify immutable geometry reuse. Node
    // transforms and this frame's rendering context belong to each Injury.
    unsigned capKind=0;
    unsigned materialGroup=0x168;
    ID3D11Device* sourceDevice=nullptr;
    std::vector<Byte> sourceGeo;
    std::array<Byte,32> sourceVertex{};
    std::array<Byte,96> sourceVb{};
    std::array<Byte,112> sourceIb{};
    std::array<Byte,24> sourceMaterial{};
    ID3D11Buffer* vertexBuffer=nullptr,*indexBuffer=nullptr;
    ~Mesh(){if(vertexBuffer)vertexBuffer->Release();if(indexBuffer)indexBuffer->Release();if(sourceDevice)sourceDevice->Release();}
};
// Native render packets contain pointers, so private descriptors must outlive
// queued rendering. Reserve a first exact descriptor for every fitted cap.
// A shared budget limits alternate native configurations for those caps.
static auto& retained=*new std::vector<std::unique_ptr<Mesh>>;
static constexpr size_t maxAlternateCapSets=127;
struct Connector {
    bool valid=false;Byte index=0;uintptr_t resource=0;Byte* model=nullptr;Byte* source=nullptr;
    uint64_t generation=0;
    alignas(16) std::array<Byte,0x1e0> node{};
    alignas(16) std::array<Byte,0x90> palette{};
    std::array<std::array<float,16>,2> birth{};
    std::array<std::array<float,16>,MaxRigBones> limb{};
};
// Capture native SUP submissions before injury hides their producers. The
// identity and all three rigid birth matrices must still match at the hit.
static std::array<std::array<Connector,MaxRenderNodes>,64> connectorCache{};
// Native callbacks may synchronously reenter damage. Reserve only the current
// thread's operation for this exact occupant, before publishing an Injury.
// A replacement occupant may proceed and supersedes the stale outer scope.
// This does not synchronize the existing wound/render state across threads.
struct InjuryOperation;
static thread_local InjuryOperation* currentInjuryOperation=nullptr;
struct InjuryOperation {
    unsigned slot;uint64_t generation;Byte index;uintptr_t resource;Byte* model;
    InjuryOperation* previous=nullptr;bool entered=false,valid=false;
    InjuryOperation(unsigned s,uint64_t g,Byte i,uintptr_t r,Byte* m)
        :slot(s),generation(g),index(i),resource(r),model(m){
        for(auto p=currentInjuryOperation;p;p=p->previous)
            if(p->valid&&p->slot==slot&&p->generation==generation&&p->index==index&&
               p->resource==resource&&p->model==model)return;
        for(auto p=currentInjuryOperation;p;p=p->previous)
            if(p->valid&&p->slot==slot)p->valid=false;
        previous=currentInjuryOperation;currentInjuryOperation=this;entered=valid=true;
    }
    ~InjuryOperation(){if(entered)currentInjuryOperation=previous;}
    InjuryOperation(const InjuryOperation&)=delete;
    InjuryOperation& operator=(const InjuryOperation&)=delete;
    bool owns()const{return entered&&valid;}
};
struct Injury {
    bool active=false;Byte index=0;uintptr_t resource=0;Byte* model=nullptr;uint16_t lastHp=0,kind=14;
    uint64_t generation=0;
    unsigned part=RightArm,rigidCount=3,connectorCount=0;
    int bodyDetachedBy=-1;
    uint8_t cutRoot=255,bodyAnchor=255;
    std::array<unsigned,15> rigidIds{14,10,11};
    // Non-null branch nodes are packed at admission for the render hot path.
    std::array<Byte*,MaxRenderNodes> hidden{};Byte* chest=nullptr;Byte* bodyVariant=nullptr;Mesh* cap=nullptr;
    alignas(16) std::array<Byte,0x1e0> bodyCapNode{},fragmentCapNode{};
    alignas(16) std::array<Byte,0x1e0> bodyNeckSurface{},fragmentNeckSurface{};
    bool hasNeckSurface=false,crushed=false;
    Mesh* bodyShell=nullptr,*fragmentShell=nullptr;
    alignas(16) std::array<Byte,0x1e0> bodyShellNode{};
    Byte* effect=nullptr;
    Byte* fragmentGeometry=nullptr;
    std::array<Byte*,2> fragmentParts{};
    // Native world-matrix conversion uses MOVAPS. Every copied node must
    // retain the original model's 16-byte alignment, including pooled slots.
    alignas(16) std::array<std::array<Byte,0x1e0>,14> pieces{};
    alignas(16) std::array<Byte,0x1e0> fragmentNode{};
    std::array<std::array<float,16>,15> birth{};
    std::array<float,16> bodyBirth{};
    std::array<float,3> fragmentOrigin{};
    std::array<float,16> fragmentDelta{};
    Mesh* fragmentCap=nullptr;
    std::array<Connector,14> connectors{};
};
static std::array<std::array<Injury,CapPartCount>,64> injuries{};
// Iterate only occupied wound slots in the render hooks. Each visited slot
// still checks its native lifetime before inspecting or submitting any cap.
static std::bitset<64> activeSlots{};
struct RenderSwordNode {
    uint64_t generation=0;
    uintptr_t resource=0;
    Byte* model=nullptr;
    Byte* root=nullptr;
    Byte index=0;
};
static std::array<RenderSwordNode,64> renderSwordNodes{};
static bool enabled=false;
static bool traceBindings=false;
static bool nativeInlineFragment=false;
static bool nativeConnectorList=false;
// Diagnostic queue observations only. They never make a hidden anchor visible,
// alter an effect lifetime, or establish that a submitted cap reached pixels.
struct CapSubmissionTrace {
    std::atomic<unsigned> anchors{0},hiddenAnchors{0},body{0},fragment{0};
};
static std::array<std::array<CapSubmissionTrace,CapPartCount>,64> capSubmissionTrace{};
static void resetCapTrace(unsigned slot,unsigned part){
    auto& t=capSubmissionTrace[slot][part];
    t.anchors.store(0,std::memory_order_relaxed);t.hiddenAnchors.store(0,std::memory_order_relaxed);
    t.body.store(0,std::memory_order_relaxed);t.fragment.store(0,std::memory_order_relaxed);
}
static void retiredCapTrace(unsigned slot,const Injury& w){
    if(!traceBindings)return;
    auto& t=capSubmissionTrace[slot][w.part];char line[240];
    snprintf(line,sizeof(line),"Wound cap queue retired: slot=%u part=%s anchor_visits=%u hidden_anchor_visits=%u body_submissions=%u fragment_submissions=%u; CPU queue only, not pixel proof",
        slot,partProfiles[w.part].name,t.anchors.load(std::memory_order_relaxed),t.hiddenAnchors.load(std::memory_order_relaxed),t.body.load(std::memory_order_relaxed),t.fragment.load(std::memory_order_relaxed));
    logLine(line);
}
static std::string traceHex(const Byte* bytes,size_t count){
    static const char digits[]="0123456789abcdef";std::string text(count*2,'0');
    for(size_t i=0;i<count;i++){text[i*2]=digits[bytes[i]>>4];text[i*2+1]=digits[bytes[i]&15];}
    return text;
}
static void submittedCapTrace(unsigned slot,const Injury& w,Byte* cap,Byte* anchor,Byte* options,bool fragment){
    if(!traceBindings)return;
    auto& t=capSubmissionTrace[slot][w.part];
    unsigned calls=(fragment?t.fragment:t.body).fetch_add(1,std::memory_order_relaxed)+1;
    if(calls!=1&&calls!=16&&calls!=64)return;
    const auto mesh=fragment?w.fragmentCap:w.cap;
    if(!mesh)return;
    const auto& data=capData[mesh->capKind];
    if(data.vertices.size()<12)return;
    float center[3]{},local[3]{};memcpy(local,data.vertices.data(),sizeof(local));
    for(unsigned j=0;j<3;j++)center[j]=at<float>(cap,48+j*4)+
        local[0]*at<float>(cap,j*4)+local[1]*at<float>(cap,16+j*4)+local[2]*at<float>(cap,32+j*4);
    char line[320];snprintf(line,sizeof(line),"Wound cap queue: slot=%u part=%s side=%s submissions=%u native_anchor=%u anchor_visible=%u cap_center=(%.4f,%.4f,%.4f); CPU queue only, not pixel proof",
        slot,partProfiles[w.part].name,fragment?"fragment":"body",calls,at<uint32_t>(anchor,0xe8),anchor[0xed],center[0],center[1],center[2]);
    logLine(line);
    const bool neckSurface=cap==(fragment?w.fragmentNeckSurface.data():w.bodyNeckSurface.data());
    if(neckSurface&&calls==1){
        char detail[180];
        snprintf(detail,sizeof(detail),"Jonin wound surface: slot=%u part=%s side=%s cap=%p native material=6.",
                 slot,partProfiles[w.part].name,fragment?"fragment":"body",static_cast<void*>(cap));
        logLine(detail);
    }
    // Capture the actual native predicate INPUTS at these six sampled calls.
    // Do not call the predicate twice, change its result, or treat this as GPU
    // visibility. The view may legitimately be null (native culling disabled).
    auto metadata=at<Byte*>(cap,0x130),view=at<Byte*>(options,8);
    if(!readable(metadata,0x70))return;
    Byte* primitive=nullptr;
    for(unsigned group:{0x168u,0x198u,0x1b0u}){
        auto entry=at<Byte*>(cap,group);
        if(entry&&at<Byte*>(cap,group+8)!=entry){primitive=at<Byte*>(entry,8);break;}
    }
    if(!primitive)return;
    auto sphere=traceHex(metadata+0x60,16),primitiveSphere=traceHex(primitive+0x20,16);
    auto matrix=traceHex(cap,64);
    auto camera=!view?std::string("null"):readable(view,256)?traceHex(view,256):std::string("unreadable");
    const bool sameAnchor=fragment||!memcmp(cap,w.chest,64);
    char input[1024];snprintf(input,sizeof(input),"Cap cull input: slot=%u part=%s side=%s sample=%u metadata_type=%u sphere=%s primitive_words20=%s matrix=%s view=%s body_anchor_same_at_call=%u",
        slot,partProfiles[w.part].name,fragment?"fragment":"body",calls,at<uint32_t>(metadata,0x48),sphere.c_str(),primitiveSphere.c_str(),matrix.c_str(),camera.c_str(),sameAnchor?1:0);
    logLine(input);
}
// -1 preserves the researched per-attack baseline; 0..100 is a test override.
// With natural part selection it never admits unsupported/fatal contacts.
// Selected art tests can separately request one exact real contact motion.
static int testChancePercent=-1;
// -1 uses the qualified contact adapter; nonnegative values are diagnostics.
static int testPart=-1;
static int testMotion=-1;
static std::array<bool,CapPartCount> partReady{};
static std::array<std::array<bool,CapPartCount>,WoundProfileCount-1> otherPartsReady{};

static bool originalSwordDescriptor(uint16_t kind,uint16_t bindingKind){
    const auto catalog=at<Byte*>(base,0xb48980);
    if(at<uint32_t>(base,0xb4899c)==2||kind>=488||!readable(catalog,4)||at<uint32_t>(catalog,0)!=1952||
       !readable(catalog+kind*4,4))return false;
    const auto offset=at<uint32_t>(catalog,kind*4);
    if(offset<1952||offset>33280-64||!readable(catalog+offset,64))return false;
    // Original3216 type2 descriptors share the exact native inventory/mode
    // adapter used by17 and the observed White sword176. Check every field;
    // another item with a similar shape or just the same type is insufficient.
    std::array<Byte,64> expected{};expected[8]=2;
    expected[34]=expected[35]=expected[36]=255;
    memcpy(expected.data()+26,&bindingKind,sizeof(bindingKind));
    return !memcmp(catalog+offset,expected.data(),expected.size());
}
static bool originalSwordDescriptor(uint16_t kind){return originalSwordDescriptor(kind,kind);}
unsigned ownedNinjaKatana(unsigned slot){
    if(!ownerOf||slot==0||slot>=64)return 64;
    auto parent=actor(slot);unsigned index=parent[0x288c];
    const auto parentKind=at<uint16_t>(parent,0x2810);
    if(parent[0x282a]!=0||!ninjaKind(parentKind)||index>=32)return 64;
    // Native owned registry uses byte offsets: slot0 actor at+4, kind at+14.
    auto registry=base+0xdf62e0+index*32;unsigned childSlot=registry[4];
    if(childSlot>=64)return 64;
    auto child=actor(childSlot);
    const auto itemKind=at<uint16_t>(registry,14);
    if(child[0x282a]!=2||at<uint16_t>(child,0x2810)!=itemKind)return 64;
    // The stock katana already has an explicit inventory policy. Alternate
    // item identities still require the right-hand attachment and model.
    if(itemKind==17)return ownerOf(child[0x2832])==slot?childSlot:64;
    if(child[0x283f]!=11||child[0x283c]!=slot)return 64;
    const auto rig=profileForModel(at<Byte*>(parent,0x26e8),parentKind);
    // Live White Ninja owns item176 in inventory0, attached to its right hand11.
    // Qualify this actual parent/model/attachment, not every item sharing its mode table.
    const bool whiteSword=itemKind==176&&(parentKind==68||parentKind==83)&&rig&&
        ((rig->name=="jonin"&&parentKind==68)||rig->name=="genin");
    if(whiteSword)return ownerOf(child[0x2832])==slot?childSlot:64;
    const bool swordModel=rig&&swordNinjaRig(*rig,parentKind);
    return swordModel&&originalSwordDescriptor(itemKind)&&ownerOf(child[0x2832])==slot?childSlot:64;
}
static bool retireDetachedWeapon(unsigned slot){
    if(!requestChildMode||ownedNinjaKatana(slot)>=64)return false;
    auto registry=base+0xdf62e0+actor(slot)[0x288c]*32;
    // Mode 4 queues child action 0 before removing the owned registry.
    requestChildMode(static_cast<uint8_t>(slot),4,0);
    return at<uint16_t>(registry,14)==65535&&registry[4]==255;
}

static bool load(const std::wstring& path,CapData& c,unsigned stride=52,bool shell=false){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};DWORD got=0;
    if(!GetFileSizeEx(f,&size)||size.QuadPart<16||size.QuadPart>65536){CloseHandle(f);return false;}
    std::vector<Byte> bytes(static_cast<size_t>(size.QuadPart));
    bool ok=ReadFile(f,bytes.data(),static_cast<DWORD>(bytes.size()),&got,nullptr)&&got==bytes.size();CloseHandle(f);
    if((stride!=52&&stride!=48&&stride!=32&&stride!=28)||!ok||
       memcmp(bytes.data(),shell?"WMS1":"CAP1",4)||at<uint32_t>(bytes.data(),12)!=stride)return false;
    auto nv=at<uint32_t>(bytes.data(),4),ni=at<uint32_t>(bytes.data(),8);
    if(nv<4||nv>(shell?512u:128u)||!ni||ni>(shell?3000u:768u)||ni%3)return false;
    const auto vertexEnd=16+nv*stride;
    if(bytes.size()!=vertexEnd+ni*2)return false;
    for(unsigned i=0;i<ni;i++)if(at<uint16_t>(bytes.data()+vertexEnd,i*2)>=nv)return false;
    const unsigned vectorFloats=stride<=32?6:9;
    for(unsigned i=0;i<nv;i++)for(unsigned j=0;j<vectorFloats;j++)
        if(!std::isfinite(at<float>(bytes.data()+16+i*stride,j*4)))return false;
    c.stride=stride;c.vertices.assign(bytes.begin()+16,bytes.begin()+vertexEnd);c.indices.resize(ni);
    memcpy(c.indices.data(),bytes.data()+vertexEnd,ni*2);
    return true;
}
static unsigned capInfoSize(Byte* source,size_t bytes){
    if(bytes<0x90||memcmp(source,"ObjInfo\0",8))return 0;
    const auto size=at<uint32_t>(source,16),count=at<uint32_t>(source,20),table=at<uint32_t>(source,32);
    if(size<0x90||size>65536||size>bytes||count>256||table>size||count>(size-table)/4)return 0;
    return size;
}
static unsigned capInfoSize(Byte* source){
    return capInfoSize(source,NativeMemory::readableBytes(source));
}
static bool buildCapInfo(Byte* source,const CapData& data,std::vector<Byte>& result,bool& changed,
                         unsigned validatedSize=0){
    changed=false;
    // makeCap already validates the same original block for cache matching.
    const auto size=validatedSize?validatedSize:capInfoSize(source);
    if(!size||data.stride<12||data.vertices.empty()||data.vertices.size()%data.stride)return false;
    const auto count=at<uint32_t>(source,20),table=at<uint32_t>(source,32);
    std::array<unsigned,257> bounds{0x60};
    for(unsigned i=0;i<count;i++){
        const auto child=at<uint32_t>(source,table+i*4);
        if(child>size||size-child<0x50)return false;
        bounds[i+1]=child+0x20;
    }
    // Every bound encloses the same cap. Validate its positions once and
    // reuse their extrema for all of the native box centers.
    std::array<double,3> minimum,maximum;
    minimum.fill(std::numeric_limits<double>::infinity());
    maximum.fill(-std::numeric_limits<double>::infinity());
    for(size_t vertex=0;vertex<data.vertices.size();vertex+=data.stride){
        for(unsigned axis=0;axis<3;axis++){
            float point;memcpy(&point,data.vertices.data()+vertex+axis*4,4);
            if(!std::isfinite(point))return false;
            minimum[axis]=std::min(minimum[axis],double(point));
            maximum[axis]=std::max(maximum[axis],double(point));
        }
    }
    result.assign(source,source+size);
    // Both the aggregate and material child records have sphere/box triples.
    // Keep every center and every other byte. Grow only the radius/extents
    // required to contain the real cap vertices; native culling stays active.
    for(unsigned i=0;i<=count;++i){
        const auto offset=bounds[i];
        auto old=source+offset,out=result.data()+offset;
        for(unsigned j=0;j<12;j++)if(!std::isfinite(at<float>(old,j*4)))return false;
        if(at<float>(old,12)<0)return false;
        const double radius=at<float>(old,12);
        double radius2=radius*radius;
        std::array<double,3> sphereCenter,extent;
        for(unsigned axis=0;axis<3;axis++){
            sphereCenter[axis]=at<float>(old,axis*4);
            const double boxCenter=at<float>(old,16+axis*4);
            const double oldExtent=at<float>(old,32+axis*4);
            if(oldExtent<0)return false;
            extent[axis]=std::max(oldExtent,std::max(boxCenter-minimum[axis],maximum[axis]-boxCenter));
        }
        // Keep the exact per-vertex distance from each original sphere center.
        for(size_t vertex=0;vertex<data.vertices.size();vertex+=data.stride){
            double distance2=0;
            for(unsigned axis=0;axis<3;axis++){
                float point;memcpy(&point,data.vertices.data()+vertex+axis*4,4);
                const double delta=double(point)-sphereCenter[axis];
                distance2+=delta*delta;
            }
            radius2=std::max(radius2,distance2);
        }
        const auto grow=[&](unsigned atOffset,double value){
            if(value<=at<float>(old,atOffset))return true;
            const float rounded=std::nextafter(static_cast<float>(value),std::numeric_limits<float>::infinity());
            if(!std::isfinite(rounded))return false;
            at<float>(out,atOffset)=rounded;changed=true;
            return true;
        };
        if(!grow(12,std::sqrt(radius2)))return false;
        for(unsigned j=0;j<3;j++)if(!grow(32+j*4,extent[j]))return false;
    }
    return true;
}
static void setCapMaterialRange(Byte* node,unsigned group,const Mesh& mesh){
    auto entry=const_cast<Byte*>(mesh.material.data());
    at<Byte*>(node,group)=entry;
    at<Byte*>(node,group+8)=at<Byte*>(node,group+16)=entry+mesh.material.size();
}
static void bindCapMaterial(Byte* node,const Mesh& mesh){
    for(unsigned group:{0x150u,0x168u,0x180u,0x198u,0x1b0u,0x1c8u})
        at<Byte*>(node,group+8)=at<Byte*>(node,group);
    setCapMaterialRange(node,mesh.materialGroup,mesh);
}
struct CapSource {
    Byte* node=nullptr;
    Byte* geometry=nullptr;
    Byte* layout=nullptr;
    Byte* vertex=nullptr;
    Byte* vertexDescriptor=nullptr;
    Byte* indexDescriptor=nullptr;
    Byte* materialEntry=nullptr;
    Byte* info=nullptr;
    size_t vertexOffset=0;
    unsigned size=0,materialOffset=0,materialGroup=0,infoSize=0;
    ID3D11Device* device=nullptr;
    CapSource()=default;
    CapSource(const CapSource&)=delete;
    CapSource& operator=(const CapSource&)=delete;
    ~CapSource(){if(device)device->Release();}
};
static bool readCapSource(Byte* src,unsigned material,unsigned stride,CapSource& source,
                          ID3D11Device* expectedDevice=nullptr){
    RenderProfile::Scope profile(RenderProfile::CapBuild);
    // All of these reads are synchronous, before the device call. Adjacent
    // descriptors can share one native protection region. Always verify
    // each complete byte range and discard the regions at the end of this call.
    std::array<NativeMemory::ReadableRegion,9> regions{};
    unsigned regionCount=0;
    const auto span=[&](const void* address){
        for(unsigned i=0;i<regionCount;++i)
            if(const auto bytes=regions[i].available(address))return bytes;
        const auto region=NativeMemory::readableRegion(address);
        if(region.size&&regionCount<regions.size())regions[regionCount++]=region;
        return region.available(address);
    };
    if(span(src)<0x1e0)return false;
    auto g=at<Byte*>(src,0x128);
    const auto bytes=span(g);
    if(bytes<80)return false;
    auto size=at<uint32_t>(g,16);if(size<80||size>65536||size>bytes)return false;
    const auto table=at<uint32_t>(g,32);
    if(table>size||material>15||size-table<(material+1)*4)return false;
    const auto po=at<uint32_t>(g,table+material*4);if(po>size||size-po<112)return false;
    auto original=g+po,layout=at<Byte*>(original,0x38);
    // The whole geometry block was just checked. Its inline layout must fit
    // in that same span, including all the fields used below.
    const auto layoutOffset=reinterpret_cast<uintptr_t>(layout)-reinterpret_cast<uintptr_t>(g);
    if(layoutOffset>size-80)return false;
    const auto vo=static_cast<size_t>(at<uint32_t>(layout))+16;
    if(vo>size-layoutOffset-8)return false;
    auto vertex=at<Byte*>(layout,vo);if(span(vertex)<32||at<uint32_t>(vertex,24)!=stride)return false;
    auto vb=at<Byte*>(vertex,8),ib=at<Byte*>(layout,0x28);
    if(span(vb)<96||span(ib)<112)return false;
    unsigned materialGroup=0x168;
    auto entry=at<Byte*>(src,materialGroup);
    const auto defaultEntry=!material&&span(entry)>=24?entry:nullptr;
    if(!defaultEntry||at<Byte*>(defaultEntry,8)!=original){
        entry=nullptr;
        // Native color lists partition material pieces by render pass.
        // Prefer the exact piece even when material zero is not listed first.
        for(unsigned group:{0x168u,0x198u,0x1b0u}){
            auto first=at<Byte*>(src,group);
            const auto start=reinterpret_cast<uintptr_t>(first);
            const auto end=at<uintptr_t>(src,group+8);
            if(end<=start||end-start>16*24||(end-start)%24||span(first)<end-start)continue;
            for(auto p=first;reinterpret_cast<uintptr_t>(p)<end;p+=24)
                if(at<Byte*>(p,8)==original){entry=p;materialGroup=group;break;}
            if(entry)break;
        }
        // Preserve the legacy material-zero route when a native descriptor
        // does not publish the original material pointer in a color list.
        if(!entry)entry=defaultEntry;
    }
    if(!entry)return false;
    auto sourceInfo=at<Byte*>(src,0x130);
    const auto infoSize=capInfoSize(sourceInfo,span(sourceInfo));
    if(!infoSize)return false;
    auto resource=at<ID3D11Buffer*>(vb,16);if(!resource)return false;
    resource->GetDevice(&source.device);
    if(!source.device||(expectedDevice&&source.device!=expectedDevice))return false;
    source.node=src;source.geometry=g;source.layout=layout;source.vertex=vertex;
    source.vertexDescriptor=vb;source.indexDescriptor=ib;source.materialEntry=entry;source.info=sourceInfo;
    source.vertexOffset=vo;source.size=size;source.materialOffset=po;
    source.materialGroup=materialGroup;source.infoSize=infoSize;
    return true;
}
static Mesh* makeCap(const CapSource& source,unsigned which){
    RenderProfile::Scope profile(RenderProfile::CapBuild);
    if(which>=capData.size())return nullptr;
    auto& data=capData[which];
    const auto g=source.geometry,vertex=source.vertex,vb=source.vertexDescriptor,ib=source.indexDescriptor;
    if(at<uint32_t>(vertex,24)!=data.stride)return nullptr;
    const auto entry=source.materialEntry,sourceInfo=source.info;
    const auto size=source.size,materialGroup=source.materialGroup,infoSize=source.infoSize;
    const auto device=source.device;
    bool existingKind=false;
    for(auto& cached:retained){
        auto& m=*cached;
        if(m.capKind!=which)continue;
        existingKind=true;
        if(m.materialGroup==materialGroup&&m.sourceDevice==device&&m.sourceGeo.size()==size&&
           !memcmp(m.sourceGeo.data(),g,size)&&!memcmp(m.sourceVertex.data(),vertex,32)&&
           !memcmp(m.sourceVb.data(),vb,96)&&!memcmp(m.sourceIb.data(),ib,112)&&
           !memcmp(m.sourceMaterial.data(),entry,24)&&m.sourceInfo.size()==infoSize&&
           !memcmp(m.sourceInfo.data(),sourceInfo,infoSize)){
            if(traceBindings){char line[112];snprintf(line,sizeof(line),"Wound cap descriptors: kind=%u reused=1 configurations=%zu",which,retained.size());logLine(line);}
            return &m;
        }
    }
    if(existingKind&&retained.size()>maxAlternateCapSets){
        std::bitset<capData.size()> kinds;
        for(const auto& cached:retained)kinds.set(cached->capKind);
        if(retained.size()-kinds.count()>=maxAlternateCapSets)return nullptr;
    }
    std::vector<Byte> info;bool infoChanged=false;
    if(!buildCapInfo(sourceInfo,data,info,infoChanged,infoSize))return nullptr;
    auto mesh=std::make_unique<Mesh>();bool reused=false;
    mesh->capKind=which;mesh->materialGroup=materialGroup;mesh->sourceDevice=device;device->AddRef();
    if(infoChanged){
        mesh->sourceInfo.assign(sourceInfo,sourceInfo+info.size());
        mesh->info=std::move(info);
    }else mesh->sourceInfo=std::move(info);
    mesh->sourceGeo.assign(g,g+size);memcpy(mesh->sourceVertex.data(),vertex,32);
    memcpy(mesh->sourceVb.data(),vb,96);memcpy(mesh->sourceIb.data(),ib,112);memcpy(mesh->sourceMaterial.data(),entry,24);
    if(!acquireCapBuffers(device,which,&mesh->vertexBuffer,&mesh->indexBuffer,reused))return nullptr;
    memcpy(mesh->node.data(),source.node,0x1e0);mesh->geo.assign(g,g+size);
    memcpy(mesh->vertex.data(),vertex,32);memcpy(mesh->vb.data(),vb,96);memcpy(mesh->ib.data(),ib,112);
    auto n=mesh->node.data(),pg=mesh->geo.data(),p=pg+source.materialOffset,d=pg+(source.layout-g);
    // Native 7aa4d0 queues node+d8 as a per-model vertex-buffer modifier.
    // Its 80a790 pre-draw callback replaces the wrapper's VB descriptor with
    // the original model buffer. Our private immutable cap must keep its own
    // vertices; native 7afe70 already supports an absent modifier. Preserve
    // every original model/fragment/SUP node and the remaining render context.
    at<Byte*>(n,0xd8)=nullptr;
    at<Byte*>(n,0x128)=pg;at<Byte*>(p,0x38)=d;
    if(!mesh->info.empty())at<Byte*>(n,0x130)=mesh->info.data();
    at<uint32_t>(p,0x10)=0;at<uint32_t>(p,0x14)=static_cast<uint32_t>(data.indices.size());
    at<uint32_t>(p,0x44)=static_cast<uint32_t>(data.vertices.size()/data.stride);
    at<uint32_t>(d,12)=static_cast<uint32_t>(data.indices.size());at<uint32_t>(d,16)=static_cast<uint32_t>(data.vertices.size()/data.stride);
    at<Byte*>(d,source.vertexOffset)=mesh->vertex.data();at<Byte*>(d,0x28)=mesh->ib.data();
    at<Byte*>(mesh->vertex.data())=data.vertices.data();at<Byte*>(mesh->vertex.data(),8)=mesh->vb.data();
    at<ID3D11Buffer*>(mesh->vb.data(),16)=mesh->vertexBuffer;at<uint32_t>(mesh->vb.data(),24)=static_cast<uint32_t>(data.vertices.size());
    // Native80a390 encodes flag+24==0 as class0, which5ca40 maps to
    // PER_INSTANCE/step1. A private CAP1 indexed mesh needs class1's
    // PER_VERTEX/step0 path. Preserve native command/layout creation;
    // change only this owned descriptor's input-frequency flag.
    at<uint32_t>(mesh->vb.data(),32)=data.stride;at<uint32_t>(mesh->vb.data(),36)=1;
    at<ID3D11Buffer*>(mesh->ib.data(),16)=mesh->indexBuffer;
    memcpy(mesh->material.data(),entry,24);at<Byte*>(mesh->material.data(),8)=p;
    if(infoChanged){
        // The native color and depth queues cull each material through the
        // first pointer in its draw entry, independently of node ObjInfo.
        const auto ordinal=at<uint32_t>(entry,16);
        const auto infoTable=at<uint32_t>(sourceInfo,32);
        if(ordinal<at<uint32_t>(sourceInfo,20)){
            const auto child=at<uint32_t>(sourceInfo,infoTable+ordinal*4);
            if(at<Byte*>(entry)==sourceInfo+child)
                at<Byte*>(mesh->material.data())=mesh->info.data()+child;
        }
    }
    bindCapMaterial(n,*mesh);
    n[0xec]=n[0xed]=1;
    auto result=mesh.get();retained.push_back(std::move(mesh));
    const auto indexCount=static_cast<unsigned>(data.indices.size());
    CapGpuTrace::registerBuffers(which,result->vertexBuffer,result->indexBuffer,indexCount);
    const auto palette=capPalette(which);
    if(registerCapSurface&&palette!=WoundSurface::Palette::Stock)
        registerCapSurface(result->vertexBuffer,result->indexBuffer,indexCount,palette);
    if(traceBindings){char line[112];snprintf(line,sizeof(line),"Wound cap descriptors: kind=%u reused=0 configurations=%zu",which,retained.size());logLine(line);}
    if(traceBindings){char line[96];snprintf(line,sizeof(line),"Wound cap GPU buffers: kind=%u reused=%u",which,reused?1:0);logLine(line);}
    if(traceBindings&&infoChanged){char line[192];snprintf(line,sizeof(line),"Wound cap private bounds: kind=%u radius=%.7f->%.7f extent_y=%.7f->%.7f; shared template unchanged",which,at<float>(sourceInfo,0x6c),at<float>(result->info.data(),0x6c),at<float>(sourceInfo,0x84),at<float>(result->info.data(),0x84));logLine(line);}
    return result;
}
static Mesh* makeCap(Byte* src,unsigned which,unsigned material=0,ID3D11Device* expectedDevice=nullptr){
    if(which>=capData.size())return nullptr;
    CapSource source;
    return readCapSource(src,material,capData[which].stride,source,expectedDevice)?makeCap(source,which):nullptr;
}
static void bindCapNode(Byte* target,Byte* source,const Mesh& mesh){
    memcpy(target,source,0x1e0);
    at<Byte*>(target,0xd8)=nullptr; // Private cap geometry cannot inherit the model VB override.
    at<Byte*>(target,0x128)=const_cast<Byte*>(mesh.geo.data());
    if(!mesh.info.empty())at<Byte*>(target,0x130)=const_cast<Byte*>(mesh.info.data());
    bindCapMaterial(target,mesh);
    target[0xec]=target[0xed]=1;
}
uint8_t woundMask(unsigned slot){
    if(slot>=64||!activeSlots[slot])return 0;
    const auto a=actor(slot);
    auto& parts=injuries[slot];
    uint8_t mask=0;
    for(auto& w:parts)if(w.active){
        // Check the native generation even when all pointers and indices
        // were reused. An HP increase independently invalidates the lease.
        const bool sameActor=ActorLifetime::generation(slot)==w.generation&&a[0x282a]==0&&
            a[0x288c]==w.index&&at<uint16_t>(a,0x2810)==w.kind&&
            at<uintptr_t>(a,0x26d0)==w.resource&&at<Byte*>(a,0x26e8)==w.model;
        const auto hp=sameActor?at<uint16_t>(stats(a),0x76):0;
        if(!sameActor||hp>w.lastHp){
            for(auto& old:parts)if(old.active){retiredCapTrace(slot,old);old.active=false;}
            activeSlots[slot]=false;
            return 0;
        }
        w.lastHp=hp;
        mask|=static_cast<uint8_t>(1u<<partProfiles[w.part].category);
    }
    if(!mask)activeSlots.reset(slot);
    return mask;
}
bool injured(unsigned slot){return woundMask(slot)!=0;}
bool readBleedSocket(unsigned slot,uint64_t generation,uintptr_t model,unsigned part,float* matrix){
    if(!slot||slot>=64||part>=CapPartCount||ActorLifetime::generation(slot)!=generation)return false;
    auto a=actor(slot);
    const auto& w=injuries[slot][part];
    if(!w.active||w.generation!=generation||reinterpret_cast<uintptr_t>(w.model)!=model||
       w.bodyDetachedBy>=0||a[0x282a]!=0||a[0x288c]!=w.index||at<uint16_t>(a,0x2810)!=w.kind||
       at<uintptr_t>(a,0x26d0)!=w.resource||at<Byte*>(a,0x26e8)!=w.model||
       !at<uint16_t>(stats(a),0x76)||!readable(w.chest,0xee))return false;
    if(!w.chest[0xed]&&(!readable(w.bodyVariant,0xee)||!w.bodyVariant[0xed]))return false;
    std::memcpy(matrix,w.chest,64);
    return ActorLifetime::generation(slot)==generation;
}
bool groundedSamurai(unsigned slot){
    if(slot==0||slot>=64||!samuraiTerrain)return false;
    auto a=actor(slot);
    if(a[0x282a]!=0||a[0x288c]>=32||!samuraiKind(at<uint16_t>(a,0x2810)))return false;
    auto combat=base+0xc1a210+a[0x288c]*4000;
    if(!combat[0x2c0])return false;
    // Mounted variants can share the same rider mesh. Keep the paired attack
    // out of the space occupied by a live horse even during dismount.
    for(unsigned i=1;i<64;++i){
        auto horse=actor(i);
        const auto kind=at<uint16_t>(horse,0x2810);
        if((kind!=38&&kind!=74)||horse[0x288c]>=32||!at<Byte*>(horse,0x26e8)||
           !stats(horse)[0xde]||!at<uint16_t>(stats(horse),0x76))continue;
        const float dx=at<float>(horse,0x8c0)-at<float>(a,0x8c0);
        const float dz=at<float>(horse,0x8c8)-at<float>(a,0x8c8);
        if(dx*dx+dz*dz<1.5f*1.5f)return false;
    }
    return samuraiTerrain(a);
}
bool supportsArmBehavior(unsigned slot){
    // The accepted imported reaction/recovery/stance is ONE right-arm profile.
    // Wider cuts must not inherit that animation or its missing-katana policy.
    return slot<64&&at<uint16_t>(actor(slot),0x2810)==14&&woundMask(slot)==(1u<<partProfiles[RightArm].category);
}
bool otEligible(unsigned slot){
    // Reviewed source class0/default56 OT rows compare the ENTIRE mask.
    // Single arms and category4 knee qualify; opposite knee and combinations
    // do not become eligible just because some limb is missing. Host facing,
    // health, range and animation/target guards remain in the pair adapter.
    const auto mask=woundMask(slot);
    return mask==2||mask==4||mask==16;
}
static constexpr uint16_t SaiKind=46;
static unsigned remainingSai(unsigned slot,uint16_t* memberOut=nullptr){
    if(!ownerOf||!slot||slot>=64||!originalSwordDescriptor(SaiKind))return 64;
    auto parent=actor(slot);
    if(parent[0x282a]||parent[0x288c]>=32||at<uint16_t>(parent,0x2810)!=SamuraiMageKind)return 64;
    const auto rig=profileForModel(at<Byte*>(parent,0x26e8),SamuraiMageKind);
    if(!rig||rig->name!="yonin"||rig->bones!=15)return 64;
    const auto wound=woundMask(slot);
    const auto arms=wound&6;
    const bool kneeOnly=wound==16;
    if(!kneeOnly&&arms!=2&&arms!=4)return 64;
    // Source low script 193 enables the primary blade channel.
    const unsigned hand=arms==2?5:11;
    auto registry=base+0xdf62e0+parent[0x288c]*32;
    unsigned selected=64;uint16_t selectedMember=65535;
    for(uint16_t member:{0,1}){
        if(kneeOnly&&member!=0)continue;
        const unsigned slotOfBlade=registry[4+member];
        if(slotOfBlade>=64||at<uint16_t>(registry,14+2*member)!=SaiKind)continue;
        auto blade=actor(slotOfBlade);
        if(blade[0x282a]!=2||at<uint16_t>(blade,0x2810)!=SaiKind||blade[0x283c]!=slot||
           ownerOf(blade[0x2832])!=slot||blade[0x283f]!=hand)continue;
        if(selected<64)return 64; // Ambiguous native inventory remains unavailable.
        selected=slotOfBlade;selectedMember=member;
    }
    if(selected<64&&memberOut)*memberOut=selectedMember;
    return selected;
}
unsigned ownedRemainingSai(unsigned slot){return remainingSai(slot);}
bool controlRemainingSai(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode){
    if(!requestChildMode||child>=64||mode>1||ActorLifetime::generation(child)!=childGeneration)return false;
    uint16_t member=65535;
    if(remainingSai(parent,&member)!=child)return false;
    const auto parentGeneration=ActorLifetime::generation(parent);
    const auto result=requestChildMode(static_cast<uint8_t>(parent),mode,member);
    return result<255&&ActorLifetime::generation(parent)==parentGeneration&&
        ActorLifetime::generation(child)==childGeneration&&remainingSai(parent)==child;
}
static bool nativeClawParameters(Byte* item,unsigned kind,bool requireLeftRoutes){
    if(!readable(item,requireLeftRoutes?2432:0x138)||std::memcmp(item,"itm_dat2",8)||
       at<uint32_t>(item,12)!=2432||at<uint32_t>(item,32)!=0x30||at<uint32_t>(item,36)!=0xa0)return false;
    // Stock 2174 lists shape slots 1, 2 and 5. Mode 1 selects damaging
    // action 1 on hand 11. Mode 0 selects action 3 on that same hand.
    // The loader's field-relative relocations lie outside both spans.
    const auto fingerprint=[item](unsigned first,unsigned last){
        uint32_t hash=2166136261u;
        for(unsigned i=first;i<last;++i)hash=(hash^item[i])*16777619u;
        return hash;
    };
    if(fingerprint(0x48,0xa0)!=0x9687011du||fingerprint(0xcc,0x138)!=0x99dfbecdu)return false;
    if(!requireLeftRoutes)return true;
    const auto attack=kind==17?0x594:kind==22?0x864:0x5dc;
    const auto idle=kind==17?0x66c:kind==22?0x8ac:0x6b4;
    return at<uint16_t>(item,attack)==2&&at<uint16_t>(item,idle)==4&&
        at<uint16_t>(item,attack+2)==kind&&at<uint16_t>(item,idle+2)==kind&&
        at<uint16_t>(item,attack+4)==0x500&&at<uint16_t>(item,idle+4)==0x500;
}
static unsigned ownedClawOn(unsigned slot,unsigned hand,bool requireLeftRoutes=false){
    constexpr uint16_t ItemKind=26;
    if(!requestChildMode||!ownerOf||!slot||slot>=64)return 64;
    const auto parent=actor(slot);
    const auto kind=at<uint16_t>(parent,0x2810);
    if(parent[0x282a]||parent[0x288c]>=32||(kind!=17&&kind!=22&&kind!=95))return 64;
    const auto registry=base+0xdf62e0+32*parent[0x288c];
    const unsigned childSlot=registry[4];
    if(!childSlot||childSlot>=64||at<uint16_t>(registry,14)!=ItemKind)return 64;
    const auto child=actor(childSlot);
    return child[0x282a]==2&&at<uint16_t>(child,0x2810)==ItemKind&&child[0x283c]==slot&&
        child[0x283f]==hand&&ownerOf(child[0x2832])==slot&&
        nativeClawParameters(at<Byte*>(child,0x26e0),kind,requireLeftRoutes)?childSlot:64;
}
unsigned ownedRightClaw(unsigned slot){return ownedClawOn(slot,11);}
unsigned ownedLeftClaw(unsigned slot){return ownedClawOn(slot,5,true);}
struct LeftClawHandoff {
    uint64_t ownerGeneration=0,childGeneration=0;
    unsigned child=64,updates=0;
};
static std::array<LeftClawHandoff,64> leftClawHandoffs{};
static bool (*leftClawHandoffReady)(unsigned)=nullptr;
void configureLeftClawHandoff(bool (*ready)(unsigned)){leftClawHandoffReady=ready;}
static unsigned moveClawToSurvivingHand(unsigned slot){
    auto& handoff=leftClawHandoffs[slot];
    if(!leftClawHandoffReady||woundMask(slot)!=2||!leftClawHandoffReady(slot)||ownedLeftClaw(slot)<64){
        handoff={};return 64;
    }
    const auto child=ownedClawOn(slot,11,true);
    if(child>=64){handoff={};return 64;}
    const auto ownerGeneration=ActorLifetime::generation(slot);
    const auto childGeneration=ActorLifetime::generation(child);
    if(handoff.child==child&&handoff.childGeneration==childGeneration&&handoff.ownerGeneration==ownerGeneration)
        return ++handoff.updates<=4?child:64;
    // Mode 5 selects the original harmless left-hand action 4. Old right-hand
    // contact remains blocked until native pose setup publishes attachment 5.
    handoff={ownerGeneration,childGeneration,child,0};
    const auto handle=requestChildMode(static_cast<uint8_t>(slot),5,0);
    const bool queued=handle<255&&ActorLifetime::generation(slot)==ownerGeneration&&
        ActorLifetime::generation(child)==childGeneration&&handle==actor(child)[0x282d];
    if(traceBindings){
        const auto item=actor(child);
        char line[176];
        snprintf(line,sizeof(line),"Native Claw transfer: parent=%u child=%u queued=%u current_kind=%u current_parent=%u hand=%u.",
            slot,child,queued?1u:0u,at<uint16_t>(item,0x2810),item[0x283c],item[0x283f]);
        logLine(line);
    }
    if(queued)return child;
    handoff.updates=4;
    return 64;
}
bool controlLeftClaw(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t active){
    if(child>=64||active>1||ActorLifetime::generation(child)!=childGeneration||
       ownedLeftClaw(parent)!=child||woundMask(parent)!=2)return false;
    const auto parentGeneration=ActorLifetime::generation(parent);
    const auto handle=requestChildMode(static_cast<uint8_t>(parent),active?6:5,0);
    return handle<255&&ActorLifetime::generation(parent)==parentGeneration&&
        ActorLifetime::generation(child)==childGeneration&&ownedLeftClaw(parent)==child&&handle==actor(child)[0x282d];
}
bool controlRightClaw(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode){
    if(child>=64||mode>1||ActorLifetime::generation(child)!=childGeneration||
       ownedRightClaw(parent)!=child)return false;
    const auto parentGeneration=ActorLifetime::generation(parent);
    const auto result=requestChildMode(static_cast<uint8_t>(parent),mode,0);
    return result<255&&ActorLifetime::generation(parent)==parentGeneration&&
        ActorLifetime::generation(child)==childGeneration&&ownedRightClaw(parent)==child&&
        result==actor(child)[0x282d];
}
bool ownsInfantryFirearm(unsigned slot,unsigned member){
    if(!ownerOf||!slot||slot>=64||member>1)return false;
    const auto parent=actor(slot);
    const auto kind=at<uint16_t>(parent,0x2810);
    if(parent[0x282a]||parent[0x288c]>=32||(kind!=13&&kind!=19))return false;
    const auto registry=base+0xdf62e0+32*parent[0x288c];
    const auto firearm=at<uint16_t>(registry,14+member*2);
    const unsigned childSlot=registry[4+member];
    if(!childSlot||childSlot>=64)return false;
    // Native catalog 3215/3219, type 2. Check that the original firing
    // binding actually belongs to this soldier's live inventory member.
    const bool army=kind==13&&member==1&&firearm==14;
    const bool swatHandgun=kind==19&&member==0&&firearm==36;
    const bool swatMachineGun=kind==19&&member==0&&firearm==418;
    if(!army&&!swatHandgun&&!swatMachineGun)return false;
    const auto child=actor(childSlot);
    if(child[0x282a]!=2||child[0x283c]!=slot||child[0x283f]!=11||
       at<uint16_t>(child,0x2810)!=firearm||ownerOf(child[0x2832])!=slot)return false;
    const auto params=at<Byte*>(child,0x26e0);
    const auto model=at<Byte*>(child,0x26e8);
    const unsigned size=army?1184:swatHandgun?1520:1952;
    const unsigned binding=army?0x148:swatHandgun?0x54:0x9c;
    const char* name=army?"amy_gun":swatHandgun?"h_gun":"sw_mgun";
    if(!readable(params,binding+6)||!readable(model,sizeof(Byte*)))return false;
    const auto rawModel=at<Byte*>(model,0);
    const size_t namesize=strlen(name)+1;
    return !memcmp(params,"itm_dat2",8)&&at<uint32_t>(params,12)==size&&
        at<uint16_t>(params,binding)==(army?2:6)&&at<uint16_t>(params,binding+2)==kind&&
        at<uint16_t>(params,binding+4)==0xb00&&readable(rawModel,80+namesize)&&
        !memcmp(rawModel,"TMC\0",4)&&!memcmp(rawModel+80,name,namesize);
}
unsigned ownedSamuraiSword(unsigned slot){
    constexpr uint16_t swordKind=362;
    // The live registry owns item 362. Its exact native type-2 row binds 322.
    if(!ownerOf||!slot||slot>=64||woundMask(slot)!=4||!originalSwordDescriptor(swordKind,322))return 64;
    const auto parent=actor(slot);
    const auto kind=at<uint16_t>(parent,0x2810);
    if(parent[0x282a]||parent[0x288c]>=32||!samuraiKind(kind))return 64;
    const auto rig=profileForModel(at<Byte*>(parent,0x26e8),kind);
    if(!rig||(rig->name!="rider"&&rig->name!="g_rid")||rig->bones!=15)return 64;
    const auto registry=base+0xdf62e0+parent[0x288c]*32;
    const unsigned child=registry[4];
    if(!child||child>=64||at<uint16_t>(registry,14)!=swordKind)return 64;
    const auto sword=actor(child);
    return sword[0x282a]==2&&at<uint16_t>(sword,0x2810)==swordKind&&sword[0x283c]==slot&&
        sword[0x283f]==11&&ownerOf(sword[0x2832])==slot?child:64;
}
bool controlSamuraiSword(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode){
    if(!requestChildMode||child>=64||mode>1||ActorLifetime::generation(child)!=childGeneration||
       ownedSamuraiSword(parent)!=child)return false;
    const auto parentGeneration=ActorLifetime::generation(parent);
    const auto result=requestChildMode(static_cast<uint8_t>(parent),mode,0);
    return result<255&&ActorLifetime::generation(parent)==parentGeneration&&
        ActorLifetime::generation(child)==childGeneration&&ownedSamuraiSword(parent)==child;
}
static bool detachedSai(const WoundProfile& rig,Byte* blade,unsigned slot,uint8_t mask){
    if(blade[0x282a]!=2||at<uint16_t>(blade,0x2810)!=SaiKind||blade[0x283c]!=slot||
       ownerOf(blade[0x2832])!=slot)return false;
    // The native child pose resolver (5b46c0) uses this byte as the
    // attachment bone on the owning actor. Slots 0 and 1 may use the same sai.
    const unsigned bone=blade[0x283f];
    if(bone>=rig.bones)return false;
    for(const auto part:{RightArm,LeftArm}){
        const auto& cut=partProfiles[part];
        if((mask&(1u<<cut.category))&&descendant(rig,bone,cut.root))return true;
    }
    return false;
}
static bool retireDetachedSai(unsigned slot,const WoundProfile& rig){
    if(!requestChildMode||!ownerOf)return false;
    auto parent=actor(slot);
    const unsigned index=parent[0x288c];
    const auto generation=ActorLifetime::generation(slot);
    if(parent[0x282a]!=0||index>=32)return false;
    auto registry=base+0xdf62e0+index*32;
    bool retired=false;
    for(uint16_t member:{0,1}){
        const auto mask=woundMask(slot);
        if(!mask)break;
        const unsigned child=registry[4+member];
        if(child>=64||at<uint16_t>(registry,14+member*2)!=SaiKind||
           !detachedSai(rig,actor(child),slot,mask))continue;
        requestChildMode(static_cast<uint8_t>(slot),4,member);
        if(ActorLifetime::generation(slot)!=generation||parent[0x288c]!=index||
           parent[0x282a]!=0||at<uint16_t>(parent,0x2810)!=SamuraiMageKind)return false;
        retired|=at<uint16_t>(registry,14+member*2)==65535&&registry[4+member]==255;
    }
    return retired;
}
#include "wound_equipment.inl"
bool blocksWeapon(Byte* source){
    if(!enabled||!ownerOf||source[0x282a]!=2)return false;
    const auto kind=at<uint16_t>(source,0x2810);

    const unsigned slot=ownerOf(source[0x2832]);
    if(slot>=64)return false;
    auto parent=actor(slot);
    const auto parentKind=at<uint16_t>(parent,0x2810);
    if(kind==SaiKind){
        if(parentKind!=SamuraiMageKind)return false;
        const auto mask=woundMask(slot);
        if(!mask)return false;
        const auto* rig=profileForModel(at<Byte*>(parent,0x26e8),parentKind);
        return rig&&detachedSai(*rig,source,slot,mask);
    }
    const auto mask=woundMask(slot);
    if(mask){
        const auto rig=profileForModel(at<Byte*>(parent,0x26e8),parentKind);
        if(rig&&(ownedDetachedItem(source,slot,*rig,mask)||detachedItemLease(source,slot,*rig,mask)))return true;
    }
    return kind==17&&ninjaKind(parentKind)&&(mask&((1u<<1)|(1u<<5)))!=0;
}
void maintainEquipment(unsigned slot){
    if(slot==0||slot>=64||!enabled)return;
    const auto mask=woundMask(slot);
    if(!mask)return;
    auto parent=actor(slot);
    const auto kind=at<uint16_t>(parent,0x2810);
    if(!woundKind(kind))return;
    const bool claw=kind==17||kind==22||kind==95;
    constexpr auto armCuts=(1u<<partProfiles[RightArm].category)|(1u<<partProfiles[LeftArm].category);
    if(!(mask&armCuts)){
        // Equipment retirement only inspects detached arm bones. Preserve
        // the stock inventory on knee-only wounds without a model lookup.
        if(claw)leftClawHandoffs[slot]={};
        return;
    }
    const auto index=parent[0x288c];
    if(parent[0x282a]!=0||index>=32)return;
    const auto inventory=base+0xdf62e0+index*32;
    const auto hasOwnedMember=[&](unsigned member){
        const unsigned childSlot=inventory[4+member];
        if(childSlot>=64||!ownerOf)return false;
        const auto child=actor(childSlot);
        return child[0x282a]==2&&at<uint16_t>(child,0x2810)==at<uint16_t>(inventory,14+2*member)&&
            ownerOf(child[0x2832])==slot;
    };
    if(!hasOwnedMember(0)&&!hasOwnedMember(1)){
        // A stowed or recycled registry slot cannot retire an item or
        // finish a pending Claw handoff. Avoid opening the model for it.
        if(claw)leftClawHandoffs[slot]={};
        return;
    }
    if(kind!=SamuraiMageKind){
        const auto rig=profileForModel(at<Byte*>(parent,0x26e8),kind);
        if(rig&&woundMask(slot)){
            const auto transferringClaw=claw?moveClawToSurvivingHand(slot):64;
            retireDetachedItems(slot,*rig,transferringClaw);
        }
    }
    if(kind==SamuraiMageKind){
        if(!woundMask(slot))return;
        const auto* rig=profileForModel(at<Byte*>(parent,0x26e8),kind);
        if(rig)retireDetachedSai(slot,*rig);
    }else if(woundMask(slot)&(1u<<partProfiles[RightArm].category)){
        const auto child=ownedNinjaKatana(slot);
        if(child>=64)return;
        const auto rig=profileForModel(at<Byte*>(parent,0x26e8),kind);
        if(!rig||!detachedItemLease(actor(child),slot,*rig,woundMask(slot)))retireDetachedWeapon(slot);
    }
}
static std::array<float,16> multiply(const float* a,const float* b){
    std::array<float,16> c{};for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)for(unsigned k=0;k<4;k++)c[i*4+j]+=a[i*4+k]*b[k*4+j];return c;
}
static std::array<float,16> unpackPalette(const Byte* packed){
    std::array<float,16> m{};m[15]=1;
    for(unsigned row=0;row<4;row++)for(unsigned col=0;col<3;col++)
        m[row*4+col]=*reinterpret_cast<const float*>(packed+4*(col*4+row));
    return m;
}
static void packPalette(Byte* packed,const float* m){
    for(unsigned row=0;row<4;row++)for(unsigned col=0;col<3;col++)
        at<float>(packed,4*(col*4+row))=m[row*4+col];
}
static void copyRenderContext(Byte* target,Byte* source){
    // These are this frame's state-command pointers and native fade object.
    // Never replay lighting/material commands retained from the sever frame.
    memcpy(target+0x40,source+0x40,0x98);
}
static bool copyCapSurfaceContext(Byte* cap,Byte* anchor){
    copyRenderContext(cap,anchor);
    const unsigned first=at<uint32_t>(cap,0xc8),count=at<uint32_t>(cap,0xcc);
    if(first>16||count>16-first)return false;
    auto capInfo=at<Byte*>(cap,0x130);
    auto anchorInfo=at<Byte*>(anchor,0x130);
    for(unsigned i=first;i<first+count;++i){
        auto& command=at<Byte*>(cap,0x48+i*8);
        if(!command||at<Byte*>(command)!=base+0x9a0970)continue;
        if(at<Byte*>(command,0x10)==capInfo)continue;
        if(!frameAllocate||at<Byte*>(command,0x10)!=anchorInfo)return false;
        // DepthShadowSetting captures the submitting node's ObjInfo. Its
        // lookup uses the new cap's material ordinal, so keep the same frame
        // command and rebind its private copy to the cap's own directory.
        auto rebound=frameAllocate(0x20);
        if(!rebound)return false;
        memcpy(rebound,command,0x20);
        at<Byte*>(rebound,0x10)=capInfo;
        command=rebound;
        if(traceBindings){
            static std::atomic<bool> logged=false;
            if(!logged.exchange(true,std::memory_order_relaxed))
                logLine("Wound surface: native depth command rebound to the fitted cap material.");
        }
    }
    return true;
}
static Byte* capDrawNode(Injury& wound,Byte* anchor,bool fragment,const Byte* options=nullptr){
    auto surface=fragment?wound.fragmentNeckSurface.data():wound.bodyNeckSurface.data();
    if(wound.hasNeckSurface&&copyCapSurfaceContext(surface,anchor))return surface;
    auto standard=fragment?wound.fragmentCapNode.data():wound.bodyCapNode.data();
    const auto mesh=fragment?wound.fragmentCap:wound.cap;
    const bool fitted=mesh&&capPalette(mesh->capKind)!=WoundSurface::Palette::Stock;
    const bool nativeDepth=fitted&&copyCapSurfaceContext(standard,anchor);
    if(!nativeDepth)copyRenderContext(standard,anchor);
    if(options&&fitted&&samuraiKind(wound.kind)){
        // Keep exactly one color route in each submission. The original
        // renderer handles faded opaque packets via its transparent path.
        const auto flags=options[0x18];
        const unsigned group=(flags&0x02)||!(flags&0x08)?0x168u:0x198u;
        for(unsigned pass:{0x150u,0x168u,0x198u})
            at<Byte*>(standard,pass+8)=at<Byte*>(standard,pass);
        setCapMaterialRange(standard,group,*mesh);
        if(nativeDepth&&(flags&0x01)&&at<Byte*>(anchor,0x150)!=at<Byte*>(anchor,0x158))
            setCapMaterialRange(standard,0x150,*mesh);
    }
    return standard;
}
template<class Capture>
static bool visitNativeRenderList(Byte* model,uint64_t missing,Capture capture){
    // The verified native lookup walks from the same head and returns
    // the first matching ID. Ignore alternate nodes after the first.
    static_assert(MaxRenderNodes<=64);
    auto node=at<Byte*>(model,24);
    for(unsigned traversed=0;node&&missing&&traversed<MaxRenderNodes;++traversed){
        const auto id=at<uint32_t>(node,0xe8);
        if(id<MaxRenderNodes){
            const auto bit=uint64_t{1}<<id;
            if(missing&bit){
                capture(id,node);
                missing&=~bit;
            }
        }
        if(!missing)return true;
        node=at<Byte*>(node,0xf8);
    }
    return !missing;
}
static bool captureConnectorLimbs(Connector& connector,Byte* model,unsigned bones){
    if(!bones||bones>MaxRigBones)return false;
    if(nativeConnectorList)
        return visitNativeRenderList(model,(uint64_t{1}<<bones)-1,[&](unsigned id,Byte* node){
            memcpy(connector.limb[id].data(),node,64);
        });
    for(unsigned id=0;id<bones;++id){
        const auto limb=nodeAt(model+16,id);
        if(!limb)return false;
        memcpy(connector.limb[id].data(),limb,64);
    }
    return true;
}
static bool captureCutNodes(Byte* model,uint64_t requested,std::array<Byte*,MaxRenderNodes>& nodes){
    if(nativeConnectorList&&visitNativeRenderList(model,requested,[&](unsigned id,Byte* node){
        nodes[id]=node;
    }))return true;
    // Keep the original lookup for an unfamiliar executable or a native
    // list whose valid nodes exceed the bounded snapshot.
    for(auto pending=requested;pending;pending&=pending-1){
        const auto id=static_cast<unsigned>(__builtin_ctzll(pending));
        nodes[id]=nodeAt(model+16,id);
        if(!nodes[id])return false;
    }
    return true;
}

static void rememberConnector(Byte* node){
    auto id=at<uint32_t>(node,0xe8);
    if(id<17||id>=(gallaArmsEnabled?MaxRenderNodes:GeninRenderNodes)||at<uint32_t>(node,0x11c)!=4)return;
    for(unsigned i=1;i<32;i++){
        const auto generation=ActorLifetime::generation(i);
        auto a=actor(i);const auto kind=at<uint16_t>(a,0x2810);
        if(a[0x282a]!=0||!woundKind(kind)||
           (kind==33?(!gallaArmsEnabled||a[0x284b]!=22||id<24):(a[0x284b]!=15||id>=GeninRenderNodes)))continue;
        auto model=at<Byte*>(a,0x26e8);auto& c=connectorCache[i][id];
        const auto resource=at<uintptr_t>(a,0x26d0);
        const auto index=a[0x288c];
        const bool bound=c.generation==generation&&c.model==model&&c.index==index&&c.resource==resource&&c.source;
        if(!bound){
            if(!readable(model,24))continue;
            auto source=nodeAt(model+16,id);
            if(!source||ActorLifetime::generation(i)!=generation)continue;
            // Cache the resolved identity even when another actor submitted
            // this draw. Snapshot the palette only on the exact owner below.
            c.valid=false;
            c.generation=generation;c.index=index;c.resource=resource;c.model=model;c.source=source;
        }
        if(c.source!=node)continue;
        // Once this exact engine-owned node is bound, its command pointer is
        // produced by663f40 for this submission. Keep address-space queries
        // out of that established native submission's hot path.
        auto palette=at<Byte*>(node,0xe0);
        if(!palette||at<Byte*>(palette)!=base+0x9a0838)return;
        c.valid=false;
        if(!captureConnectorLimbs(c,model,a[0x284b]))return;
        memcpy(c.node.data(),node,c.node.size());memcpy(c.palette.data(),palette,c.palette.size());
        c.birth={unpackPalette(palette+0x10),unpackPalette(palette+0x50)};
        if(ActorLifetime::generation(i)!=generation)return;
        c.valid=true;return;
    }
}
static bool sameConnectorBirth(const Connector& c,const Injury& w){
    if(!c.valid||c.generation!=w.generation||c.index!=w.index||c.resource!=w.resource||c.model!=w.model)return false;
    for(unsigned j=0;j<w.rigidCount;j++)if(c.limb[w.rigidIds[j]]!=w.birth[j])return false;
    return true;
}
static bool submitConnector(Connector& c,Byte* fragment,const float* delta,Byte* options,Draw original){
    if(!c.valid||!frameAllocate)return false;
    auto n=c.node.data();copyRenderContext(n,fragment);
    auto start=at<uint32_t>(n,0xc8),count=at<uint32_t>(n,0xcc);
    if(!start||start>16||count>16-start)return false;
    // 663f40 uses this same double-buffered native arena for its 0x90-byte
    // dual-bone command. The queued packet copies its pointer, not the data.
    auto command=frameAllocate(0x90);if(!command)return false;
    memcpy(command,c.palette.data(),c.palette.size());
    for(unsigned j=0;j<2;j++){
        auto m=multiply(c.birth[j].data(),delta);packPalette(command+0x10+j*0x40,m.data());
    }
    at<Byte*>(n,0xe0)=command;at<Byte*>(n,0x48+(start-1)*8)=command;
    at<uint32_t>(n,0xc8)=start-1;at<uint32_t>(n,0xcc)=count+1;
    n[0xec]=n[0xed]=1;original(n,options);return true;
}
bool nativeDetachedNode(Byte* node,Byte* effect,Byte* owner,Byte* geometry){
    // The native effect pool can recycle this address for the OT head cut.
    // Owner identity alone is insufficient once the original arm has expired.
    // Equality must precede every effect dereference: an expired pointer is
    // inert unless the engine is submitting that exact native node now.
    // The current submission establishes its lifetime. Check the original
    // detached-mesh class as well as owner and geometry when the pool reuses
    // an address. VirtualQuery here stalls both prepare and extra passes
    // throughout the fragment lifetime on the real renderer's heap.
    return effect&&reinterpret_cast<uintptr_t>(node)==reinterpret_cast<uintptr_t>(effect)+0xa0&&
        at<Byte*>(effect)==base+0x954010&&at<Byte*>(effect,0x90)==owner&&at<Byte*>(node,0x128)==geometry;
}
static bool isFragmentSubmission(const Injury& w,const Byte* node){
    return w.effect&&reinterpret_cast<uintptr_t>(node)==reinterpret_cast<uintptr_t>(w.effect)+0xa0;
}
static bool matchesFragment(const Injury& w,Byte* node,unsigned slot){
    return nativeDetachedNode(node,w.effect,actor(slot),w.fragmentGeometry);
}
Byte* prepareDraw(Byte* node,bool fragment){
    Byte* submitted=node;
    if(node[0xed])rememberConnector(node);
    uint64_t woundedActors=0,detachedSwordOwners=0;
    for(auto pending=activeSlots.to_ullong()&~1ull;pending;pending&=pending-1){
        const auto i=static_cast<unsigned>(__builtin_ctzll(pending));
        const auto mask=woundMask(i);
        if(!mask)continue;
        const auto actorBit=uint64_t{1}<<i;
        woundedActors|=actorBit;
        if((mask&((1u<<1)|(1u<<5)))&&ninjaKind(at<uint16_t>(actor(i),0x2810)))
            detachedSwordOwners|=actorBit;
        for(auto& w:injuries[i])if(w.active)for(auto p:w.hidden){
            if(!p)break;
            if(p[0xed])p[0xed]=0;
        }
    }
    // Native retirement can clear the inventory before the sword's last draw.
    // Use current native owner handles for all wounded owners in one pass.
    if(detachedSwordOwners&&ownerOf)for(unsigned j=1;j<64;j++){
        const auto item=actor(j);
        if(item[0x282a]!=2||at<uint16_t>(item,0x2810)!=17)continue;
        const unsigned owner=ownerOf(item[0x2832]);
        if(owner>=64||!(detachedSwordOwners&(uint64_t{1}<<owner)))continue;
        const auto model=at<Byte*>(item,0x26e8);
        const auto generation=ActorLifetime::generation(j);
        const auto resource=at<uintptr_t>(item,0x26d0);
        const auto index=item[0x288c];
        auto& cached=renderSwordNodes[j];
        if(!cached.root||cached.generation!=generation||cached.resource!=resource||
           cached.model!=model||cached.index!=index){
            if(!readable(model,24))continue;
            const auto root=nodeAt(model+16,0);
            if(!root)continue;
            cached={generation,resource,model,root,index};
        }
        if(ActorLifetime::generation(j)==generation&&cached.root[0xed])cached.root[0xed]=0;
    }
    for(auto pending=woundedActors;pending;pending&=pending-1){
        const unsigned i=static_cast<unsigned>(__builtin_ctzll(pending));
        for(auto& w:injuries[i])if(w.active){
        if(w.bodyShell&&w.bodyDetachedBy<0&&node==w.chest&&node[0xed]){
            bindCapNode(w.bodyShellNode.data(),node,*w.bodyShell);
            submitted=w.bodyShellNode.data();
        }
        if((w.crushed||fragment||w.fragmentShell)&&matchesFragment(w,node,i)){
            // The native fragment still owns its physics and lifetime. A
            // crush submits only the socket and the burst, including in shadows.
            if(w.crushed)return nullptr;
            memcpy(w.fragmentDelta.data(),node,64);
            auto& delta=w.fragmentDelta;
            for(unsigned j=0;j<3;j++)delta[12+j]-=w.fragmentOrigin[0]*delta[j]+w.fragmentOrigin[1]*delta[4+j]+w.fragmentOrigin[2]*delta[8+j];
            // 543790 rebuilds the native rigid matrix; 8084e0 snapshots the
            // submitted matrix into a render command. Multiple passes may
            // submit the same node before physics runs again. Apply the birth
            // correction to a retained private node, never to the native input.
            if(w.fragmentShell)bindCapNode(w.fragmentNode.data(),node,*w.fragmentShell);
            else memcpy(w.fragmentNode.data(),node,w.fragmentNode.size());
            auto matrix=multiply(w.birth[0].data(),delta.data());
            memcpy(w.fragmentNode.data(),matrix.data(),64);
            submitted=w.fragmentNode.data();
        }
        }
    }
    return submitted;
}
static bool submitSamuraiFragmentCap(unsigned slot,const Injury& wound,const Mesh& mesh,
                                     Byte* anchor,const Byte* options,const float* matrix){
    if(!queueSamuraiCap||!options||!samuraiKind(wound.kind)||
       (wound.part!=LeftArm&&wound.part!=RightArm))return false;
    const bool color=anchor[0xed]&&(options[0x18]&0x0a)!=0;
    const auto& geometry=capData[mesh.capKind];
    float opacity=0;
    if(color){
        // The exact native draw reads this same fade method on the current
        // anchor. Detached cap visibility follows its owning native effect.
        auto fade=anchor+0x40;
        const auto methods=at<Byte*>(fade);
        if(!methods)return false;
        const auto alpha=at<float(*)(Byte*)>(methods,8);
        opacity=alpha(fade);
    }
    const auto side=slot*4+(wound.part==LeftArm?3u:1u);
    return geometry.stride==28&&queueSamuraiCap(side,color,mesh.sourceDevice,
        mesh.vertexBuffer,mesh.indexBuffer,static_cast<unsigned>(geometry.indices.size()),matrix,opacity);
}
void drawExtra(Byte* node,Byte* options,Draw original){
    for(auto pending=activeSlots.to_ullong()&~1ull;pending;pending&=pending-1){
        const auto i=static_cast<unsigned>(__builtin_ctzll(pending));
        auto& parts=injuries[i];
        // prepareDraw already refreshes each lease. Recheck after the native
        // draw only for actors that can submit an extra on this node.
        const bool hasSubmission=std::any_of(parts.begin(),parts.end(),[node](const Injury& w){
            return w.active&&(node==w.chest||node==w.bodyVariant||isFragmentSubmission(w,node));
        });
        if(!hasSubmission||!injured(i))continue;
        for(auto& w:parts)if(w.active){
        // The model's optional body node is fixed for this checked actor
        // identity. Resolve it once at admission, not for every unrelated
        // scene submission and every accumulated shoulder wound.
        if(traceBindings&&(node==w.chest||node==w.bodyVariant)){
            auto& t=capSubmissionTrace[i][w.part];t.anchors.fetch_add(1,std::memory_order_relaxed);
            if(!node[0xed])t.hiddenAnchors.fetch_add(1,std::memory_order_relaxed);
        }
        if(w.cap&&w.bodyDetachedBy<0&&(node==w.chest||node==w.bodyVariant)&&node[0xed]){
            auto cap=capDrawNode(w,node,false,options);
            // The Samurai armor rim is identical on both torso variants.
            // Submit its closure with the same live node matrix and options
            // as the armor, in the native queue that stages the torso draw.
            const auto anchor=samuraiKind(w.kind)?node:w.chest;
            memcpy(cap,anchor,64);original(cap,options);
            submittedCapTrace(i,w,cap,node,options,false);
        }
        // Native fragment physics owns the independent origin and lifetime.
        if(matchesFragment(w,node,i)){
            auto delta=w.fragmentDelta.data();
            auto matrix=multiply(w.birth[0].data(),delta);
            for(unsigned j=0;j+1<w.rigidCount;j++){auto n=w.pieces[j].data();matrix=multiply(w.birth[j+1].data(),delta);memcpy(n,matrix.data(),64);copyRenderContext(n,node);original(n,options);}
            if(w.fragmentCap){
                matrix=multiply(w.birth[0].data(),delta);
                if(!submitSamuraiFragmentCap(i,w,*w.fragmentCap,node,options,matrix.data())){
                    auto cap=capDrawNode(w,node,true,options);
                    memcpy(cap,matrix.data(),64);original(cap,options);
                    submittedCapTrace(i,w,cap,node,options,true);
                }
            }
            for(unsigned j=0;j<w.connectorCount;j++)submitConnector(w.connectors[j],node,delta,options,original);
            // An ancestor cut owns caps that used to follow its body bones.
            // The earlier detached limb remains on its own native effect.
            for(auto& old:injuries[i])if(old.active&&old.cap&&old.bodyDetachedBy==static_cast<int>(w.part)){
                auto carried=capDrawNode(old,node,false,options);matrix=multiply(old.bodyBirth.data(),delta);
                memcpy(carried,matrix.data(),64);original(carried,options);
            }
        }
        }
    }
}
static bool alreadyHidden(const WoundProfile& model,unsigned slot,unsigned node){
    for(const auto& old:injuries[slot])if(old.active&&
        descendant(model,node,old.cutRoot==255?partForRig(model,old.part).root:old.cutRoot))return true;
    return false;
}
static bool cutProfile(const WoundProfile& rig,Part part,CutStyle style,PartProfile& selected){
    selected=partForRig(rig,part);
    switch(style){
    case CutStyle::Standard:return true;
    case CutStyle::ArioWaist:return rig.kind==77&&part==Torso;
    case CutStyle::GallaWaist:return rig.kind==33&&part==Torso;
    case CutStyle::ArioForearm:
        if(rig.kind!=77||(part!=RightArm&&part!=LeftForearm))return false;
        if(part==RightArm)selected={"right-forearm",L"right-arm",10,14,1,false};
        return true;
    case CutStyle::CatForearm:
        if((rig.kind!=85&&rig.kind!=109)||(part!=RightArm&&part!=LeftForearm))return false;
        if(part==RightArm)selected={"right-forearm",L"right-arm",10,14,1,false};
        return true;
    case CutStyle::MechForearm:
        if(rig.kind!=92||part!=RightArm)return false;
        selected={"right-forearm",L"right-arm",10,14,1,false};return true;
    case CutStyle::MechFoot:
        if(rig.kind!=92||part!=LeftLeg)return false;
        selected={"left-foot",L"left-leg",3,7,4,false};return true;
    case CutStyle::MechHand:
        if(rig.kind!=92||part!=RightArm)return false;
        selected={"right-hand",L"right-arm",11,10,1,false};return true;
    case CutStyle::MechBody:
        if(rig.kind!=92||part!=Torso)return false;
        selected={"body-release",L"torso",2,2,5,true};return true;
    }
    return false;
}
static bool livingTorso(CutStyle style){
    return style==CutStyle::ArioWaist||style==CutStyle::GallaWaist||style==CutStyle::MechBody;
}
static bool usesStockFragment(CutStyle style){
    return style!=CutStyle::Standard&&style!=CutStyle::GallaWaist&&style!=CutStyle::MechForearm;
}
static unsigned forearmCapIndex(const WoundProfile& rig,Part part){
    if(rig.kind==92)return ForearmCapStart+4;
    return ForearmCapStart+(rig.kind==109?2:0)+(part==LeftForearm?1:0);
}
static bool capPairReady(unsigned family,Part part,CutStyle style){
    if(style==CutStyle::CatForearm||style==CutStyle::MechForearm){
        const auto index=forearmCapIndex(woundProfiles[family],part);
        return !capData[index].vertices.empty()&&
            (style==CutStyle::CatForearm||!capData[index+1].vertices.empty());
    }
    if(style==CutStyle::MechHand)return mechWristReady;
    if(usesStockFragment(style))return true;
    return family?otherPartsReady[family-1][part]:partReady[part];
}
static unsigned capTemplateId(const WoundProfile& rig,Part part){
    // Mage shoulder surfaces use the torso variant's first material.
    return rig.kind==SamuraiMageKind&&part<=LeftArm?16u:rig.capTemplateNode;
}
void prepareCommonCapBuffer(ID3D11Device* device){
    if(!enabled||(device&&(device->GetCreationFlags()&D3D11_CREATE_DEVICE_SINGLETHREADED)))return;
    static unsigned nextSlot=1;
    static std::array<bool,capData.size()> attempted{};
    static_assert(WoundProfileCount<=32&&CapCount+2*joninNeckReady.size()<=32);
    std::array<unsigned,WoundProfileCount> coldCaps{};
    uint32_t coldFamilies=0;
    for(unsigned family=0;family<WoundProfileCount;++family){
        const auto markCold=[&](unsigned local,unsigned which){
            if(!cachedCapBuffers[which].device&&!attempted[which])coldCaps[family]|=1u<<local;
        };
        for(auto part:{RightArm,LeftArm,LeftLeg,RightLeg}){
            // Brown Ninja Nunchaku finishers can publish both leg cuts on frame 1.
            if(!capPairReady(family,part,CutStyle::Standard))continue;
            for(unsigned local:{2u*part,2u*part+1})markCold(local,family*CapCount+local);
        }
        if(woundProfiles[family].name=="jonin")
            for(unsigned part=0;part<joninNeckReady.size();++part)if(joninNeckReady[part])
                for(unsigned local:{2*part,2*part+1})markCold(CapCount+local,JoninNeckCapStart+local);
        if(coldCaps[family])coldFamilies|=uint32_t{1}<<family;
    }
    if(!coldFamilies)return;
    for(unsigned n=0;n<63;++n){
        const unsigned slot=1+(nextSlot-1+n)%63;
        const auto a=actor(slot);
        const auto kind=at<uint16_t>(a,0x2810);
        if(a[0x282a]||a[0x288c]>=32)continue;
        bool needsCap=false;
        for(auto pending=coldFamilies;pending;pending&=pending-1){
            const auto family=static_cast<unsigned>(__builtin_ctz(pending));
            if(woundProfiles[family].bones==a[0x284b]&&matchingWoundKind(family,kind)){
                needsCap=true;
                break;
            }
        }
        if(!needsCap||!at<uint16_t>(stats(a),0x76))continue;
        const auto model=at<Byte*>(a,0x26e8);
        const auto family=woundFamily(model,kind);
        if(family>=WoundProfileCount||!coldCaps[family]||a[0x284b]!=woundProfiles[family].bones)continue;
        const auto& rig=woundProfiles[family];
        const auto local=static_cast<unsigned>(__builtin_ctz(coldCaps[family]));
        const bool fittedNeck=local>=CapCount;
        const auto part=static_cast<Part>((fittedNeck?local-CapCount:local)/2);
        const auto which=fittedNeck?JoninNeckCapStart+local-CapCount:family*CapCount+local;
        nextSlot=slot%63+1;
        RenderProfile::Scope profile(RenderProfile::CapWarmup);
        // Use the intact model's verified native buffer device even before the
        // effects renderer has published one. Keep preparation on safe idle
        // updates and leave most descriptor slots for actual cuts.
        if(nodeAt&&retained.size()<40){
            const auto node=nodeAt(model+16,capTemplateId(rig,part));
            CapSource source;
            if(readCapSource(node,fittedNeck?6u:rig.capMaterial,capData[which].stride,source,device)&&
               !(source.device->GetCreationFlags()&D3D11_CREATE_DEVICE_SINGLETHREADED)){
                attempted[which]=true;
                if(makeCap(source,which))return;
            }
        }
        if(!device)return;
        attempted[which]=true;
        ID3D11Buffer *vertices=nullptr,*indices=nullptr;
        bool reused=false;
        if(acquireCapBuffers(device,which,&vertices,&indices,reused)){
            vertices->Release();indices->Release();
        }
        return;
    }
}
bool pairedCutReady(unsigned slot,Part part,CutStyle style){
    if(!enabled||!spawn||!hide||!nodeAt||!slot||slot>=64||part>=PartCount)return false;
    auto a=actor(slot);
    if(a[0x282a]||a[0x288c]>=32||!at<uint16_t>(stats(a),0x76))return false;
    const auto model=at<Byte*>(a,0x26e8);
    const unsigned family=woundFamily(model,at<uint16_t>(a,0x2810));
    if(family==WoundProfileCount)return false;
    const auto& rig=woundProfiles[family];
    PartProfile patch;
    if(a[0x284b]!=rig.bones||(rig.kind==33&&!gallaArmsEnabled)||
       !cutProfile(rig,part,style,patch)||!capPairReady(family,part,style))return false;
    auto root=nodeAt(model+16,patch.root),anchor=nodeAt(model+16,patch.bodyAnchor);
    return readable(root,0x130)&&readable(anchor,0x130)&&root[0xed]&&at<Byte*>(root,0x128);
}
static bool publishWound(Byte* victim,uint16_t before,uint16_t motion,const HitContext* hit,
                         unsigned authoredPart=PartCount,uint16_t* sourceReaction=nullptr,
                         PartSelection fatalSelection={},CutStyle style=CutStyle::Standard,
                         WeaponOpening weaponOpening=WeaponOpening::None,bool crushed=false,bool alternateSword=false,
                         uint16_t equipped=0){
    if(!enabled||victim[0x282a]!=0||victim[0x288c]>=32||!woundKind(at<uint16_t>(victim,0x2810)))return false;
    const bool paired=authoredPart<PartCount;
    const bool naturalContact=!paired&&testPart<0;
    const unsigned hp=at<uint16_t>(stats(victim),0x76);
    const bool fatalTorso=paired&&authoredPart==Torso&&!livingTorso(style);
    const bool fatalOpening=fatalSelection.part<PartCount;
    if(paired?(fatalTorso?hp!=0:!hp):hp>=before)return false;
    if(fatalOpening&&(hp||!naturalContact))return false;
    unsigned slot=static_cast<unsigned>((victim-actor(0))/0x2890);if(slot==0||slot>=64)return false;
    const auto generation=ActorLifetime::generation(slot);
    const auto index=victim[0x288c];
    const auto resource=at<uintptr_t>(victim,0x26d0);
    const auto model=at<Byte*>(victim,0x26e8);
    const auto kind=at<uint16_t>(victim,0x2810);
    const unsigned family=woundFamily(model,kind);
    if(family==WoundProfileCount)return false;
    const auto& rig=woundProfiles[family];
    const bool galla=rig.kind==33;
    if(victim[0x284b]!=rig.bones||(galla&&!gallaArmsEnabled))return false;
    InjuryOperation operation(slot,generation,index,resource,model);
    if(!operation.owns())return false;
    const auto sameActor=[&](){return operation.owns()&&ActorLifetime::generation(slot)==generation&&
        victim[0x282a]==0&&at<uint16_t>(victim,0x2810)==kind&&victim[0x284b]==rig.bones&&
        victim[0x288c]==index&&at<uintptr_t>(victim,0x26d0)==resource&&at<Byte*>(victim,0x26e8)==model;};
    injured(slot); // Retire a stale occupant before inspecting this actor's cuts.
    unsigned chance=paired?100:selectedDiagnosticChance(motion,testPart,testMotion,testChancePercent);
    unsigned selected=paired?authoredPart:testPart<0?PartCount:static_cast<unsigned>(testPart);
    PartSelection natural;
    if(naturalContact){
        // Consume only the selector input for this same real damage/occupant.
        // Grounding/context are observed native inputs; no state is forced.
        if(!hit||hit->generation!=generation||hit->motion!=motion||hit->beforeHp!=before||hit->index!=victim[0x288c]||
           hit->resource!=at<uintptr_t>(victim,0x26d0)||hit->model!=at<uintptr_t>(victim,0x26e8)||
           GetTickCount64()-hit->tick>250)return false;
        const auto current=woundMask(slot);
        if(fatalOpening){
            natural=fatalSelection;
        }else{
            // The original Genin 698 row can take the head after a surviving or
            // lethal 3196 contact. Shared script 820:502 defeats a surviving Genin.
            if(kind==14&&nativeFatalAerialHead&&!(current&1)&&victim[0x284d]){
                const auto head=selectAerialHead<698>(*hit,testChancePercent,[]{return randomUnit();});
                if(head.part==Head&&sameActor()&&nativeFatalAerialHead(victim,slot)){
                    if(!sameActor())return false;
                    char line[192];snprintf(line,sizeof(line),
                        "Flying Swallow Genin head cut: slot=%u hp=%u -> %u chance=%u source_reaction=%u",
                        slot,before,at<uint16_t>(stats(victim),0x76),head.chance,head.sourceReaction);
                    logLine(line);
                    return true;
                }
            }
            if(!hp||!sameActor())return false;
            if((rig.kind==92||rig.kind==77)&&nativeLivingHeadSever&&!current&&victim[0x284d]){
                auto roll=[](){return randomUnit();};
                const auto head=rig.kind==92?selectAerialHead<85>(*hit,testChancePercent,roll):
                                             selectAerialHead<79>(*hit,testChancePercent,roll);
                if(head.part==Head){
                    if(!sameActor()||!nativeLivingHeadSever(victim,slot)||!sameActor())return false;
                    char line[224];snprintf(line,sizeof(line),
                        "Natural head cut: slot=%u hp=%u -> %u chance=%u source_attack=%u source_reaction=%u",
                        slot,before,hp,head.chance,head.sourceAttack,head.sourceReaction);
                    logLine(line);
                    return true;
                }
            }
            if(weaponOpening!=WeaponOpening::None){
                natural=selectWeaponOpening(*hit,weaponOpening,testChancePercent,
                    []{return randomUnit();},current,weaponSeverParameters(rig),equipped);
            }else if(galla){
                if(!current)natural=selectGallaArm(*hit,testChancePercent,[]{return randomUnit();},before-hp);
            }else if(rig.kind==77){
                if(!current)natural=selectBladeFiendPart(*hit,testChancePercent,[]{return randomUnit();},before-hp,alternateSword);
            }else natural=selectContactPart(*hit,testChancePercent,[]{return randomUnit();},current,
                                           before-hp,kind==92?1181:severParameters(rig),alternateSword);
        }
        selected=natural.part;chance=natural.chance;
        // The current mechanized wounded route is qualified only for the
        // original right-arm loss. A selected left marker remains native.
        if(kind==92&&selected==LeftArm)return false;
    }
    if(!paired&&testPart==PartCount){
        // Explicit diagnostic sequence for same-actor composition. This is
        // not the original game's attack/reaction admission policy.
        const auto mask=woundMask(slot);selected=PartCount;
        for(unsigned p:{RightArm,LeftArm,LeftLeg,RightLeg})
            if(!(mask&(1u<<partProfiles[p].category))&&!alreadyHidden(rig,slot,partForRig(rig,p).root)){
                selected=p;break;
            }
    }
    if(selected>=PartCount)return false;
    const bool modelHead=galla&&selected==Head;
    const auto part=static_cast<Part>(selected);
    if(family&&((selected==Head&&!modelHead)||(!paired&&(part==RightLeg||part==Torso))))return false;
    if(!(selected==Head&&!family)&&!capPairReady(family,part,style))return false;
    if(samuraiKind(kind)&&!groundedSamurai(slot))return false;
    PartProfile profile;
    if(!cutProfile(rig,part,style,profile)||(style==CutStyle::MechBody&&victim[0x284d]))return false;
    // Native source sever publication rejects an already-set category bit.
    // Different cut heights in one arm/leg are alternatives, not additional
    // losses that may be stacked simply because their roots differ.
    if((naturalContact&&!hp&&!fatalOpening)||(profile.fatal&&hp&&!livingTorso(style)&&!(modelHead&&paired))||
       (woundMask(slot)&(1u<<profile.category))||alreadyHidden(rig,slot,profile.root))return false;
    if(!chance)return false;
    if(!paired&&testPart>=0){
        if(!chance||(chance<100&&static_cast<unsigned>(std::clamp(randomUnit(),0.0f,0.99999f)*100)>=chance))return false;
    }
    if(!sameActor())return false;
    if(selected==Head&&!modelHead){
        if((fatalOpening&&!victim[0x284d])||!sameActor())return false;
        // Reuse the guarded native MISCDATA rule, including its original
        // OPT neck/body variants. Ordinary fatal damage has already happened.
        const bool cut=nativeHeadSever&&nativeHeadSever(victim,slot);
        if(!sameActor())return false;
        if(cut)logLine("Part injury: part=head; native fatal cut, original neck/body variants.");
        return cut;
    }
    RenderProfile::Scope profileCut(RenderProfile::CutCommit);
    RenderProfile::Scope pairedCutProfile(RenderProfile::PairCut,paired);
    const auto prepareStarted=RenderProfile::now();
    const auto templateNode=capTemplateId(rig,part);
    if(rig.count>MaxRenderNodes||profile.root>=rig.count||
       profile.bodyAnchor>=MaxRenderNodes||templateNode>=MaxRenderNodes)return false;
    uint64_t branch=uint64_t{1}<<profile.root;
    for(unsigned id=0;id<rig.count;++id)
        if(descendant(rig,id,profile.root))branch|=uint64_t{1}<<id;
    const auto requested=branch|(uint64_t{1}<<profile.bodyAnchor)|(uint64_t{1}<<templateNode);
    std::array<Byte*,MaxRenderNodes> hidden{};
    if(!captureCutNodes(model,requested,hidden))return false;
    auto chest=hidden[profile.bodyAnchor],capTemplate=hidden[templateNode];
    if(!(branch&(uint64_t{1}<<profile.bodyAnchor)))hidden[profile.bodyAnchor]=nullptr;
    if(!(branch&(uint64_t{1}<<templateNode)))hidden[templateNode]=nullptr;
    const bool stockFragment=usesStockFragment(style);
    const bool bodyCapNeeded=!stockFragment||style==CutStyle::MechHand||style==CutStyle::CatForearm;
    const unsigned capIndex=style==CutStyle::MechHand?MechWristCap:
        style==CutStyle::CatForearm||style==CutStyle::MechForearm?forearmCapIndex(rig,part):family*CapCount+selected*2;
    Mesh* cap=nullptr,*fragmentCap=nullptr;
    if(bodyCapNeeded||!stockFragment){
        // Both fitted sides use this same live template and device. Validate
        // it once within this cut, before native fragment publication.
        CapSource source;
        if(readCapSource(capTemplate,rig.capMaterial,capData[capIndex].stride,source)){
            if(bodyCapNeeded)cap=makeCap(source,capIndex);
            if(!stockFragment)fragmentCap=makeCap(source,capIndex+1);
        }
    }
    if((bodyCapNeeded&&!cap)||(!stockFragment&&!fragmentCap)){
        logLine("Injury skipped: private wound buffers unavailable.");return false;
    }
    auto fragmentRoot=hidden[profile.root];
    Mesh* bodyShell=nullptr,*fragmentShell=nullptr;
    if(rig.kind==95&&rig.name=="s_kag"&&selected==LeftLeg){
        bodyShell=makeCap(chest,EnhancedKneeBodyShell);
        fragmentShell=makeCap(fragmentRoot,EnhancedKneeFragmentShell);
        if(!bodyShell||!fragmentShell){
            logLine("Enhanced claw knee skipped: fitted shell buffers unavailable.");return false;
        }
    }
    if(selected==Torso&&(rig.kind==14||style==CutStyle::ArioWaist)&&!victim[0x284d]&&!fragmentRoot[0xed]){
        // Both qualified stock head rules use node 15 for the visible torso.
        auto headlessTorso=nodeAt(model+16,15);
        if(headlessTorso&&headlessTorso[0xed])fragmentRoot=headlessTorso;
    }
    // Capture only primary geometry that remains on this actor. An ancestor
    // cut must not recreate a hand/calf already detached by an earlier cut.
    std::array<unsigned,15> rigidIds{};unsigned rigidCount=1;rigidIds[0]=profile.root;
    std::array<Byte*,15> rigidNodes{};
    rigidNodes[0]=fragmentRoot;
    for(unsigned id=0;id<rig.bones;++id)if(id!=profile.root&&hidden[id]&&!alreadyHidden(rig,slot,id)){
        // The branch pointers were resolved above for this same actor and
        // are already retained for native visibility suppression.
        auto n=hidden[id];
        if(n[0xed]){
            if(rigidCount>=rigidIds.size())return false;
            rigidIds[rigidCount]=id;
            rigidNodes[rigidCount++]=n;
        }
    }
    if(style==CutStyle::MechBody){
        // The stock head rule has published this chest, while the exhausted
        // head and its ordinary chest are hidden. Move only the visible chest.
        auto chestVariant=nodeAt(model+16,15);
        if(!readable(chestVariant,0x1e0)||!chestVariant[0xed]||rigidCount>=rigidIds.size())return false;
        rigidIds[rigidCount]=15;
        rigidNodes[rigidCount++]=chestVariant;
    }
    if(!sameActor())return false;
    auto& w=injuries[slot][selected];w=Injury{};resetCapTrace(slot,selected);w.part=selected;w.kind=kind;w.rigidCount=rigidCount;w.rigidIds=rigidIds;
    w.generation=generation;w.index=victim[0x288c];w.resource=at<uintptr_t>(victim,0x26d0);w.model=model;
    const unsigned variantNode=rig.parents[15]==0?15u:16u;
    std::copy_if(hidden.begin(),hidden.end(),w.hidden.begin(),[](const Byte* node){return node!=nullptr;});
    w.chest=chest;w.cutRoot=profile.root;w.bodyAnchor=profile.bodyAnchor;
    w.bodyVariant=profile.bodyAnchor==0&&rig.parents[variantNode]==0?nodeAt(model+16,variantNode):nullptr;
    w.cap=cap;w.fragmentCap=fragmentCap;w.lastHp=static_cast<uint16_t>(hp);w.crushed=crushed;
    w.bodyShell=bodyShell;w.fragmentShell=fragmentShell;
    if(cap)bindCapNode(w.bodyCapNode.data(),capTemplate,*cap);
    if(fragmentCap)bindCapNode(w.fragmentCapNode.data(),capTemplate,*fragmentCap);
    const bool buildNeckSurface=rig.name=="jonin"&&selected<joninNeckReady.size()&&joninNeckReady[selected];
    if(buildNeckSurface){
        const unsigned nativeIndex=JoninNeckCapStart+selected*2;
        CapSource source;
        Mesh* body=nullptr,*fragment=nullptr;
        if(readCapSource(capTemplate,6,capData[nativeIndex].stride,source)){
            body=makeCap(source,nativeIndex);
            fragment=makeCap(source,nativeIndex+1);
        }
        if(body&&fragment){
            bindCapNode(w.bodyNeckSurface.data(),capTemplate,*body);
            bindCapNode(w.fragmentNeckSurface.data(),capTemplate,*fragment);
            w.hasNeckSurface=true;
        }
    }
    for(unsigned j=0;j<rigidCount;j++){
        // The optional neck path calls the device. Reacquire native nodes
        // afterward, as before. Other cuts use the nodes just resolved above.
        auto n=j&&buildNeckSurface?nodeAt(model+16,rigidIds[j]):rigidNodes[j];
        memcpy(w.birth[j].data(),n,64);
        if(j){memcpy(w.pieces[j-1].data(),n,0x1e0);w.pieces[j-1][0xec]=w.pieces[j-1][0xed]=1;}
    }
    for(unsigned id=rig.bones+2;id<rig.count;++id)
        if(!(style==CutStyle::MechBody&&id==15)&&rig.parents[id]!=profile.root&&
           hidden[id]&&!alreadyHidden(rig,slot,id)&&sameConnectorBirth(connectorCache[slot][id],w)){
            if(w.connectorCount<w.connectors.size())w.connectors[w.connectorCount++]=connectorCache[slot][id];
        }
    const auto oldList=at<Byte*>(base,0xdb2c30);
    // The qualified native constructor embeds the fragment in the freshly
    // allocated list node. A distinct node with that inline object cannot
    // republish the prior fragment. Keep the general pointer check otherwise.
    const auto previous=!nativeInlineFragment&&readable(oldList,24)?at<Byte*>(oldList,16):nullptr;
    w.fragmentParts={fragmentRoot,nullptr};
    w.fragmentGeometry=at<Byte*>(fragmentRoot,0x128);
    if(RenderProfile::frequency)RenderProfile::record(RenderProfile::CutPrepare,prepareStarted,RenderProfile::now());
    {
        RenderProfile::Scope spawnProfile(RenderProfile::CutNativeSpawn);
        ScopedSeverEffect spray(hasGreenBlood(rig.kind));
        spawn(victim,w.fragmentParts.data(),65535,4,0,0);
    }
    const auto linkStarted=RenderProfile::intervalEnabled?RenderProfile::now():0;
    if(!sameActor()){logLine("Injury canceled: actor identity changed during native fragment creation.");return false;}
    const auto list=at<Byte*>(base,0xdb2c30);
    NativeMemory::ReadableRegion region;
    {
        RenderProfile::Scope query(RenderProfile::CutFragmentQuery,RenderProfile::intervalEnabled);
        region=NativeMemory::readableRegion(list);
    }
    if(region.available(list)>=24)w.effect=at<Byte*>(list,16);
    const bool fresh=nativeInlineFragment?
        list&&list!=oldList&&reinterpret_cast<uintptr_t>(w.effect)==reinterpret_cast<uintptr_t>(list)+0x20:
        w.effect!=previous;
    // The native allocation is complete. Check both full ranges in its
    // current readable region when possible. Never retain it across a
    // callback or accept a fragment in a different region without checking.
    bool readableFragment=fresh&&region.available(w.effect)>=0x360;
    if(fresh&&!readableFragment){
        RenderProfile::Scope query(RenderProfile::CutFragmentQuery,RenderProfile::intervalEnabled);
        readableFragment=readable(w.effect,0x360);
    }
    if(linkStarted)RenderProfile::record(RenderProfile::CutFragmentMemory,linkStarted,RenderProfile::now());
    if(!readableFragment||(nativeInlineFragment&&at<Byte*>(w.effect)!=base+0x954010)||
       at<Byte*>(w.effect,0x90)!=victim||
       at<Byte*>(w.effect+0xa0,0x128)!=w.fragmentGeometry){
        w.effect=nullptr;logLine("Injury skipped: no new matching native fragment.");return false;
    }
    for(unsigned j=0;j<3;j++){
        w.fragmentOrigin[j]=w.birth[0][12+j];at<float>(w.effect,0x290+j*4)=at<float>(w.effect,0x2a0+j*4)=w.fragmentOrigin[j];}
    for(auto& old:injuries[slot])if(old.active&&old.bodyDetachedBy<0&&
        descendant(rig,old.bodyAnchor==255?partForRig(rig,old.part).bodyAnchor:old.bodyAnchor,profile.root)){
        old.bodyDetachedBy=static_cast<int>(selected);memcpy(old.bodyBirth.data(),old.chest,64);
    }
    if(linkStarted)RenderProfile::record(RenderProfile::CutFragmentLink,linkStarted,RenderProfile::now());
    {
        RenderProfile::Scope hideProfile(RenderProfile::CutNativeHide);
        hide(victim,profile.root,0,1);
    }
    if(!sameActor()){logLine("Injury canceled: actor identity changed during native branch hiding.");return false;}
    w.active=true;activeSlots[slot]=true;for(auto p:hidden)if(p)p[0xed]=0;
    bool weaponRetired=false;
    {
        RenderProfile::Scope equipmentProfile(RenderProfile::CutEquipment);
        weaponRetired=kind==SamuraiMageKind?retireDetachedSai(slot,rig):
            descendant(rig,rig.weaponNode,profile.root)&&retireDetachedWeapon(slot);
        if(samuraiKind(kind)&&sameActor())retireDetachedItems(slot,rig);
    }
    if(!sameActor()){
        // A reentrant callback may already own a different injury in this slot.
        // Retire only this captured lease; never undo native callback outcomes.
        if(operation.owns()&&w.generation==generation&&w.index==index&&w.resource==resource&&w.model==model)w.active=false;
        injured(slot);logLine("Injury canceled: actor identity changed during native equipment retirement.");return false;
    }
    const auto reportStarted=RenderProfile::intervalEnabled?RenderProfile::now():0;
    if(traceBindings&&cap&&fragmentCap){
        char binding[512];snprintf(binding,sizeof(binding),"Wound render binding: slot=%u chest=%p body_cap=%p native_effect=%p arm_draw=%p distal0=%p distal1=%p fragment_cap=%p body_cap_draw=%p fragment_cap_draw=%p",slot,static_cast<void*>(chest),static_cast<void*>(cap->node.data()),static_cast<void*>(w.effect),static_cast<void*>(w.fragmentNode.data()),static_cast<void*>(w.pieces[0].data()),static_cast<void*>(w.pieces[1].data()),static_cast<void*>(fragmentCap->node.data()),static_cast<void*>(w.bodyCapNode.data()),static_cast<void*>(w.fragmentCapNode.data()));
        logLine(binding);
    }
    char line[224];
    if(paired){
        snprintf(line,sizeof(line),"Authored OT cut: part=%s slot=%u wound_mask=%u model=%s",
                 profile.name,slot,woundMask(slot),rig.name.data());
    }else{
        snprintf(line,sizeof(line),"Part injury: part=%s root=%u slot=%u motion=%u hp=%u -> %u chance=%u wound_mask=%u kind=%u model=%s",profile.name,profile.root,slot,motion,before,hp,chance,woundMask(slot),kind,rig.name.data());
    }
    logLine(line);
    if(crushed)logLine("Blunt injury: intact limb draw suppressed.");
    if(naturalContact){snprintf(line,sizeof(line),"Natural part adapter: source_attack=%u source_reaction=%u host_input=%u direction=%u context=%u motion_class=%u",natural.sourceAttack,natural.sourceReaction,hit->hitInput,hit->direction,hit->context,hit->motionClass);logLine(line);}
    if(traceBindings){
        snprintf(line,sizeof(line),"Wounded %s native retirement: slot=%u retired=%u",
                 kind==SamuraiMageKind?"sai":"katana",slot,weaponRetired?1:0);
        logLine(line);
    }
    if(traceBindings){snprintf(line,sizeof(line),"Detached part native SUP snapshots: part=%s connectors=%u primary_pieces=%u",profile.name,w.connectorCount,w.rigidCount);logLine(line);}
    if(reportStarted)RenderProfile::record(RenderProfile::CutReport,reportStarted,RenderProfile::now());
    if(publishCutEffect&&readable(w.chest,64)){
        RenderProfile::Scope effectProfile(RenderProfile::CutEffects);
        const auto basis=reinterpret_cast<const float*>(w.chest);
        std::array<float,3> local{},surfaceNormal{},world{},worldNormal{};
        if(style==CutStyle::ArioWaist){
            // Midpoint of the two verified stock waist surfaces in pelvis bind space.
            local={0,.324f,0};surfaceNormal={0,1,0};
        }else if(style==CutStyle::ArioForearm){
            const float side=part==RightArm?-1.0f:1.0f;
            local={side*.42f,0,0};surfaceNormal={side,0,0};
        }else if(style==CutStyle::MechFoot){
            local={0,-.43f,0};surfaceNormal={0,-1,0};
        }else if(style==CutStyle::MechBody){
            surfaceNormal={0,1,0};
        }else{
            const auto* center=capData[capIndex].vertices.data();
            std::memcpy(local.data(),center,sizeof(local));
            std::memcpy(surfaceNormal.data(),center+12,sizeof(surfaceNormal));
        }
        for(unsigned axis=0;axis<3;++axis){
            world[axis]=basis[12+axis];
            for(unsigned n=0;n<3;++n){
                world[axis]+=local[n]*basis[n*4+axis];
                worldNormal[axis]+=surfaceNormal[n]*basis[n*4+axis];
            }
        }
        // Native stock fragments and fitted caps share the same living socket.
        // Mechanical hand/foot losses continue to use their equipment effects.
        const bool repeat=!profile.fatal&&hp!=0&&(!stockFragment||rig.kind!=92);
        publishCutEffect(slot,generation,reinterpret_cast<uintptr_t>(model),selected,world.data(),basis,
                         repeat,worldNormal.data(),crushed,hasGreenBlood(rig.kind));
    }
    if(sourceReaction)*sourceReaction=static_cast<uint16_t>(natural.sourceReaction);
    return true;
}
bool playerDragonSwordSource(Byte* source){
    return enabled&&ownerOf&&source[0x282a]==2&&dragonSwordKind(at<uint16_t>(source,0x2810))&&
           ownerOf(source[0x2832])==0;
}
bool playerFatalCutSource(Byte* source,const HitContext& hit){
    if(!enabled||!ownerOf||source[0x282a]!=2||ownerOf(source[0x2832])!=0)return false;
    const auto equipped=at<uint16_t>(base,0xd63080),sourceKind=at<uint16_t>(source,0x2810);
    if(const auto rule=extraDeathRule(hit)){
        if(!fatalWeaponRuleFits(*rule,equipped))return false;
        if(fatalLunarGear(rule->gear))return lunarDamageSource(equipped,sourceKind);
        if(fatalDualGear(rule->gear))return sourceKind==DualSwords||sourceKind==DualSwordsChild;
        if(rule->gear==FatalWeaponGear::SwordHead||rule->gear==FatalWeaponGear::SwordContinuation)
            return dragonSwordKind(equipped)?dragonSwordKind(sourceKind):alternateSwordDamageSource(equipped,sourceKind);
        return sourceKind==equipped;
    }
    return dragonSwordOpening(hit)&&
        (dragonSwordKind(sourceKind)||alternateSwordContact(equipped,sourceKind,hit));
}
bool onFatalWeaponHit(Byte* victim,const HitContext& hit,uint16_t equipped,bool matchingStockSword){
    if(!enabled||testPart>=0||!hit.beforeHp||at<uint16_t>(stats(victim),0x76))return false;
    const auto kind=at<uint16_t>(victim,0x2810);
    const auto rule=extraDeathRule(hit);
    if(rule){
        if(!fatalWeaponRuleFits(*rule,equipped)||!fatalReceiverKind(*rule,kind,matchingStockSword)||
           rule->existingWound!=woundMask(ActorLifetime::slotOf(victim)))return false;
    }else if(kind!=14)return false;
    const bool blunt=rule&&bluntCutWeapon(equipped);
    const auto roll=[]{return randomUnit();};
    PartSelection selected;
    if(!rule)selected=selectFatalSwordPart(hit,testChancePercent,roll);
    else if(rule->cut.part<PartCount)selected=selectFatalContinuationPart(hit,*rule,testChancePercent,roll);
    else if(fatalLunarGear(rule->gear))selected=selectFatalLunarPart(hit,testChancePercent,roll,equipped);
    else if(fatalHeavyBladeGear(rule->gear))selected=selectFatalHeavyPart(hit,testChancePercent,roll);
    else if(fatalHeadGear(rule->gear))selected=selectFatalHeadPart(hit,testChancePercent,roll);
    else if(fatalDualGear(rule->gear))selected=selectFatalDualPart(hit,testChancePercent,roll);
    else selected=selectFatalFlailPart(hit,testChancePercent,roll);
    if(selected.part==PartCount)return false;
    return publishWound(victim,hit.beforeHp,hit.motion,&hit,PartCount,nullptr,selected,
                        CutStyle::Standard,WeaponOpening::None,blunt);
}
bool onSwordHit(Byte* victim,Byte* source,uint16_t before,uint16_t motion,const HitContext* hit,
                uint16_t* sourceReaction,bool(*stockSwordNinja)(unsigned)){
    if(!enabled||!ownerOf||source[0x282a]!=2)return false;
    const auto sourceKind=at<uint16_t>(source,0x2810);
    const auto equipped=at<uint16_t>(base,0xd63080);
    const bool alternateSword=testPart<0&&hit&&hit->beforeHp==before&&hit->motion==motion&&
        alternateSwordContact(equipped,sourceKind,*hit);
    auto weaponOpening=WeaponOpening::None;
    if(testPart<0&&hit){
        const auto kind=at<uint16_t>(victim,0x2810);
        const bool sword=swordContinuationContact(equipped,sourceKind,*hit);
        const bool dualFollowup=dualContinuationContact(equipped,sourceKind,*hit);
        const bool dual=dualSwordOpening(equipped,sourceKind,*hit)||dualSwordDescent(equipped,sourceKind,*hit)||
            dualSwordThirdStrike(equipped,sourceKind,*hit)||dualSwordGroundedKnee(equipped,sourceKind,*hit)||
            dualSwordAdvancingStrike(equipped,sourceKind,*hit)||dualSwordSecondStrike(equipped,sourceKind,*hit)||
            dualSwordFourthStrike(equipped,sourceKind,*hit);
        const bool flail=flailOpening(equipped,sourceKind,*hit)||flailSweepingStrike(equipped,sourceKind,*hit)||
            flailFinishingStrike(equipped,sourceKind,*hit);
        const bool flailArms=flailArmCombo(equipped,sourceKind,*hit);
        const bool lunar=lunarOpening(equipped,sourceKind,*hit)||lunarSecondContinuation(equipped,sourceKind,*hit);
        const bool heavyBlade=heavyBladeOpening(equipped,sourceKind,*hit);
        // World TU3 e_nin_a and e_nin_c share the 500, 510 and 560
        // recoil routes used by these openings.
        // Extra host tiers must pass the original sword-ninja model/bank gate.
        const bool staffFollow=lunarFourthContact(equipped,sourceKind,*hit);
        const bool flailSpin=flailExtensionContact(equipped,sourceKind,*hit);
        const bool gallaFollow=kind==33&&hit->unreactiveGallaOpening&&gallaExtendedLunarOrFlail(*hit);
        const bool gallaStaff=gallaFollow&&lunarFourthPacket(*hit,5)&&
            equipped!=LunarStaffLevel1&&lunarDamageSource(equipped,sourceKind);
        const bool gallaSpin=gallaFollow&&flailExtensionPacket(*hit,5)&&flailWeaponKind(equipped)&&sourceKind==equipped;
        if(staffFollow||flailSpin||gallaStaff||gallaSpin){
            const bool fitted=kind==14||kind==17||kind==22||kind==23||kind==95||
                kind==77||kind==85||kind==109||kind==92||gallaFollow||samuraiKind(kind)||
                (stockSwordNinja&&stockSwordNinja(ActorLifetime::slotOf(victim)));
            if(fitted)weaponOpening=staffFollow||gallaStaff?WeaponOpening::LunarFourth:WeaponOpening::FlailSpin;
            if(samuraiKind(kind)&&!groundedSamurai(ActorLifetime::slotOf(victim)))return false;
        }else if((sword||dualFollowup||dual||flail||flailArms||lunar||heavyBlade)&&
           (kind==14||(stockSwordNinja&&stockSwordNinja(ActorLifetime::slotOf(victim)))||
            (lunar&&[&]{
                const auto rig=profileForModel(at<Byte*>(victim,0x26e8),kind);
                return rig&&swordNinjaRig(*rig,kind);
            }()))){
            weaponOpening=sword?WeaponOpening::SwordContinuation:dualFollowup?WeaponOpening::DualContinuation:
                dual?WeaponOpening::Dual:flailArms?WeaponOpening::FlailArms:flail?WeaponOpening::Flail:
                lunar?WeaponOpening::Lunar:WeaponOpening::HeavyBlade;
        }else if(kind==85||kind==109){
            if(sword)weaponOpening=WeaponOpening::SwordContinuation;
            else if(dualFollowup)weaponOpening=WeaponOpening::DualContinuation;
            else if(flailArms)weaponOpening=WeaponOpening::FlailArms;
            else if(heavyBlade)weaponOpening=WeaponOpening::HeavyBladeCat;
            else if(dualSwordOpening(equipped,sourceKind,*hit)||dualSwordThirdStrike(equipped,sourceKind,*hit)||
                    dualSwordAdvancingStrike(equipped,sourceKind,*hit)||dualSwordSecondStrike(equipped,sourceKind,*hit)||
                    dualSwordFourthStrike(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::DualCat;
            else if(flailCatOpening(equipped,sourceKind,*hit)||flailSweepingStrike(equipped,sourceKind,*hit)||
                    flailFinishingStrike(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::FlailCat;
            else if(lunarNeutralContact(equipped,sourceKind,*hit)||lunarCatFollowup(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::LunarCat;
        }else if(kind==17||kind==22){
            if(sword)weaponOpening=WeaponOpening::SwordContinuation;
            else if(dualFollowup)weaponOpening=WeaponOpening::DualContinuation;
            else if(flailArms)weaponOpening=WeaponOpening::FlailArms;
            else if(dualSwordOpening(equipped,sourceKind,*hit,3)||dualSwordGroundedKnee(equipped,sourceKind,*hit)||
               dualSwordThirdStrike(equipped,sourceKind,*hit)||dualSwordAdvancingStrike(equipped,sourceKind,*hit)||
               dualSwordSecondStrike(equipped,sourceKind,*hit)||dualSwordFourthStrike(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::DualClaw;
            else if(flailClawContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::FlailClaw;
            else if(lunar)weaponOpening=WeaponOpening::LunarClaw;
            else if(heavyBlade)weaponOpening=WeaponOpening::HeavyBladeClaw;
        }else if(samuraiKind(kind)||kind==23||kind==95){
            if(sword)weaponOpening=WeaponOpening::SwordContinuation;
            else if(dualFollowup)weaponOpening=WeaponOpening::DualContinuation;
            else if(flailArms)weaponOpening=WeaponOpening::FlailArms;
            else if(dualSwordHumanoidContact(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::DualHumanoid;
            else if(flailSweepingStrike(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::FlailHumanoid;
            else if(lunarArmLight(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::LunarHumanoid;
            else if(humanoidHeavyBladeContact(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::HeavyBladeHumanoid;
            if(weaponOpening!=WeaponOpening::None&&samuraiKind(kind)&&!groundedSamurai(ActorLifetime::slotOf(victim)))
                return false;
        }else if(kind==77){
            if(sword)weaponOpening=WeaponOpening::SwordContinuation;
            else if(dualFollowup)weaponOpening=WeaponOpening::DualContinuation;
            else if(flailArms)weaponOpening=WeaponOpening::FlailArms;
            else if(dualSwordHumanoidContact(equipped,sourceKind,*hit)||dualSwordGroundedKnee(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::DualBladeFiend;
            else if(bladeFiendFlailOpening(equipped,sourceKind,*hit)||flailSweepingStrike(equipped,sourceKind,*hit)||
                    flailFinishingStrike(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::FlailBladeFiend;
            else if(lunarClawKneeContact(equipped,sourceKind,*hit)||lunarNeutralContact(equipped,sourceKind,*hit)||
                    lunarSecondContinuation(equipped,sourceKind,*hit))
                weaponOpening=WeaponOpening::LunarBladeFiend;
        }else if(kind==92){
            if(sword&&mechSwordContinuation(*hit))
                weaponOpening=WeaponOpening::SwordContinuation;
            else if(dualFollowup&&mechDualContinuation(*hit))
                weaponOpening=WeaponOpening::DualContinuation;
            else if(flailArms&&mechFlailArmCombo(*hit))
                weaponOpening=WeaponOpening::FlailArms;
            else if(mechHeavyBladeContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::HeavyBladeMech;
            else if(mechFlailSweepContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::FlailMech;
            else if(mechDualSwordSecondStrike(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::DualMech;
        }else if(kind==33){
            if(sword&&swordSideStrikeNeedsClock(hit->playerAction,hit->motion,hit->context))
                weaponOpening=WeaponOpening::SwordContinuation;
            else if(equipped==DualSwords&&(sourceKind==DualSwords||sourceKind==DualSwordsChild)&&
               hit->unreactiveGallaOpening&&gallaDualContinuation(*hit))
                weaponOpening=WeaponOpening::DualContinuation;
            else if(flailWeaponKind(equipped)&&equipped==sourceKind&&hit->unreactiveGallaOpening&&gallaFlailArmCombo(*hit))
                weaponOpening=WeaponOpening::FlailArms;
            else if(gallaDualSwordContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::DualGalla;
            else if(gallaLunarContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::LunarGalla;
            else if(gallaFlailContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::FlailGalla;
            else if(gallaHeavyBladeContact(equipped,sourceKind,*hit))weaponOpening=WeaponOpening::HeavyBladeGalla;
        }
    }
    if(!dragonSwordKind(sourceKind)&&!alternateSword&&weaponOpening==WeaponOpening::None){
        const auto slot=ActorLifetime::slotOf(victim);
        if(testPart<0||testPart>static_cast<int>(LeftLeg)||testMotion!=2700||motion!=2700||slot==0||slot>=64||
           sourceKind!=409||equipped!=409||
           at<uint16_t>(victim,0x2810)!=14||!hit||hit->playerAction!=1866||hit->hitInput!=68||
           hit->motion!=motion||hit->beforeHp!=before||hit->category||hit->context!=1||hit->motionClass!=2||
           ActorLifetime::generation(slot)!=hit->generation||victim[0x288c]!=hit->index||
           at<uintptr_t>(victim,0x26d0)!=hit->resource||at<uintptr_t>(victim,0x26e8)!=hit->model||
           GetTickCount64()-hit->tick>250)return false;
    }
    if(ownerOf(source[0x2832])!=0)return false;
    const bool crushed=weaponOpening!=WeaponOpening::None&&bluntCutWeapon(equipped);
    return publishWound(victim,before,motion,hit,PartCount,sourceReaction,{},CutStyle::Standard,
                        weaponOpening,crushed,alternateSword,equipped);
}
bool applyPairedCut(unsigned slot,uint64_t generation,Part part,CutStyle style,bool crushed){
    if(slot==0||slot>=64||part>=CapPartCount||ActorLifetime::generation(slot)!=generation)return false;
    return publishWound(actor(slot),0,0,nullptr,part,nullptr,{},style,WeaponOpening::None,crushed);
}
bool readImpactSocket(unsigned slot,uint64_t generation,uintptr_t model,uint8_t entryMask,
                      ImpactSocket& socket){
    if(!slot||slot>=64||!entryMask)return false;
    for(const auto& wound:injuries[slot]){
        if(!wound.active||!(entryMask&(1u<<partProfiles[wound.part].category)))continue;
        auto& basis=socket.basis;
        if(!readBleedSocket(slot,generation,model,wound.part,basis.data()))continue;
        socket.part=wound.part;
        auto& position=socket.position;
        auto& normal=socket.normal;
        position={basis[12],basis[13],basis[14]};
        normal={basis[4],basis[5],basis[6]};
        if(wound.cap&&wound.cap->capKind<capData.size()){
            const auto& vertices=capData[wound.cap->capKind].vertices;
            float center[3],axis[3];
            if(vertices.size()>=sizeof(center)+sizeof(axis)){
                memcpy(center,vertices.data(),sizeof(center));
                memcpy(axis,vertices.data()+sizeof(center),sizeof(axis));
                for(unsigned i=0;i<3;++i){
                    position[i]+=center[0]*basis[i]+center[1]*basis[4+i]+center[2]*basis[8+i];
                    normal[i]=axis[0]*basis[i]+axis[1]*basis[4+i]+axis[2]*basis[8+i];
                }
            }
        }
        return true;
    }
    return false;
}
bool ariochTorsoReady(unsigned slot){
    if(!enabled||!spawn||!hide||!nodeAt||!slot||slot>=64)return false;
    auto a=actor(slot);
    if(a[0x282a]||a[0x288c]>=32||at<uint16_t>(a,0x2810)!=77||!at<uint16_t>(stats(a),0x76))return false;
    auto model=at<Byte*>(a,0x26e8);
    const auto* profile=profileForModel(model,77);
    if(!profile||a[0x284b]!=profile->bones)return false;
    auto torso=nodeAt(model+16,a[0x284d]?0:15),pelvis=nodeAt(model+16,2);
    return readable(torso,0x130)&&readable(pelvis,0x130)&&torso[0xed]&&pelvis[0xed]&&
           at<Byte*>(torso,0x128)&&at<Byte*>(pelvis,0x128);
}
bool applyPairedAriochTorso(unsigned slot,uint64_t generation){
    if(!ariochTorsoReady(slot)||ActorLifetime::generation(slot)!=generation||actor(slot)[0x284d])return false;
    return publishWound(actor(slot),0,0,nullptr,Torso,nullptr,{},CutStyle::ArioWaist);
}
void initialize(Byte* image,const wchar_t* directory,void(*logger)(const char*),
                bool(*headSever)(Byte*,unsigned),bool(*livingHeadSever)(Byte*,unsigned),bool enableGallaArms,
                bool(*groundSupport)(Byte*),CutEffect cutEffect,bool(*fatalAerialHead)(Byte*,unsigned),
                bool enableEnhancedClawKnee,CapSurface surface,SamuraiCap caps){
    queueSamuraiCap=caps;
    publishCutEffect=cutEffect;
    registerCapSurface=surface;
    nativeFatalAerialHead=fatalAerialHead;
    base=image;logLine=logger;nativeHeadSever=headSever;nativeLivingHeadSever=livingHeadSever;
    gallaArmsEnabled=enableGallaArms;
    samuraiTerrain=groundSupport;
    std::wstring dir(directory);
    CapGpuTrace::initialize(image,directory,logger);
    traceBindings=RenderProfile::detailedMode(
        GetPrivateProfileIntW(L"Debug",L"ProfileWoundRendering",0,(dir+L"\\Obliteration.ini").c_str()));
    wchar_t configuredChance[32];
    GetPrivateProfileStringW(L"Testing",L"InjuryChancePercent",L"-1",configuredChance,32,
                            (dir+L"\\Obliteration.ini").c_str());
    wchar_t* end=nullptr;
    long value=wcstol(configuredChance,&end,10);
    if(end==configuredChance||*end||value<DoubleNaturalCutOdds||value>100){
        logLine("Invalid InjuryChancePercent; using researched ordered opening rows.");
        testChancePercent=-1;
    }else testChancePercent=static_cast<int>(value);
    for(unsigned p=0;p<CapPartCount;++p){
        if(p==Head)continue;
        const auto stem=dir+L"\\ObliterationCombatData\\"+partProfiles[p].file;
        partReady[p]=load(stem+L"-body.cap",capData[p*2])&&load(stem+L"-fragment.cap",capData[p*2+1]);
    }
    for(unsigned i=1;i<WoundProfileCount;++i) {
        const auto& profile=woundProfiles[i];
        const auto label=profile.name;
        const std::wstring prefix=dir+L"\\ObliterationCombatData\\"+std::wstring(label.begin(),label.end())+L"-";
        bool allReady=true;
        for(unsigned part:{RightArm,LeftArm,LeftLeg,Head}) {
            if(!(profile.capParts&(1u<<part)))continue;
            const unsigned index=i*CapCount+part*2;
            const auto stem=prefix+partProfiles[part].file;
            otherPartsReady[i-1][part]=load(stem+L"-body.cap",capData[index],profile.capStride)&&
                                        load(stem+L"-fragment.cap",capData[index+1],profile.capStride);
            if(profile.kind==95&&label=="s_kag"&&part==LeftLeg){
                otherPartsReady[i-1][part]=enableEnhancedClawKnee&&otherPartsReady[i-1][part]&&
                    load(stem+L"-body.shell",capData[EnhancedKneeBodyShell],48,true)&&
                    load(stem+L"-fragment.shell",capData[EnhancedKneeFragmentShell],48,true);
            }
            allReady&=otherPartsReady[i-1][part];
        }
        if(profile.kind==33)gallaArmsEnabled=gallaArmsEnabled&&allReady;
        char message[136];
        snprintf(message,sizeof(message),"Experimental cuts %s: %s%s%s%s%s.",
                 allReady?"available":"incomplete",label.data(),
                 otherPartsReady[i-1][RightArm]?" right arm":"",
                 otherPartsReady[i-1][LeftArm]?" left arm":"",
                 otherPartsReady[i-1][LeftLeg]?" left knee":"",
                 otherPartsReady[i-1][Head]?" head":"");
        logLine(message);
    }
    for(unsigned part=0;part<joninNeckReady.size();++part){
        const auto stem=dir+L"\\ObliterationCombatData\\jonin-neck-"+partProfiles[part].file;
        const unsigned index=JoninNeckCapStart+part*2;
        joninNeckReady[part]=load(stem+L"-body.cap",capData[index],28)&&
                             load(stem+L"-fragment.cap",capData[index+1],28);
    }
    if(!partReady[RightArm]){
        logLine("Arm injuries disabled: fitted local wound data missing or invalid.");return;}
    testPart=GetPrivateProfileIntW(L"Testing",L"SeverPart",-1,(dir+L"\\Obliteration.ini").c_str());
    // Paired cuts load the right knee independently of ordinary-hit admission.
    for(unsigned i=1;i<WoundProfileCount;++i){
        const auto& rig=woundProfiles[i];
        const std::wstring prefix=dir+L"\\ObliterationCombatData\\"+std::wstring(rig.name.begin(),rig.name.end())+L"-";
        for(auto part:{RightLeg,Torso}){
            if(part==Torso&&rig.kind!=33)continue;
            const unsigned index=i*CapCount+part*2;
            const auto stem=prefix+partProfiles[part].file;
            otherPartsReady[i-1][part]=load(stem+L"-body.cap",capData[index],rig.capStride)&&
                                         load(stem+L"-fragment.cap",capData[index+1],rig.capStride);
        }
    }
    mechWristReady=load(dir+L"\\ObliterationCombatData\\m_swa-wrist-body.cap",capData[MechWristCap]);
    constexpr const wchar_t* forearmFiles[]{
        L"cat-right-forearm-body.cap",L"cat-left-forearm-body.cap",
        L"g_cat-right-forearm-body.cap",L"g_cat-left-forearm-body.cap",
        L"m_swa-right-forearm-body.cap",L"m_swa-right-forearm-fragment.cap"
    };
    for(unsigned index=0;index<std::size(forearmFiles);++index)
        load(dir+L"\\ObliterationCombatData\\"+forearmFiles[index],capData[ForearmCapStart+index],index<4?32:52);
    if(testPart< -1||testPart>static_cast<int>(PartCount)){
        logLine("Invalid SeverPart; retaining the bounded native-contact opening adapter.");testPart=-1;
    }
    wchar_t configuredMotion[32];
    GetPrivateProfileStringW(L"Testing",L"SeverMotion",L"-1",configuredMotion,32,(dir+L"\\Obliteration.ini").c_str());
    end=nullptr;value=wcstol(configuredMotion,&end,10);
    if(end==configuredMotion||*end||value< -1||value>65534){
        logLine("Invalid SeverMotion; retaining selected diagnostics400/401.");testMotion=-1;
    }else testMotion=static_cast<int>(value);
    if(testMotion>=0&&(testPart<0||testChancePercent<0)){
        logLine("SeverMotion ignored: requires explicit selected part AND chance.");testMotion=-1;
    }
    nodeAt=reinterpret_cast<decltype(nodeAt)>(base+0x7aacd0);hide=reinterpret_cast<decltype(hide)>(base+0x1d0a00);
    constexpr Byte nodeLookup[]{0x48,0x8b,0x41,0x08,0x48,0x85,0xc0,0x74,0x1b,
        0x0f,0x1f,0x80,0,0,0,0,0x39,0x90,0xe8,0,0,0,0x74,0x0e,
        0x48,0x8b,0x80,0xf8,0,0,0,0x48,0x85,0xc0,0x75,0xec,0x33,0xc0,0xc3};
    nativeConnectorList=readable(base+0x7aacd0,sizeof(nodeLookup))&&
        !memcmp(base+0x7aacd0,nodeLookup,sizeof(nodeLookup));
    if(nativeConnectorList)logLine("Wound connectors: exact native node list verified for pose capture.");
    ownerOf=reinterpret_cast<decltype(ownerOf)>(base+0x5af0f0);randomUnit=reinterpret_cast<decltype(randomUnit)>(base+0x135520);
    spawn=reinterpret_cast<decltype(spawn)>(base+0x543bf0);enabled=true;
    // Finisher initialization already fingerprints the publisher. Verify its
    // exact constructor as well before selecting the inline list contract.
    const auto fragmentConstructor=base+0x542af0;
    uint32_t fragmentHash=2166136261u;
    if(readable(fragmentConstructor,16))
        for(unsigned i=0;i<16;++i)fragmentHash=(fragmentHash^fragmentConstructor[i])*16777619u;
    nativeInlineFragment=fragmentHash==0x123ffaf2;
    if(nativeInlineFragment)logLine("Wound fragment: exact native inline list constructor verified.");
    static constexpr Byte childEntry[]={0x48,0x89,0x5c,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
    requestChildMode=!memcmp(base+0x5ac0d0,childEntry,sizeof(childEntry))?
        reinterpret_cast<decltype(requestChildMode)>(base+0x5ac0d0):nullptr;
    if(!requestChildMode)logLine("Wounded katana retirement unavailable: native entry mismatch.");
    frameAllocate=reinterpret_cast<decltype(frameAllocate)>(base+0x7a8910);
    logLine("Genin part renderer enabled: qualified living and lethal Dragon Sword openings, plus healthy uncharged-heavy left arm.");
    if(testPart==PartCount)logLine("TESTING: SeverPart=8, per-actor right arm/left arm/left knee/right knee diagnostic sequence; not stock attack admission.");
    else if(testPart>=0){char line[128];snprintf(line,sizeof(line),"TESTING: SeverPart=%d (%s), ready=%u; fatal-only=%u",testPart,partProfiles[testPart].name,testPart==Head?nativeHeadSever!=nullptr:partReady[testPart]?1:0,partProfiles[testPart].fatal?1:0);logLine(line);}
    if(testChancePercent==DoubleNaturalCutOdds&&testPart<0)
        logLine("Natural injury chance doubled per eligible row, capped at 100 percent.");
    if(testChancePercent>=0){
        char line[200];snprintf(line,sizeof(line),"TESTING: InjuryChancePercent=%d per admitted row; selected SeverMotion=%d (-1:400/401). Real damage/ownership/fatal/category checks retained; NOT source admission.",testChancePercent,testMotion);
        logLine(line);
    }else logLine("Contact adapter: opening10/15/20 percent per ordered source row; healthy120-damage uncharged-heavy left-arm30 percent. Not whole source reselection/AI.");
}
}

