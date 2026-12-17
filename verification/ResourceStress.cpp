// Build from a VS x64 developer prompt with /MTd /D_DEBUG /D_UNICODE /DUNICODE.
// Link PaintModel.cpp, PaintIO.cpp and PaintPanel.cpp. Run in an empty test directory.
#include "../MyPaint/pch.h"
#include "../MyPaint/PaintIO.h"
#include "../MyPaint/PaintPanel.h"
#include <crtdbg.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <cstdio>
#include <stdexcept>
#include <thread>
#pragma comment(lib, "psapi.lib")

#include "ResourceCounts.h"

namespace {
using resource_test::check;
using resource_test::processCounts;
using resource_test::report;
CWinApp app;
const wchar_t fixture[] = L"resource-seed.png";
const paint::Pixel red{255,0,0,255}, green{0,255,0,128}, blue{0,0,255,0}, white{255,255,255,255};
struct TestWindow {
    HWND value=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandle(nullptr),nullptr);
    TestWindow(){check(value!=nullptr,"message window");}
    ~TestWindow(){DestroyWindow(value);}
};
void discardMessages(HWND window) {
    MSG msg{};
    while(PeekMessage(&msg,window,AnalysisReady,AnalysisReady,PM_REMOVE)) {}
}
std::atomic<bool> injectionArmed{false},injectionFired{false};
DWORD testThread=0;
int __cdecl failWorkerRow(int operation,void*,size_t size,int,long,const unsigned char*,int) {
    if(operation==_HOOK_ALLOC && size==509*sizeof(paint::Pixel) &&
       GetCurrentThreadId()!=testThread && injectionArmed.exchange(false)) {
        injectionFired=true;
        return FALSE;
    }
    return TRUE;
}
void workerAllocationFailure() {
    TestWindow window;
    paint::Document sample(509,1);
    AnalysisWorker worker;
    worker.Start(window.value);
    testThread=GetCurrentThreadId();
    auto prior=_CrtSetAllocHook(failWorkerRow);
    injectionArmed=true;
    const AnalysisKey first{1,2,3};
    worker.Submit(sample,{0,0,509,1},first);
    bool error=false,done=false;
    paint::Histogram histogram;
    const auto start=GetTickCount64();
    while(GetTickCount64()-start<3000 && !(done=worker.Take(first,histogram,&error))) Sleep(1);
    injectionArmed=false;
    _CrtSetAllocHook(prior);
    check(injectionFired && done && error,"injected worker row allocation failure");
    const AnalysisKey second{1,2,4};
    worker.Submit(sample,{0,0,1,1},second);
    while(!worker.Take(second,histogram,&error)){
        check(GetTickCount64()-start<4500,"post-failure request timeout");
        Sleep(1);
    }
    check(!error && histogram.pixelCount==1,"worker recovered after allocation failure");
    std::puts("Worker forced row allocation failure and subsequent request PASS");
}
void runCycle(unsigned round) {
    TestWindow window;
    AnalysisWorker worker;
    worker.Start(window.value);
    paint::Raster loaded;
    std::wstring error;
    check(paint::LoadImageFile(fixture,loaded,error),"open PNG");
    paint::Document doc(loaded.width(),loaded.height());
    doc.layers[0].raster=std::move(loaded);
    paint::History history;
    paint::Document before=doc;
    for(int p=8;p<40;++p) doc.layers[0].raster.set(p,p,red);
    history.commit(before,doc);
    check(history.undo(doc)&&!history.dirty(),"undo/savepoint");
    check(history.redo(doc),"redo");
    before=doc;
    doc.layers.push_back({paint::Raster(doc.width(),doc.height()),L"L2",true});
    doc.layers.back().raster.set(3,4,green);
    doc.active=1;
    history.commit(before,doc);
    check(doc.composite(3,4)==green,"layer");
    paint::Document big(8192,8192,blue);
    worker.Submit(big,{0,0,8192,8192},{round,1,1});
    // Edit a snapshot's backing tile while an earlier request may still be scanning it.
    big.layers[0].raster.set(0,0,red);
    worker.Cancel();
    const AnalysisKey latest{round+1,2,3};
    worker.Submit(doc,{0,0,doc.width(),doc.height()},latest);
    doc.layers[1].raster.set(3,4,white);
    paint::Histogram result;
    DWORD start=GetTickCount();
    while(!worker.Take(latest,result)){
        discardMessages(window.value);
        check(GetTickCount()-start<5000,"latest result timed out");
        Sleep(1);
    }
    check(result.pixelCount==96*64 && result.bins[3][128]==1,"immutable snapshot result");
    check(!worker.Take({round,1,1},result),"stale result");
    worker.Submit(big,{0,0,8192,8192},{round+1,3,4});
    worker.Stop();
    check(!worker.Take({round+1,3,4},result),"shutdown pending result");
    discardMessages(window.value);
}
void writeSeed() {
    paint::Document doc(96,64,blue);
    doc.layers[0].raster.set(0,0,white);
    std::wstring error;
    check(GetFileAttributesW(fixture)==INVALID_FILE_ATTRIBUTES,"choose an unused working directory");
    check(paint::SaveImageFile(fixture,doc,error),"WIC seed");
}
void failedOperations() {
    std::wstring error;
    FILE* corrupt=nullptr;
    check(_wfopen_s(&corrupt,L"resource-damaged.png",L"wbx")==0,"new damaged PNG");
    unsigned char data[]{137,80,78,71,13,10,26,10};
    std::fwrite(data,sizeof(data),1,corrupt);
    std::fclose(corrupt);
    paint::Raster target(1,1,green);
    check(!paint::LoadImageFile(L"resource-damaged.png",target,error)&&target.get(0,0)==green,"failed decode rollback");
    paint::Document replacement(1,1,red);
    HANDLE noWrite=CreateFileW(fixture,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    check(noWrite!=INVALID_HANDLE_VALUE,"lock fixture");
    bool rejected=!paint::SaveImageFile(fixture,replacement,error);
    CloseHandle(noWrite);
    check(rejected,"locked destination rollback");
    check(SetFileAttributesW(fixture,FILE_ATTRIBUTE_READONLY)!=FALSE,"mark readonly");
    rejected=!paint::SaveImageFile(fixture,replacement,error);
    SetFileAttributesW(fixture,FILE_ATTRIBUTE_NORMAL);
    check(rejected && paint::LoadImageFile(fixture,target,error) && target.width()==96 && target.get(0,0)==white,"readonly rollback");
    WIN32_FIND_DATAW entry{};
    HANDLE find=FindFirstFileW(L".mypaint-*.tmp",&entry);
    if(find!=INVALID_HANDLE_VALUE) FindClose(find);
    check(find==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND,"temp file cleanup");
    check(!paint::Raster::validSize(INT_MAX,INT_MAX),"oversized image");
}
}
int main() {
    if(!AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),0)) return 2;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 3;
    int status=0;
    try {
        writeSeed();
        failedOperations();
        workerAllocationFailure();
        for(unsigned i=0;i<10;++i) runCycle(i);
        report("warm",processCounts());
        _CrtMemState first{},last{},diff{};
        _CrtMemCheckpoint(&first);
        for(unsigned i=0;i<100;++i){
            runCycle(i+10);
            if(i==49) report("mid",processCounts());
        }
        _CrtMemCheckpoint(&last);
        const bool changed=_CrtMemDifference(&diff,&first,&last)!=0;
        report("end",processCounts());
        std::printf("CRT changed=%d normal_blocks=%lld normal_bytes=%lld client_blocks=%lld client_bytes=%lld\n",
                    changed,static_cast<long long>(diff.lCounts[_NORMAL_BLOCK]),static_cast<long long>(diff.lSizes[_NORMAL_BLOCK]),
                    static_cast<long long>(diff.lCounts[_CLIENT_BLOCK]),static_cast<long long>(diff.lSizes[_CLIENT_BLOCK]));
        check(!changed,"CRT checkpoint difference");
        std::puts("100 resource cycles PASS");
    } catch(const std::exception& e) {
        std::printf("FAIL %s\n",e.what());
        status=1;
    }
    CoUninitialize();
    return status;
}
