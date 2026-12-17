// Run in a new empty directory. OS clipboard calls require a unique, private window station.
#include "../MyPaint/pch.h"
#include "../MyPaint/PaintClipboard.h"
#include "../MyPaint/PaintProject.h"
#include "ResourceCounts.h"
#include <crtdbg.h>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using resource_test::check;
CWinApp app;
const paint::Pixel pixels[]={{255,0,0,255},{11,197,51,121},{41,82,232,0},{253,252,251,255}};
std::vector<char> fileBytes(const char* file) {
    std::ifstream in(file,std::ios::binary);
    check(in.good(),"read test file");
    return std::vector<char>{std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
void projectChecks() {
    const wchar_t* path=L"format-test.mypaint";
    check(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES,"fresh working directory");
    paint::Document doc(2,2,{3,5,7,9});
    doc.layers[0].name=L"바탕";
    doc.layers.push_back({paint::Raster(2,2,{}),L"숨김 · α",false});
    doc.layers.push_back({paint::Raster(2,2,{5,8,13,21}),L"덮개",true});
    for(int i=0;i<4;++i) doc.layers[1].raster.set(i%2,i/2,pixels[i]);
    doc.active=1;
    std::wstring error;
    check(paint::SaveProject(path,doc,error),"project save");
    paint::Document reopened;
    check(paint::LoadProject(path,reopened,error),"project open");
    check(reopened.width()==2&&reopened.height()==2&&reopened.active==1&&reopened.layers.size()==3,"project metadata");
    for(size_t layer=0;layer<3;++layer) {
        check(reopened.layers[layer].name==doc.layers[layer].name &&
              reopened.layers[layer].visible==doc.layers[layer].visible,"layer sequence, name and visibility");
        for(int y=0;y<2;++y) for(int x=0;x<2;++x)
            check(reopened.layers[layer].raster.get(x,y)==doc.layers[layer].raster.get(x,y),"project straight RGBA");
    }
    const auto original=fileBytes("format-test.mypaint");
    paint::Document sentinel(1,1,pixels[1]);
    check(SetFileAttributesW(path,FILE_ATTRIBUTE_READONLY)!=FALSE,"mark project readonly");
    const bool refused=!paint::SaveProject(path,sentinel,error);
    SetFileAttributesW(path,FILE_ATTRIBUTE_NORMAL);
    check(refused && fileBytes("format-test.mypaint")==original,"readonly project preserves original bytes");
    std::ofstream truncated("format-truncated.mypaint",std::ios::binary);
    truncated.write(original.data(),static_cast<std::streamsize>(original.size()-1));
    truncated.close();
    check(!paint::LoadProject(L"format-truncated.mypaint",sentinel,error) && sentinel.width()==1 &&
          sentinel.layers[0].raster.get(0,0)==pixels[1],"truncated project preserves destination");
    WIN32_FIND_DATAW data{};
    HANDLE find=FindFirstFileW(L".mypaint-*.tmp",&data);
    if(find!=INVALID_HANDLE_VALUE) FindClose(find);
    check(find==INVALID_HANDLE_VALUE,"project temporary file cleanup");
    std::puts("Project round-trip (3 ordered layers, active hidden layer, Unicode and A=0 RGB), readonly and corrupt rollback PASS");
}
struct Station {
    HWINSTA original=nullptr,station=nullptr;
    HDESK priorDesktop=nullptr,desktop=nullptr;
    bool setup() {
        wchar_t previous[256]{},created[256]{},verified[256]{};
        original=GetProcessWindowStation(); priorDesktop=GetThreadDesktop(GetCurrentThreadId());
        DWORD length=0;
        if(!GetUserObjectInformationW(original,UOI_NAME,previous,sizeof(previous),&length)) return false;
        // Only administrators may choose an explicit name. Request an OS-assigned, new station.
        station=CreateWindowStationW(nullptr,CWF_CREATE_ONLY,WINSTA_ALL_ACCESS,nullptr);
        if(!station || !GetUserObjectInformationW(station,UOI_NAME,created,sizeof(created),&length) ||
           !created[0] || !_wcsicmp(created,previous) || !_wcsicmp(created,L"WinSta0")) return false;
        if(!SetProcessWindowStation(station)) return false;
        desktop=CreateDesktopW(L"ClipboardTest",nullptr,nullptr,0,GENERIC_ALL,nullptr);
        if(!desktop || !SetThreadDesktop(desktop)) return false;
        return GetUserObjectInformationW(GetProcessWindowStation(),UOI_NAME,verified,sizeof(verified),&length) &&
               _wcsicmp(verified,created)==0;
    }
    ~Station() {
        if(original) SetProcessWindowStation(original);
        if(priorDesktop) SetThreadDesktop(priorDesktop);
        if(desktop) CloseDesktop(desktop);
        if(station) CloseWindowStation(station);
    }
};
void putDib(HWND owner,const void* data,size_t size) {
    HGLOBAL buffer=GlobalAlloc(GMEM_MOVEABLE,size);
    check(buffer!=nullptr,"allocate test DIB");
    void* memory=GlobalLock(buffer);
    check(memory!=nullptr,"lock test DIB");
    memcpy(memory,data,size);
    GlobalUnlock(buffer);
    check(OpenClipboard(owner)!=FALSE,"open isolated clipboard");
    bool ok=EmptyClipboard()!=FALSE && SetClipboardData(CF_DIB,buffer)!=nullptr;
    CloseClipboard();
    if(!ok) GlobalFree(buffer);
    check(ok,"publish isolated DIB");
}
void clipboardChecks(CWnd& window) {
    paint::Raster original(2,2);
    for(int i=0;i<4;++i)original.set(i%2,i/2,pixels[i]);
    for(int cycle=0;cycle<110;++cycle) {
        check(paint::CopyPixels(window,original),"CF_DIBV5 encode");
        paint::Raster output;
        check(paint::PastePixels(window,output),"CF_DIBV5 decode");
        check(output.width()==2&&output.height()==2,"clipboard size");
        for(int i=0;i<4;++i)check(output.get(i%2,i/2)==pixels[i],"clipboard hidden RGB, orientation or channels");
        if(cycle==9||cycle==59||cycle==109)
            resource_test::report(cycle==9?"clip-warm":cycle==59?"clip-mid":"clip-end",resource_test::processCounts());
    }
    struct BottomUp { BITMAPINFOHEADER header; BYTE rows[16]; } dib{};
    dib.header.biSize=sizeof(dib.header);
    dib.header.biWidth=2; dib.header.biHeight=2;
    dib.header.biPlanes=1; dib.header.biBitCount=24; dib.header.biCompression=BI_RGB;
    const BYTE data[]={3,2,1,6,5,4,0,0,9,8,7,12,11,10,0,0};
    memcpy(dib.rows,data,sizeof(data));
    putDib(window, &dib,sizeof(dib));
    paint::Raster out;
    check(paint::PastePixels(window,out) && out.get(0,0)==paint::Pixel{7,8,9,255} &&
          out.get(1,1)==paint::Pixel{4,5,6,255},"bottom-up padded 24bpp DIB");
    // This is a cut-short ordinary header. No user-supplied clipboard input is used.
    putDib(window,&dib,8);
    check(!paint::PastePixels(window,out) && out.get(0,0)==paint::Pixel{7,8,9,255},"truncated DIB rejected without editing");
    std::puts("Isolated clipboard: 100 CF_DIBV5 round trips, hidden RGB, padded bottom-up DIB and truncated DIB PASS");
}
}
int main() {
    int code=0;
    try {
        check(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"COM");
        projectChecks();
        CoUninitialize();
        Station isolated;
        if(!isolated.setup()) {
            std::printf("Window station isolation unavailable (%lu), clipboard checks skipped\n",GetLastError());
            return 3;
        }
        check(AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),0)!=FALSE,"MFC");
        HWND target=CreateWindowExW(0,L"STATIC",L"MyPaint QA",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandle(nullptr),nullptr);
        check(target!=nullptr,"test clipboard owner window");
        CWnd owner;
        owner.Attach(target);
        clipboardChecks(owner);
        owner.Detach();
        DestroyWindow(target);
    }catch(const std::exception& e){
        std::fprintf(stderr,"FAIL %s\n",e.what());code=1;
    }
    return code;
}
