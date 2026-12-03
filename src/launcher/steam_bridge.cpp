// Steam launch-option adapter for the exact supported Sigma executable.
// The child receives the original Steam command and environment.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <psapi.h>

#include <array>
#include <cwchar>
#include <string>
#include <vector>

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE value):value(value) {}
    ~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    operator HANDLE() const{return value;}
};

static const wchar_t buildHash[]=L"5c1c79020b6d25b29776d402af0d603de26c509379853e861e644a2da7d41feb";

static void record(const std::wstring& path,const char* message){
    Handle file(CreateFileW(path.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(file.value==INVALID_HANDLE_VALUE)return;
    DWORD written=0;
    WriteFile(file,message,static_cast<DWORD>(strlen(message)),&written,nullptr);
    WriteFile(file,"\r\n",2,&written,nullptr);
}

static bool supportedBuild(HANDLE input){
    if(input==INVALID_HANDLE_VALUE)return false;
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    BCRYPT_HASH_HANDLE hash=nullptr;
    std::array<BYTE,32> digest{};
    const bool matched=[&]{
        DWORD size=0,result=0;
        if(BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<BYTE*>(&size),sizeof(size),&result,0)<0)
            return false;
        std::vector<BYTE> context(size);
        if(BCryptCreateHash(algorithm,&hash,context.data(),size,nullptr,0,0)<0)return false;
        std::array<BYTE,65536> buffer{};
        DWORD count=0;
        bool ok=true;
        while(ok){
            ok=ReadFile(input,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr)!=0;
            if(!ok||!count)break;
            ok=BCryptHashData(hash,buffer.data(),count,0)>=0;
        }
        ok=ok&&BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
        BCryptDestroyHash(hash);
        hash=nullptr;
        if(!ok)return false;
        constexpr wchar_t hex[]=L"0123456789abcdef";
        for(size_t i=0;i<digest.size();++i)
            if(buildHash[i*2]!=hex[digest[i]>>4]||buildHash[i*2+1]!=hex[digest[i]&15])return false;
        return true;
    }();
    BCryptCloseAlgorithmProvider(algorithm,0);
    return matched;
}

static const wchar_t* afterOwnArgument(const wchar_t* line){
    if(*line==L'"'){
        ++line;
        while(*line&&*line!=L'"')++line;
        if(*line)++line;
    }else while(*line&&*line!=L' '&&*line!=L'\t')++line;
    while(*line==L' '||*line==L'\t')++line;
    return line;
}

static bool exactImage(HANDLE process,const std::wstring& expected){
    wchar_t path[32768];
    DWORD length=static_cast<DWORD>(std::size(path));
    return QueryFullProcessImageNameW(process,0,path,&length)&&!_wcsicmp(path,expected.c_str());
}

struct WindowSearch{DWORD pid;bool visible=false;};
static BOOL CALLBACK findWindow(HWND window,LPARAM param){
    auto& search=*reinterpret_cast<WindowSearch*>(param);
    DWORD owner=0;
    GetWindowThreadProcessId(window,&owner);
    if(owner==search.pid&&IsWindowVisible(window)&&!GetWindow(window,GW_OWNER)&&!IsHungAppWindow(window))
        search.visible=true;
    return TRUE;
}

static uintptr_t moduleBase(DWORD pid,const wchar_t* expected,bool exactPath){
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,pid));
    MODULEENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    if(!Module32FirstW(snapshot,&entry))return 0;
    do{
        const wchar_t* actual=exactPath?entry.szExePath:entry.szModule;
        if(!_wcsicmp(actual,expected))return reinterpret_cast<uintptr_t>(entry.modBaseAddr);
    }while(Module32NextW(snapshot,&entry));
    return 0;
}

// Reuse the existing launcher’s delayed attachment for this verified child.
// There is no process search, suspended startup, or cross-application target.
static bool exactModuleLoaded(HANDLE process,const std::wstring& path){
    std::vector<HMODULE> modules(512);
    DWORD bytes=0;
    do{
        if(!K32EnumProcessModulesEx(process,modules.data(),
              static_cast<DWORD>(modules.size()*sizeof(HMODULE)),&bytes,LIST_MODULES_ALL))return false;
        if(bytes<=modules.size()*sizeof(HMODULE))break;
        modules.resize(bytes/sizeof(HMODULE));
    }while(modules.size()<4096);
    if(bytes>modules.size()*sizeof(HMODULE))return false;
    wchar_t fullPath[32768];
    for(size_t i=0;i<bytes/sizeof(HMODULE);++i){
        const DWORD length=K32GetModuleFileNameExW(process,modules[i],fullPath,static_cast<DWORD>(std::size(fullPath)));
        if(length&&length<std::size(fullPath)&&
           CompareStringOrdinal(fullPath,length,path.c_str(),-1,TRUE)==CSTR_EQUAL)return true;
    }
    return false;
}

