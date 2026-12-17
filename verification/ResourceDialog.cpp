// Test the actual MFC dialog, canvas, WIC import and worker on an invisible test desktop.
// Pass resource-ui.png as the sole argument, in a new empty working directory.
#include "../MyPaint/pch.h"
#include "../MyPaint/MyPaintDlg.h"
#include "../MyPaint/PaintIO.h"
#include "ResourceCounts.h"
#include <crtdbg.h>
#include <cstdio>

namespace {
using namespace resource_test;
CWinApp app;
constexpr UINT startTest = WM_APP+705;
const paint::Pixel source[]={{255,0,0,255},{0,255,0,128},{0,0,255,0},{255,255,255,255}};
class DialogProbe : public CMyPaintDlg {
public:
    const char* failure=nullptr;
    bool verified=false;
    bool testCancellation=false;
private:
    ULONGLONG deadline=0;
    bool cancelledSave=false;
    BOOL OnInitDialog() override {
        BOOL result=CMyPaintDlg::OnInitDialog();
        PostMessage(startTest);
        return result;
    }
    void stroke(int x,int y,int x2,int y2) {
        const auto first=canvas.ToView({x,y}),last=canvas.ToView({x2,y2});
        const LPARAM a=MAKELPARAM(first.x,first.y), b=MAKELPARAM(last.x,last.y);
        canvas.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,a);
        canvas.SendMessage(WM_MOUSEMOVE,MK_LBUTTON,b);
        canvas.SendMessage(WM_LBUTTONUP,0,b);
    }
    void beginChecks() {
        check(doc.width()==96&&doc.height()==64,"normal command-line WIC import");
        check(doc.composite(1,0)==source[1] && !history.dirty(),"clean seed");
        SendMessage(WM_COMMAND,CmdPencil);
        const auto old=doc.composite(15,15);
        stroke(10,10,22,22);
        check(doc.composite(15,15)!=old && history.dirty(),"canvas mouse stroke");
        if(testCancellation) {
            const paint::Pixel drawn=doc.composite(15,15);
            check(SetTimer(43,15,nullptr)!=0,"file dialog cancel timer");
            SendMessage(WM_COMMAND,CmdSaveAs);
            KillTimer(43);
            check(cancelledSave && history.dirty() && doc.composite(15,15)==drawn,"cancelled Save As rollback");
            paint::Raster reloaded;
            std::wstring error;
            check(paint::LoadImageFile(L"resource-ui.png",reloaded,error) && reloaded.get(15,15)==old,
                  "cancelled Save As preserved original");
        }
        SendMessage(WM_COMMAND,CmdUndo);
        check(doc.composite(15,15)==old && !history.dirty(),"undo returns to opened PNG");
        SendMessage(WM_COMMAND,CmdLayerAdd);
        check(doc.layers.size()==2 && history.dirty(),"layer menu command");
        SendMessage(WM_COMMAND,CmdUndo);
        check(doc.layers.size()==1 && !history.dirty(),"undo layer add");
        GetDlgItem(AnalysisButtonId)->SendMessage(BM_CLICK);
        check(tool==Tool::Analysis,"analysis button");
        stroke(1,1,0,0);
        check(canvas.roi.width()==2 && canvas.roi.height()==2,"reverse ROI mouse input");
        RedrawWindow(nullptr,nullptr,RDW_UPDATENOW|RDW_INVALIDATE|RDW_ALLCHILDREN);
        deadline=GetTickCount64()+4000;
        check(SetTimer(42,10,nullptr)!=0,"analysis timer");
    }
    void checkResult() {
        const auto panel=static_cast<PaintPanel*>(GetDlgItem(PanelId));
        if(!panel->ready){
            check(!panel->failed && GetTickCount64()<deadline,"GUI histogram timeout");
            return;
        }
        const auto& h=panel->histogram;
        check(h.pixelCount==4 && h.hasTransparency && !history.dirty(),"ROI read-only");
        for(int c=0;c<4;++c) for(int v=0;v<256;++v){
            const unsigned expected=(c==3 ? (v==0||v==128 ? 1 : v==255 ? 2 : 0) : (v==0||v==255 ? 2 : 0));
            check(h.bins[c][v]==expected,"GUI RGBA bins");
        }
        KillTimer(42);
        RedrawWindow(nullptr,nullptr,RDW_UPDATENOW|RDW_INVALIDATE|RDW_ALLCHILDREN);
        verified=true;
        PostMessage(WM_CLOSE);
    }
    LRESULT WindowProc(UINT message,WPARAM wp,LPARAM lp) override {
        try {
            if(message==startTest){beginChecks();return 0;}
            if(message==WM_TIMER && wp==42){checkResult();return 0;}
            if(message==WM_TIMER && wp==43){
                ::EnumThreadWindows(::GetCurrentThreadId(),[](HWND candidate,LPARAM p)->BOOL {
                    auto self=reinterpret_cast<DialogProbe*>(p);
                    if(!::IsWindowVisible(candidate) || ::GetWindow(candidate,GW_OWNER)!=self->GetSafeHwnd()) return TRUE;
                    wchar_t name[40]{};
                    ::GetClassNameW(candidate,name,40);
                    if(wcscmp(name,L"#32770") || !::GetDlgItem(candidate,IDCANCEL)) return TRUE;
                    self->cancelledSave=::PostMessageW(candidate,WM_COMMAND,IDCANCEL,0)!=FALSE;
                    return FALSE;
                },reinterpret_cast<LPARAM>(this));
                return 0;
            }
            return CMyPaintDlg::WindowProc(message,wp,lp);
        } catch(const std::exception& e){
            std::fprintf(stderr,"Dialog failure: %s\n",e.what());
            failure="dialog test";
            KillTimer(42);
            EndDialog(IDABORT);
            return 0;
        }
    }
};
void cycle(bool testCancellation=false) {
    {
        DialogProbe dialog;
        dialog.testCancellation=testCancellation;
        app.m_pMainWnd=&dialog;
        const auto result=dialog.DoModal();
        app.m_pMainWnd=nullptr;
        check(result==IDCANCEL && dialog.verified && !dialog.failure,"full MFC dialog lifecycle");
    }
    app.OnIdle(0);
    app.OnIdle(1);
    GdiFlush();
}
}
int main() {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    // No switch to this desktop. Tests cannot steal focus or touch the user's clipboard.
    wchar_t name[80];
    swprintf_s(name,L"MyPaint-QA-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK original=GetThreadDesktop(GetCurrentThreadId());
    HDESK isolated=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if(!isolated || !SetThreadDesktop(isolated)) {
        std::printf("Test desktop creation unavailable (Win32 %lu)\n",GetLastError());
        if(isolated) CloseDesktop(isolated);
        return 3;
    }
    if(!AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),0)) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    int code=0;
    try {
        check(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"COM STA");
        {
            paint::Document doc(96,64);
            for(int n=0;n<4;++n)doc.layers[0].raster.set(n%2,n/2,source[n]);
            std::wstring error;
            check(GetFileAttributesW(L"resource-ui.png")==INVALID_FILE_ATTRIBUTES,"fresh test directory");
            check(paint::SaveImageFile(L"resource-ui.png",doc,error),"create PNG fixture");
        }
        cycle(true);
        std::puts("Save As cancel preserved undo state, document pixels and original file PASS");
        if(GetEnvironmentVariableW(L"MYPAINT_QA_GUI_QUICK",nullptr,0)==0) {
        for(int n=0;n<8;++n)cycle();
        report("warm",processCounts());
        _CrtMemState first{},half{},last{},diff{};
        _CrtMemCheckpoint(&first);
        for(int n=1;n<=100;++n) {
            cycle();
            if(n==50){_CrtMemCheckpoint(&half);report("mid",processCounts());}
        }
        _CrtMemCheckpoint(&last);
        report("end",processCounts());
        const bool changed=_CrtMemDifference(&diff,&first,&last)!=0;
        std::printf("CRT changed=%d normal_blocks=%lld normal_bytes=%lld client_blocks=%lld client_bytes=%lld\n",
                    changed,static_cast<long long>(diff.lCounts[_NORMAL_BLOCK]),static_cast<long long>(diff.lSizes[_NORMAL_BLOCK]),
                    static_cast<long long>(diff.lCounts[_CLIENT_BLOCK]),static_cast<long long>(diff.lSizes[_CLIENT_BLOCK]));
        check(!changed,"CRT checkpoint grew");
        std::puts("100 GUI dialog lifetime cycles PASS");
        }
    } catch(const std::exception& e){
        std::fprintf(stderr,"FAIL %s\n",e.what());
        code=1;
    }
    CoUninitialize();
    SetThreadDesktop(original);
    CloseDesktop(isolated);
    return code;
}
