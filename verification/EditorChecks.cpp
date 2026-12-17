// Console harness. Run with editor-fixture.mypaint as argument in a fresh, empty test directory.
// Links MyPaintDlg.cpp, Paint*.cpp and the application's resources. Does not switch desktops.
#include "../MyPaint/pch.h"
#include "../MyPaint/MyPaintDlg.h"
#include "../MyPaint/PaintProject.h"
#include <cstdio>
#include <set>
#include <stdexcept>

namespace {
CWinApp app;
using paint::Document;
using paint::Pixel;
const Pixel paper{255,255,255,255}, ink{37,81,161,255};
const wchar_t fileName[]=L"editor-fixture.mypaint";
constexpr UINT runTests=WM_APP+700;

void require(bool value,const char* reason)
{
    if(!value)throw std::runtime_error(reason);
}

bool same(const Document& a,const Document& b)
{
    if(a.width()!=b.width()||a.height()!=b.height()||a.active!=b.active||a.layers.size()!=b.layers.size())return false;
    for(size_t i=0;i<a.layers.size();++i){
        const auto& left=a.layers[i];const auto& right=b.layers[i];
        if(left.name!=right.name||left.visible!=right.visible)return false;
        for(int y=0;y<a.height();++y)for(int x=0;x<a.width();++x)
            if(left.raster.get(x,y)!=right.raster.get(x,y))return false;
    }
    return true;
}

std::vector<unsigned> pixels(const Document& d)
{
    std::vector<unsigned> result;
    for(int y=0;y<d.height();++y)for(int x=0;x<d.width();++x){
        const auto p=d.composite(x,y);
        result.push_back(unsigned(p.r)|(unsigned(p.g)<<8)|(unsigned(p.b)<<16)|(unsigned(p.a)<<24));
    }
    return result;
}

Document seed()
{
    Document d(64,48);
    d.layers[0].name=L"바탕 시험";
    d.layers[0].raster.set(0,0,{12,35,240,0});
    return d;
}

class EditorChecks : public CMyPaintDlg {
public:
    int failures=0;
private:
    void command(UINT id){SendMessage(WM_COMMAND,id);}
    LPARAM position(CPoint p) const {
        const auto device=canvas.ToView(p);
        return MAKELPARAM(device.x,device.y);
    }
    void gesture(std::initializer_list<CPoint> points){
        const auto first=points.begin(), last=points.end()-1;
        canvas.SendMessage(WM_LBUTTONDOWN,MK_LBUTTON,position(*first));
        for(auto i=first+1;i<points.end();++i)canvas.SendMessage(WM_MOUSEMOVE,MK_LBUTTON,position(*i));
        canvas.SendMessage(WM_LBUTTONUP,0,position(*last));
    }
    void fixture(Document d){
        canvas.Cancel();doc=std::move(d);history.reset();canvas.Reset();Refresh();
    }
    template<class F> void group(const char* label,F fn){
        try{fn();std::printf("PASS %s\n",label);}
        catch(const std::exception& e){++failures;std::printf("FAIL %s: %s\n",label,e.what());}
    }
    void undoTo(const Document& before){
        require(history.dirty()&&history.canUndo(),"edit did not create history");
        command(CmdUndo);
        require(same(doc,before),"undo did not restore all layer pixels and metadata");
        require(!history.dirty(),"undo did not return to saved state");
    }
    void tools(bool shapes){
        const Document blank=seed();
        std::vector<UINT> commands;
        if(shapes){
            for(UINT c=CmdLine;c<=CmdStar;++c)commands.push_back(c);
            for(UINT c=extras::FirstPreset;c<=extras::LastPreset;++c)commands.push_back(c);
        }else for(UINT c=CmdRoundBrush;c<=CmdWatercolor;++c)commands.push_back(c);
        std::set<std::vector<unsigned>> outputs;
        for(auto id:commands){
            char label[40];sprintf_s(label,"%s command %u",shapes?"shape":"brush",id);
            group(label,[&]{
                fixture(blank);primary=ink;command(shapes?CmdSize3:CmdSize9);command(id);
                if(id==extras::Polygon){
                    gesture({{10,12}});gesture({{45,16}});gesture({{19,36}});
                    canvas.SendMessage(WM_LBUTTONDBLCLK,MK_LBUTTON,position({19,36}));
                }else{
                    gesture({{10,12},{44,36}});
                    if(id==CmdCurve)gesture({{44,7}});
                }
                auto result=pixels(doc);
                require(result!=pixels(blank),"no changed pixels");
                require(outputs.insert(std::move(result)).second,"duplicate output for the same gesture");
                undoTo(blank);
            });
        }
        require(commands.size()==(shapes?23u:9u),"preset count");
    }
    void layerOps(){
        auto blank=seed();fixture(blank);
        command(CmdLayerAdd);
        require(doc.active==1&&doc.layers.size()==2&&doc.layers[1].raster.get(0,0).a==0,"add transparent layer");
        command(CmdPencil);command(CmdSize1);primary=ink;gesture({{14,14}});
        command(CmdLayerDuplicate);
        require(doc.active==2&&doc.layers[2].raster.get(14,14)==ink,"duplicate active layer");
        const auto name=doc.layers[2].name;
        command(CmdLayerDown);
        require(doc.active==1&&doc.layers[1].name==name,"move down");
        command(CmdLayerUp);
        require(doc.active==2&&doc.layers[2].name==name,"move up");
        command(CmdLayerDelete);
        require(doc.active==1&&doc.layers.size()==2&&doc.layers[1].raster.get(14,14)==ink,"delete");
        while(history.canUndo())command(CmdUndo);
        require(same(doc,blank)&&!history.dirty(),"layer command undo chain");
    }
    void merge(bool bottomVisible,bool topVisible){
        Document original(7,5,{0,28,223,255});
        original.layers.push_back({paint::Raster(7,5),L"위",true});
        original.layers[1].raster.set(1,2,{211,76,19,128});original.active=1;
        Document revealed=original;
        original.layers[0].visible=bottomVisible;original.layers[1].visible=topVisible;
        fixture(original);command(CmdLayerMerge);
        require(doc.layers.size()==1&&doc.active==0,"merge count");
        require(doc.layers[0].visible==(bottomVisible||topVisible),"merged visibility");
        require(pixels(doc)==pixels(original),"merge changed visible result");
        if(!bottomVisible&&!topVisible){
            command(CmdLayerToggle);
            require(pixels(doc)==pixels(revealed),"revealing merged hidden pair lost their pixels");
            command(CmdUndo);
        }
        undoTo(original);
    }
    void transforms(){
        Document original(32,24);
        original.layers.push_back({paint::Raster(32,24),L"숨김",false});
        for(size_t n=0;n<2;++n)for(int y=0;y<24;++y)for(int x=0;x<32;++x){
            Pixel p={BYTE(x*7+n),BYTE(y*9),BYTE(x+y),BYTE((x+y*2+n)%7?135:0)};
            original.layers[n].raster.set(x,y,p);
        }
        for(UINT id:{CmdRotateRight,CmdRotateLeft,CmdRotate180,CmdFlipH,CmdFlipV,CmdCrop}){
            fixture(original);
            if(id==CmdCrop){command(CmdSelect);gesture({{17,14},{4,3}});}
            command(id);
            const bool turn=id==CmdRotateRight||id==CmdRotateLeft;
            require(doc.width()==(turn?24:id==CmdCrop?14:32)&&doc.height()==(turn?32:id==CmdCrop?12:24),"transform dimensions");
            for(int y=0;y<doc.height();++y)for(int x=0;x<doc.width();++x){
                int sx=x,sy=y;
                if(id==CmdRotateRight){sx=y;sy=23-x;}
                else if(id==CmdRotateLeft){sx=31-y;sy=x;}
                else if(id==CmdRotate180){sx=31-x;sy=23-y;}
                else if(id==CmdFlipH)sx=31-x;
                else if(id==CmdFlipV)sy=23-y;
                else{sx=x+4;sy=y+3;}
                for(int n=0;n<2;++n)require(doc.layers[n].raster.get(x,y)==original.layers[n].raster.get(sx,sy),"transformed layer pixel");
            }
            undoTo(original);
        }
    }
    void selection(){
        Document original(48,40);
        for(int y=4;y<=18;++y)for(int x=6;x<=21;++x)original.layers[0].raster.set(x,y,ink);
        fixture(original);command(CmdSelect);gesture({{9,7},{13,11}});
        require(canvas.Selected(13,11)&&!canvas.Selected(14,11),"rectangle boundary");
        command(CmdDelete);
        for(int y=0;y<40;++y)for(int x=0;x<48;++x){
            const auto expected=(x>=9&&x<=13&&y>=7&&y<=11)?Pixel{}:original.composite(x,y);
            require(doc.composite(x,y)==expected,"delete outside/inside selection");
        }
        undoTo(original);command(CmdSelect);gesture({{9,7},{13,11}});gesture({{10,8},{29,25}});
        for(int y=0;y<40;++y)for(int x=0;x<48;++x){
            const auto expected=(x>=9&&x<=13&&y>=7&&y<=11)?Pixel{}:
                (x>=28&&x<=32&&y>=24&&y<=28)?ink:original.composite(x,y);
            require(doc.composite(x,y)==expected,"moved selection source/destination pixels");
        }
        undoTo(original);command(CmdLasso);gesture({{6,4},{21,4},{6,18},{6,4}});
        require(canvas.Selected(8,6)&&!canvas.Selected(19,16),"lasso polygon selection");
        command(CmdDelete);
        require(!doc.composite(8,6).a&&doc.composite(19,16)==ink,"lasso delete");
        undoTo(original);
    }
    void background(){
        Document original(30,30);
        for(int y=7;y<=20;++y)for(int x=8;x<=21;++x)original.layers[0].raster.set(x,y,ink);
        original.layers[0].raster.set(10,12,paper);
        fixture(original);command(CmdRemoveBackground);
        for(int y=0;y<30;++y)for(int x=0;x<30;++x){
            auto expected=original.composite(x,y);
            if(y<7||y>20||x<8||x>21)expected.a=0;
            require(doc.composite(x,y)==expected,"edge-connected background mask");
        }
        undoTo(original);
    }
    void roundTrip(){
        fixture(seed());command(CmdLayerAdd);command(CmdPencil);primary=ink;gesture({{14,8},{22,13}});
        command(CmdLayerToggle);
        const Document expected=doc;
        command(CmdSave);
        require(!history.dirty(),"project did not mark saved");
        command(CmdNew);
        require(doc.layers.size()==1&&doc.width()!=expected.width(),"new document");
        command(extras::FirstRecent);
        require(same(doc,expected)&&!history.canUndo()&&!history.dirty(),"reopened project differs");
    }
    void scaledInterface(){
        const int physical=dpi;
        CRect initial;GetWindowRect(initial);
        fixture(Document(800,600));command(CmdPencil);
        for(int simulated:{96,120,144,192}){
            for(int logical:{560,810,1227}){
                CRect requested(0,0,MulDiv(logical,simulated,96),MulDiv(785,simulated,96));
                SendMessage(WM_DPICHANGED,MAKEWPARAM(simulated,simulated),reinterpret_cast<LPARAM>(&requested));
                require(dpi==simulated,"DPI delivery");
                CRect work;canvas.GetWindowRect(work);
                CRect bar;GetDlgItem(1120)->GetWindowRect(bar);
                require(work.bottom==bar.top && bar.Height()==Px(34),"canvas/status boundary");
                std::vector<CRect> seen;
                for(CWnd* w=GetWindow(GW_CHILD);w;w=w->GetNextWindow()){
                    wchar_t name[32]{};::GetClassName(w->GetSafeHwnd(),name,32);
                    if(_wcsicmp(name,L"Button") || !(w->GetStyle()&WS_VISIBLE))continue;
                    CRect r;w->GetWindowRect(r);
                    require(!r.IsRectEmpty()&&r.left>=work.left&&r.right<=work.right&&r.bottom<=work.top,"visible ribbon hit area");
                    for(const auto& other:seen){CRect overlap;require(!overlap.IntersectRect(r,other),"ribbon controls overlap");}
                    seen.push_back(r);
                }
                auto* edit=static_cast<CEdit*>(GetDlgItem(1120)->GetDlgItem(1123));
                edit->SetWindowText(L"71%");edit->SetModify(TRUE);
                GetDlgItem(1120)->SendMessage(WM_COMMAND,MAKEWPARAM(1123,EN_KILLFOCUS),reinterpret_cast<LPARAM>(edit->GetSafeHwnd()));
                require(std::abs(canvas.zoom-.71)<1.e-10,"typed 71% zoom");
                edit->SetWindowText(L"invalid");edit->SetModify(TRUE);
                GetDlgItem(1120)->SendMessage(WM_COMMAND,MAKEWPARAM(1123,EN_KILLFOCUS),reinterpret_cast<LPARAM>(edit->GetSafeHwnd()));
                CString label;edit->GetWindowText(label);require(label==L"71%","invalid zoom restored");
            }
        }
        SendMessage(WM_DPICHANGED,MAKEWPARAM(physical,physical),reinterpret_cast<LPARAM>(&initial));
    }
    void viewTransforms(){
        SetWindowPos(nullptr,0,0,Px(1227),Px(785),SWP_NOMOVE|SWP_NOZORDER);
        fixture(Document(800,600));command(CmdPencil);
        canvas.ZoomAt(.71,canvas.Viewport().CenterPoint());
        CRect view=canvas.Viewport();
        auto first=canvas.ToView({0,0}),end=canvas.ToView({800,600});
        const double scale=.71*dpi/96.0;
        require(end.x-first.x==int(std::ceil(800*scale-1.e-9))&&end.y-first.y==int(std::ceil(600*scale-1.e-9)),
                "71 percent extents");
        require(std::abs((first.x-view.left)-(view.right-end.x))<=1&&
                std::abs((first.y-view.top)-(view.bottom-end.y))<=1,"small document center");
        command(CmdAnalysis);gesture({{200,200},{100,100}});
        require(canvas.roi.left==100&&canvas.roi.top==100&&canvas.roi.right==201&&canvas.roi.bottom==201,
                "reverse ROI after fractional zoom and panel change");
        command(CmdPencil);
        fixture(Document(2400,1600));
        CPoint anchor=canvas.Viewport().CenterPoint();
        CPoint before=canvas.ToImage(anchor);
        canvas.ZoomAt(1.25,anchor);
        CPoint after=canvas.ToImage(anchor);
        require(std::abs(before.x-after.x)<=1&&std::abs(before.y-after.y)<=1,"zoom anchor");
        canvas.SendMessage(WM_HSCROLL,SB_BOTTOM);
        canvas.SendMessage(WM_VSCROLL,SB_BOTTOM);
        end=canvas.ToView({2400,1600});view=canvas.Viewport();
        require(end.x<=view.right&&end.y<=view.bottom&&end.x>view.right-Px(20)&&end.y>view.bottom-Px(20),
                "scroll range reaches last pixels");
        before=canvas.ToImage(view.CenterPoint());
        command(CmdLayers);
        after=canvas.ToImage(canvas.Viewport().CenterPoint());
        require(std::abs(before.x-after.x)<=1&&std::abs(before.y-after.y)<=1,"panel center anchor");
        command(CmdLayers);
        CRect bounds;canvas.GetClientRect(bounds);
        fixture(Document((bounds.Width()-Px(31))*96/dpi,2400));
        view=canvas.Viewport();
        require(view.Width()<bounds.Width()&&view.Height()<bounds.Height(),"a vertical scrollbar can require a horizontal one");
    }
    BOOL OnInitDialog() override{
        std::puts("MFC editor initializing");
        BOOL value=CMyPaintDlg::OnInitDialog();PostMessage(runTests);return value;
    }
    LRESULT WindowProc(UINT msg,WPARAM w,LPARAM l) override{
        if(msg!=runTests)return CMyPaintDlg::WindowProc(msg,w,l);
        group("command-line project open",[&]{require(same(doc,seed()),"fixture project");});
        group("shape preset list",[&]{tools(true);});
        group("brush preset list",[&]{tools(false);});
        group("layer add, duplicate, reorder, delete and undo",[&]{layerOps();});
        for(int mask=0;mask<4;++mask){
            char label[50];sprintf_s(label,"merge bottomVisible=%d topVisible=%d",mask&1,mask>>1);
            group(label,[&]{merge((mask&1)!=0,(mask&2)!=0);});
        }
        group("five transforms and cropped rectangle, all layer pixels",[&]{transforms();});
        group("rectangular and freehand selection, move/delete/undo",[&]{selection();});
        group("border-connected background and interior hole",[&]{background();});
        group("centering, fractional ROI, scroll range and zoom/panel anchors",[&]{viewTransforms();});
        group("96/120/144/192 DPI, 3 widths, nonoverlapping controls and typed/invalid zoom",[&]{scaledInterface();});
        group("project Save/New/Recent command round trip",[&]{roundTrip();});
        EndDialog(IDOK);return 0;
    }
};
}