static bool loadCombatPlugin(DWORD pid,HANDLE child,const std::wstring& game,const std::wstring& plugin){
    if(WaitForSingleObject(child,0)!=WAIT_TIMEOUT||!exactImage(child,game))return false;
    Handle process(OpenProcess(PROCESS_CREATE_THREAD|PROCESS_QUERY_INFORMATION|
                   PROCESS_VM_OPERATION|PROCESS_VM_WRITE|PROCESS_VM_READ,FALSE,pid));
    if(!process||!exactImage(process,game))return false;
    if(exactModuleLoaded(process,plugin))return true;

    FARPROC load=GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"LoadLibraryW");
    HMODULE owner=nullptr;
    if(!load||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 reinterpret_cast<LPCWSTR>(load),&owner))return false;
    wchar_t ownerPath[MAX_PATH];
    if(!GetModuleFileNameW(owner,ownerPath,MAX_PATH))return false;
    const auto remoteOwner=moduleBase(pid,ownerPath,true);
    if(!remoteOwner)return false;
    auto remoteLoad=reinterpret_cast<LPTHREAD_START_ROUTINE>(remoteOwner+
        reinterpret_cast<uintptr_t>(load)-reinterpret_cast<uintptr_t>(owner));
    const SIZE_T size=(plugin.size()+1)*sizeof(wchar_t);
    void* remotePath=VirtualAllocEx(process,nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!remotePath)return false;
    SIZE_T written=0;
    if(!WriteProcessMemory(process,remotePath,plugin.c_str(),size,&written)||written!=size){
        VirtualFreeEx(process,remotePath,0,MEM_RELEASE);
        return false;
    }
    Handle thread(CreateRemoteThread(process,nullptr,0,remoteLoad,remotePath,0,nullptr));
    if(!thread){
        VirtualFreeEx(process,remotePath,0,MEM_RELEASE);
        return false;
    }
    if(WaitForSingleObject(thread,30000)!=WAIT_OBJECT_0)return false;
    VirtualFreeEx(process,remotePath,0,MEM_RELEASE);
    for(unsigned i=0;i<20&&WaitForSingleObject(child,0)==WAIT_TIMEOUT;++i){
        if(exactModuleLoaded(process,plugin))return true;
        Sleep(100);
    }
    return false;
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    wchar_t own[32768];
    const DWORD length=GetModuleFileNameW(nullptr,own,static_cast<DWORD>(std::size(own)));
    if(!length||length>=std::size(own))return 1;
    const auto directory=std::wstring(own).substr(0,std::wstring(own).find_last_of(L"\\/"));
    const auto log=directory+L"\\SteamLaunch.log";
    const auto folder=directory.substr(0,directory.find_last_of(L"\\/"));
    const auto gameDirectory=folder.substr(0,folder.find_last_of(L"\\/"));
    const auto expected=gameDirectory+L"\\NINJA GAIDEN SIGMA.exe";
    const auto plugin=directory+L"\\Obliteration.dll";
    const wchar_t* command=afterOwnArgument(GetCommandLineW());
    int argc=0;
    auto argv=CommandLineToArgvW(command,&argc);
    if(!*command||!argv||!argc||_wcsicmp(argv[0],expected.c_str())){
        if(argv)LocalFree(argv);
        record(log,"Steam did not supply the expected adjacent Sigma executable. Use the Steam Library Play button.");
        return 1;
    }
    LocalFree(argv);
    Handle gameFile(CreateFileW(expected.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    const bool supported=supportedBuild(gameFile);
    const auto pluginFlags=GetFileAttributesW(plugin.c_str());
    const bool usePlugin=supported&&pluginFlags!=INVALID_FILE_ATTRIBUTES&&
                         !(pluginFlags&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));

    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION info{};
    std::wstring commandLine(command);
    if(!CreateProcessW(expected.c_str(),commandLine.data(),nullptr,nullptr,FALSE,0,nullptr,
                       gameDirectory.c_str(),&startup,&info)){
        record(log,"Steam supplied the correct game path, but Windows could not start Sigma.");
        return 1;
    }
    Handle child(info.hProcess);
    Handle mainThread(info.hThread);
    if(usePlugin&&exactImage(child,expected)){
        WindowSearch window{info.dwProcessId};
        const auto deadline=GetTickCount64()+60000;
        while(GetTickCount64()<deadline&&!window.visible&&WaitForSingleObject(child,0)==WAIT_TIMEOUT){
            EnumWindows(findWindow,reinterpret_cast<LPARAM>(&window));
            if(!window.visible)Sleep(250);
        }
        if(window.visible&&WaitForSingleObject(child,10000)==WAIT_TIMEOUT){
            if(loadCombatPlugin(info.dwProcessId,child,expected,plugin))
                record(log,"Loaded Obliteration into the exact Steam-started Sigma process.");
            else record(log,"Sigma started, but the combat plugin did not load. See the mod log.");
        }
    }else{
        record(log,"Started vanilla Sigma. The mod is disabled, missing, or needs an update for this game build.");
    }

    DWORD result=0;
    if(WaitForSingleObject(child,INFINITE)!=WAIT_OBJECT_0||!GetExitCodeProcess(child,&result))return 1;
    return static_cast<int>(result);
}
