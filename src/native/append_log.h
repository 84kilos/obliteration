#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstring>

// Keep file creation/filter-driver work off repeated combat log messages.
// Writes remain synchronous and serialized, so observers can read complete
// lines immediately. One handle belongs to this logger until close/exit.
class AppendLog {
    SRWLOCK lock=SRWLOCK_INIT;
    HANDLE file=INVALID_HANDLE_VALUE;
    bool closeOnDestruction;
public:
    enum class Lifetime { Scope, Process };
    explicit AppendLog(Lifetime lifetime=Lifetime::Scope):closeOnDestruction(lifetime==Lifetime::Scope){}
    AppendLog(const AppendLog&)=delete;
    AppendLog& operator=(const AppendLog&)=delete;
    ~AppendLog(){if(closeOnDestruction)close();}
    void append(const wchar_t* path,const char* text){
        AcquireSRWLockExclusive(&lock);
        if(file==INVALID_HANDLE_VALUE)
            file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
                             nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE){
            DWORD written;
            const auto length=strlen(text);
            char line[1024];
            if(length<=sizeof(line)-2){
                memcpy(line,text,length);
                memcpy(line+length,"\r\n",2);
                WriteFile(file,line,static_cast<DWORD>(length+2),&written,nullptr);
            }else{
                WriteFile(file,text,static_cast<DWORD>(length),&written,nullptr);
                WriteFile(file,"\r\n",2,&written,nullptr);
            }
        }
        ReleaseSRWLockExclusive(&lock);
    }
    void close(){
        AcquireSRWLockExclusive(&lock);
        if(file!=INVALID_HANDLE_VALUE){CloseHandle(file);file=INVALID_HANDLE_VALUE;}
        ReleaseSRWLockExclusive(&lock);
    }
};
