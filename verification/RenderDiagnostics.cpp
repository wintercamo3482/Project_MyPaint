// In-process white-box checks. This executable is built separately from MyPaint.exe.
#include "pch.h"
#include "MyPaintDlg.h"
#include "ResourceCounts.h"
#include <cstdio>
#include <functional>

namespace {
CWinApp application;
const UINT begin=WM_APP+708;
LARGE_INTEGER freq{};
FILE* detail=nullptr;
struct Observation{
    const char* phase;int iteration;LONGLONG start,composed,presented;CRect clip;
    double composeUs,presentUs;unsigned long long document;int width,height;unsigned long long allocations;
};
std::vector<Observation> observations;
using resource_test::check;
class TestDialog : public CMyPaintDlg {
public:
    bool ok=false;
private:
    BOOL OnInitDialog() override{
        BOOL r=CMyPaintDlg::OnInitDialog();PostMessage(begin);return r;
    }
    void flush(){canvas.UpdateWindow();GdiFlush();}
    void force(){canvas.Invalidate(FALSE);flush();}
    CPoint pos(int x,int y)const{return canvas.ToView({x,y});}
    COLORREF pixel(CPoint p){CClientDC dc(&canvas); return dc.GetPixel(p);}
    std::vector<DWORD> canvasPixels(){
        CClientDC dc(&canvas);CDC memory;check(memory.CreateCompatibleDC(&dc)!=FALSE,"snapshot DC");
        CRect r;canvas.GetClientRect(r);BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=r.Width();
        info.bmiHeader.biHeight=-r.Height();info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        void* pixels=nullptr;
        HBITMAP bitmap=CreateDIBSection(dc.GetSafeHdc(),&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        check(bitmap&&pixels,"snapshot DIB");HGDIOBJ old=SelectObject(memory.GetSafeHdc(),bitmap);
        BOOL copied=memory.BitBlt(0,0,r.Width(),r.Height(),&dc,0,0,SRCCOPY);GdiFlush();
        auto p=static_cast<DWORD*>(pixels);
        std::vector<DWORD> result(p,p+size_t(r.Width())*r.Height());
        SelectObject(memory.GetSafeHdc(),old);DeleteObject(bitmap);check(copied!=FALSE,"snapshot copy");return result;
    }
    void mouse(UINT m,CPoint p){canvas.SendMessage(m,m==WM_LBUTTONUP?0:MK_LBUTTON,MAKELPARAM(p.x,p.y));}
    void drag(CPoint a,CPoint b){mouse(WM_LBUTTONDOWN,a);mouse(WM_MOUSEMOVE,b);mouse(WM_LBUTTONUP,b);}
    void cmd(UINT v){SendMessage(WM_COMMAND,v);}
    void refresh(){RedrawWindow(nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);flush();}
    void suite(const char* phase,int n,const std::function<void(int)>& action){
        auto before=canvas.PaintStats();auto prior=before.paints;
        double compose=0,present=0;
        for(int i=0;i<n;++i){
            action(i);flush();
            const auto& s=canvas.PaintStats();
            if(prior==s.paints)continue;
            prior=s.paints;
            const CRect& r=s.lastClip;
            CRect extent;canvas.GetClientRect(extent);
            unsigned long long document=1;
#ifndef MYPAINT_RENDER_BASELINE
            document=s.samples[(s.paints-1)%s.samples.size()].document;
#endif
            double a=(s.lastComposed-s.lastStart)*1e6/freq.QuadPart;
            double b=(s.lastPresented-s.lastComposed)*1e6/freq.QuadPart;
            compose+=a;present+=b;
            if(observations.size()<4096)observations.push_back({phase,i,s.lastStart,s.lastComposed,s.lastPresented,
                r,a,b,document,extent.Width(),extent.Height(),s.allocations});
        }
        const auto& s=canvas.PaintStats();
        auto count=s.paints-before.paints;
        printf("stage=%s iterations=%d paints=%llu erases=%llu frame_allocations=%llu full=%llu partial=%llu commits=%llu avg_compose_us=%.2f avg_present_us=%.2f\n",
               phase,n,count,s.erases-before.erases,s.allocations-before.allocations,s.fullRenders-before.fullRenders,
               s.partialRenders-before.partialRenders,s.presents-before.presents,count?compose/count:0,count?present/count:0);
    }
    void run(){
        SetWindowPos(&wndTop,40,40,1227,785,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        cmd(extras::ThemeDark);cmd(CmdZoom100);refresh();force();force();
        const auto q=pos(175,130);
        check(pixel(q)==RGB(255,255,255),"task HWND DC white calibration");
#ifdef MYPAINT_RENDER_BASELINE
        canvas.observeFill=true;
        for(int isolated=0;isolated<=1;++isolated){
            canvas.excludeDoc=isolated!=0;force();
            const auto& s=canvas.PaintStats();
            printf("screen_dc experiment=%s middle=%06x,%06x,%06x final=%06x,%06x,%06x\n",
                isolated?"exclude-document-from-fill":"original",
                s.afterFill[0],s.afterFill[1],s.afterFill[2],s.afterUpload[0],s.afterUpload[1],s.afterUpload[2]);
            for(int k=0;k<3;++k){
                check(s.afterFill[k]==(isolated?RGB(255,255,255):RGB(23,31,35)),"isolated document fill");
                check(s.afterUpload[k]==RGB(255,255,255),"completed document upload");
            }
        }
        canvas.observeFill=false;canvas.excludeDoc=false;
#endif
        suite("full-invalidations",36,[&](int){canvas.Invalidate(FALSE);});
        cmd(CmdSelect);drag(pos(30,35),pos(115,90));flush();
        check(canvas.Selected(50,55),"selection hit test");
        suite("selected-pointer",64,[&](int i){canvas.SendMessage(WM_MOUSEMOVE,0,MAKELPARAM(pos(150+i,150).x,pos(150+i,150).y));});
        cmd(CmdBrush);cmd(CmdSize1);mouse(WM_LBUTTONDOWN,pos(45,55));
        suite("held-brush",96,[&](int i){
            const int x=46+i;
            check(doc.composite(x,55).r==255,"next brush target initially white");
            mouse(WM_MOUSEMOVE,pos(x,55));
            check(doc.composite(x,55).r<180,"brush target changed in model on this move");
        });
        mouse(WM_LBUTTONUP,pos(141,55));flush();check(doc.composite(65,55).r<180,"brush sample changed");
        cmd(CmdAnalysis);drag(pos(45,55),pos(145,125));flush();
        check(canvas.roi.width()==101,"ROI size after creation");
        mouse(WM_LBUTTONDOWN,pos(70,70));
        suite("held-roi-move",96,[&](int i){
            const int dx=i%38,dy=i%27;
            mouse(WM_MOUSEMOVE,pos(70+dx,70+dy));
            check(canvas.roi.left==45+dx&&canvas.roi.top==55+dy,"ROI matches every dispatched move");
        });
        puts("synchronous messages dispatched=96 brush-model-pixel matches=96; dispatched=96 ROI-position matches=96");
        mouse(WM_LBUTTONUP,pos(79,78));flush();
        check(canvas.roi.left==54&&canvas.roi.top==63,"ROI movement committed");
        auto partial=canvasPixels();force();
        auto full=canvasPixels();
        size_t different=0;
        for(size_t i=0;i<partial.size();++i)if((partial[i]&0xffffff)!=(full[i]&0xffffff))++different;
        printf("roi partial vs full redraw: retained mismatching pixels=%zu of %zu\n",different,full.size());
        check(different==0,"previous ROI edge or grip still present");
        cmd(CmdPencil);refresh();
        suite("forced-erase",1,[&](int){canvas.Invalidate(TRUE);});
#ifndef MYPAINT_RENDER_BASELINE
        for(int i=0;i<3;++i){
            auto p=pos(300+30*i,175+i*40);
            check(pixel(p)==RGB(255,255,255),"white completed frame");
            doc.layers[0].raster.set(300+30*i,175+i*40,{193,33,67,255});
        }
        auto before=canvas.PaintStats();canvas.FailNextPaint();force();
        check(canvas.PaintStats().failures==before.failures+1&&canvas.PaintStats().fallbacks==before.fallbacks+1,"failure counted");
        for(int i=0;i<3;++i)check(pixel(pos(300+30*i,175+i*40))==RGB(255,255,255),"prior good pixels preserved");
        // Allow the normal WM_TIMER retry to run, without supplying a manual repaint.
        ULONGLONG until=GetTickCount64()+1500;
        while(GetTickCount64()<until && canvas.PaintStats().presents==before.presents){
            MSG msg{};while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}
            Sleep(5);
        }
        for(int i=0;i<3;++i)check(pixel(pos(300+30*i,175+i*40))==RGB(193,33,67),"timer retry presents all changed pixels");
        doc=paint::Document(800,600,{57,128,226,255});canvas.Reset();
        canvas.FailNextPaint();force();
        check(pixel(pos(175,130))!=RGB(255,255,255),"new document rejects old completed frame");
        force();check(pixel(pos(175,130))==RGB(57,128,226),"new document completed correctly");
        doc=paint::Document(800,600,{0,0,0,0});canvas.Reset();force();
        CPoint white=pos(80,80),alternate=pos(88,80);
        check(pixel(white)==RGB(255,255,255)&&pixel(alternate)==RGB(214,214,214),"transparent checkerboard composition");
        cmd(CmdChecker);force();
        check(pixel(white)==RGB(255,255,255)&&pixel(alternate)==RGB(255,255,255),"white transparent background");
        puts("transparent checkerboard and white-background toggle PASS");
        puts("same-document last frame, timer retry, new-document epoch PASS");
#endif
        ok=true;EndDialog(IDOK);
    }
    LRESULT WindowProc(UINT m,WPARAM w,LPARAM l) override{
        if(m==begin){
            try{run();}catch(const std::exception& e){fprintf(stderr,"diagnostic failure: %s\n",e.what());EndDialog(IDABORT);}
            return 0;
        }
        return CMyPaintDlg::WindowProc(m,w,l);
    }
};
}
int main(){
    setvbuf(stdout,nullptr,_IONBF,0);
    QueryPerformanceFrequency(&freq);
    if(!AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),0))return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    if(fopen_s(&detail,"paint-events.csv","wb"))return 2;
    observations.reserve(4096);
    fputs("stage,iteration,start_qpc,composed_qpc,presented_qpc,left,top,right,bottom,compose_us,present_us,document,canvas_width,canvas_height,frame_allocations\n",detail);
    TestDialog d;application.m_pMainWnd=&d;d.DoModal();application.m_pMainWnd=nullptr;
    for(const auto& s:observations){
        fprintf(detail,"%s,%d,%lld,%lld,%lld,%d,%d,%d,%d,%.3f,%.3f,%llu,%d,%d,%llu\n",
                s.phase,s.iteration,s.start,s.composed,s.presented,s.clip.left,s.clip.top,s.clip.right,s.clip.bottom,
                s.composeUs,s.presentUs,s.document,s.width,s.height,s.allocations);
    }
    fclose(detail);CoUninitialize();return d.ok?0:1;
}
