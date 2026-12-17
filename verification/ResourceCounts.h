#pragma once
#include <cstdio>
#include <stdexcept>
#include <psapi.h>
#include <tlhelp32.h>
#pragma comment(lib, "psapi.lib")
namespace resource_test {
inline void check(bool value,const char* test) {
    if (!value) throw std::runtime_error(test);
}
struct Counts {
    DWORD handles, gdi, user, threads;
    SIZE_T bytes;
};
inline Counts processCounts() {
    HANDLE process=GetCurrentProcess();
    Counts n{};
    check(GetProcessHandleCount(process,&n.handles)!=FALSE,"GetProcessHandleCount");
    PROCESS_MEMORY_COUNTERS_EX memory{};
    check(GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory))!=FALSE,"GetProcessMemoryInfo");
    n.bytes=memory.PrivateUsage;
    n.gdi=GetGuiResources(process,GR_GDIOBJECTS);
    n.user=GetGuiResources(process,GR_USEROBJECTS);
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    check(snapshot!=INVALID_HANDLE_VALUE,"CreateToolhelp32Snapshot");
    THREADENTRY32 entry{};
    entry.dwSize=sizeof(entry);
    if(Thread32First(snapshot,&entry)){
        do {
            if(entry.th32OwnerProcessID==GetCurrentProcessId()) ++n.threads;
        } while(Thread32Next(snapshot,&entry));
    }
    CloseHandle(snapshot);
    check(n.threads>0,"Thread32First");
    return n;
}
inline void report(const char* stage,Counts n) {
    std::printf("%s GDI=%lu USER=%lu handles=%lu threads=%lu private_bytes=%llu\n",
                stage,n.gdi,n.user,n.handles,n.threads,static_cast<unsigned long long>(n.bytes));
}
}