int wmain(int argc,wchar_t** argv)
{
    std::setvbuf(stdout,nullptr,_IONBF,0);
    if(argc!=2||wcscmp(argv[1],fileName)!=0||GetFileAttributesW(fileName)!=INVALID_FILE_ATTRIBUTES)return 3;
    std::puts("Preparing isolated editor desktop");
    wchar_t desktopName[64];
    swprintf_s(desktopName,L"MyPaint-Editor-QA-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    HDESK old=GetThreadDesktop(GetCurrentThreadId());
    HDESK isolated=CreateDesktopW(desktopName,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if(!isolated||!SetThreadDesktop(isolated)){std::printf("isolated desktop unavailable: %lu\n",GetLastError());return 3;}
    if(!AfxWinInit(GetModuleHandle(nullptr),nullptr,GetCommandLine(),0))return 3;
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_WIN95_CLASSES};InitCommonControlsEx(&common);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 3;
    int code=1;
    try{
        std::wstring error;require(paint::SaveProject(fileName,seed(),error),"fixture creation");
        std::puts("Opening editor fixture");
        EditorChecks dialog;app.m_pMainWnd=&dialog;
        const auto modal=dialog.DoModal();app.m_pMainWnd=nullptr;
        if(modal==IDOK&&dialog.failures==0)code=0;
        std::printf("EDITOR CHECKS failures=%d modal=%lld\n",dialog.failures,static_cast<long long>(modal));
    }catch(const std::exception& e){std::fprintf(stderr,"FAIL %s\n",e.what());}
    CoUninitialize();SetThreadDesktop(old);CloseDesktop(isolated);return code;
}
