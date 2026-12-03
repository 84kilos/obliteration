// Experimental Sigma combat tempo. Original implementation for Steam build 9249168.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cwchar>
#include <iterator>
#include "MinHook.h"
#include "finisher.h"
#include "append_log.h"
#include "render_profile.h"

static HMODULE self;
static unsigned char* base;
static wchar_t iniPath[MAX_PATH], logPath[MAX_PATH];
static float attackSpeed=1.18f, dodgeSpeed=1.0f;
static bool logActions=false;
// Windows closes process handles after detach. Another thread may have
// owned the logger lock when ExitProcess stopped it.
static AppendLog logFile{AppendLog::Lifetime::Process};
using SetAction=void(*)(void*,uint8_t);
static SetAction originalSetAction;

static void logLine(const char* text) {
    RenderProfile::Scope profile(RenderProfile::LogAppend);
    logFile.append(logPath,text);
}
static float readSpeed(const wchar_t* key,float fallback) {
    wchar_t buf[32];
    GetPrivateProfileStringW(L"Combat",key,L"",buf,32,iniPath);
    if(!buf[0]) return fallback;
    wchar_t* end=nullptr;
    float v=wcstof(buf,&end);
    if(end==buf || *end || !std::isfinite(v) || v<1.0f || v>1.35f) {
        logLine("Invalid speed; using default. Allowed range: 1.0 through 1.35.");
        return fallback;
    }
    return v;
}
static void setAction(void* actor,uint8_t restart) {
    if(Finisher::beforeSetAction(actor))return;
    originalSetAction(actor,restart);
    if(Finisher::afterSetAction(actor))return;
    auto a=static_cast<unsigned char*>(actor);
    // Only the live Ryu player slot; other characters retain their own action clocks.
    if(a!=base+0xcc0ab0 || *reinterpret_cast<uint16_t*>(a+0x2810)!=0 || a[0x282a]!=0)
        return;
    const uint16_t motion=*reinterpret_cast<uint16_t*>(a+0x2824);
    float multiplier=1.0f;
    // This is an experimental action range, not a claim of complete weapon validation.
    if(motion>=400 && motion<600) multiplier=attackSpeed;
    else if(motion==1060) multiplier=dodgeSpeed;
    float* rate=reinterpret_cast<float*>(a+0x2804);
    float before=*rate;
    if(multiplier!=1.0f && std::isfinite(before) && before>0 && before<=4) {
        *rate=before*multiplier;
        if(logActions) {
            char line[128];
            snprintf(line,sizeof(line),"motion=%u rate=%.4f -> %.4f",motion,before,*rate);
            logLine(line);
        }
    }
}
static DWORD WINAPI initialize(void*) {
    const DWORD length=GetModuleFileNameW(self,iniPath,MAX_PATH);
    if(!length||length>=MAX_PATH)return 0;
    wchar_t* slash=wcsrchr(iniPath,L'\\');
    if(!slash)return 0;
    const size_t prefix=static_cast<size_t>(slash+1-iniPath);
    constexpr wchar_t settings[]=L"Obliteration.ini";
    constexpr wchar_t log[]=L"ObliterationCombatData\\Obliteration.log";
    if(prefix+std::size(settings)>MAX_PATH||prefix+std::size(log)>MAX_PATH)return 0;
    wmemcpy(logPath,iniPath,prefix);
    wcscpy_s(logPath+prefix,MAX_PATH-prefix,log);
    wcscpy_s(iniPath+prefix,MAX_PATH-prefix,settings);
    logLine("Obliteration 0.7.450: Low crawl blending and fitted knee OT entries.");
    base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return 0;
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       nt->FileHeader.TimeDateStamp!=0x62eb23fe || nt->OptionalHeader.SizeOfImage!=0x461e000) {
        logLine("Unsupported executable: no hooks installed."); return 0;
    }
    if(!GetPrivateProfileIntW(L"Combat",L"Enabled",1,iniPath)) {
        logLine("Disabled in configuration."); return 0;
    }
    attackSpeed=readSpeed(L"AttackSpeed",1.18f);
    dodgeSpeed=readSpeed(L"DodgeSpeed",1.0f);
    logActions=GetPrivateProfileIntW(L"Debug",L"LogActions",0,iniPath)!=0;
    const unsigned char signature[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,
        0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x41,0x56,0x41,0x57,0x48,
        0x83,0xec,0x30,0x0f,0xb6,0x81,0x8c,0x28,0x00,0x00,0x0f};
    auto target=base+0xfdcf0;
    // Wait for the game's normal startup to expose its executable code.
    for(unsigned i=0;i<1200;++i) {
        MEMORY_BASIC_INFORMATION m{};
        if(VirtualQuery(target,&m,sizeof(m)) && m.State==MEM_COMMIT &&
           !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)) && !memcmp(target,signature,sizeof(signature))) {
            auto status=MH_Initialize();
            if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED) break;
            status=MH_CreateHook(target,reinterpret_cast<void*>(setAction),
                                 reinterpret_cast<void**>(&originalSetAction));
            if(status==MH_OK) status=MH_EnableHook(target);
            if(status==MH_OK) {
                char line[128];
                snprintf(line,sizeof(line),"Hook active; AttackSpeed=%.3f DodgeSpeed=%.3f",attackSpeed,dodgeSpeed);
                logLine(line);
                if(GetPrivateProfileIntW(L"Combat",L"ExperimentalFinishers",0,iniPath)) {
                    wchar_t directory[MAX_PATH];wcscpy_s(directory,MAX_PATH,iniPath);
                    *wcsrchr(directory,L'\\')=0;
                    Finisher::install(base,directory,logLine);
                }
                return 0;
            }
            logLine(MH_StatusToString(status)); return 0;
        }
        Sleep(100);
    }
    logLine("Action initialization signature unavailable: no hooks installed.");
    return 0;
}
BOOL WINAPI DllMain(HMODULE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) {
        self=module;
        DisableThreadLibraryCalls(module);
        HANDLE t=CreateThread(nullptr,0,initialize,nullptr,0,nullptr);
        if(t) CloseHandle(t);
    }
    // The ASI remains loaded until process exit; do not dynamically unload it.
    return TRUE;
}
