#include "pch.h"
#include "PaintPanel.h"

AnalysisWorker::~AnalysisWorker(){Stop();}
void AnalysisWorker::Start(HWND window){
    target=window;
    thread=std::thread(&AnalysisWorker::Run,this);
}
void AnalysisWorker::Cancel(){
    std::lock_guard<std::mutex> lock(mutex);
    ++ticket;
    pending.reset();
    ready=false;
}
void AnalysisWorker::Submit(const paint::Document& doc,paint::Rect roi,AnalysisKey key){
    std::lock_guard<std::mutex> lock(mutex);
    if(stopping) return;
    pending.reset(new Request{doc,roi,key,++ticket});
    ready=false;
    wake.notify_one();
}
void AnalysisWorker::Stop(){
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping=true;
        ++ticket;
        pending.reset();
        ready=false;
    }
    wake.notify_one();
    if(thread.joinable()) thread.join();
}
bool AnalysisWorker::Take(AnalysisKey key,paint::Histogram& result,bool* error){
    std::lock_guard<std::mutex> lock(mutex);
    if(!ready||!(key==resultKey)) return false;
    result=histogram;
    if(error)*error=failed;
    ready=false;
    return true;
}
void AnalysisWorker::Run(){
    for(;;){
        std::unique_ptr<Request> job;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock,[&]{return stopping||pending;});
            if(stopping) return;
            job=std::move(pending);
        }
        paint::Histogram result{};
        bool error=false;
        try{
            if(!paint::analyze(job->doc,job->rect,result,[&]{return job->ticket!=ticket.load();})) continue;
        }catch(CMemoryException* e){e->Delete();error=true;}
        catch(const std::exception&){error=true;}
        std::lock_guard<std::mutex> lock(mutex);
        if(stopping||job->ticket!=ticket.load()) continue;
        histogram=result;
        resultKey=job->key;
        ready=true;
        failed=error;
        if(!::PostMessage(target,AnalysisReady,0,0)) ready=false;
    }
}
BEGIN_MESSAGE_MAP(PaintPanel,CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONDOWN()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
    ON_MESSAGE(WM_MOUSELEAVE,&PaintPanel::OnMouseLeave)
END_MESSAGE_MAP()
void PaintPanel::OnPaint(){
    CPaintDC dc(this);
    CRect area;
    GetClientRect(area);
    const auto px=[&](int v){return MulDiv(v,dpi,96);};
    dc.FillSolidRect(area,dark?RGB(33,43,48):RGB(252,253,250));
    dc.SetViewportOrg(0,-scrollY);
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(dark?RGB(239,243,237):RGB(29,50,51));
    CFont font,heading;
    font.CreateFontW(-px(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Malgun Gothic");
    heading.CreateFontW(-px(18),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    auto old=dc.SelectObject(&heading);
    dc.TextOut(px(13),px(12),L"Custom Analysis");
    dc.SelectObject(&font);
    CString line;
    if(roi.empty()) line=L"캔버스를 드래그해 영역을 지정하세요.";
    else line.Format(L"X %d    Y %d",roi.left,roi.top);
    dc.TextOut(px(13),px(43),line);
    if(!roi.empty()){
        line.Format(L"너비 %d px    높이 %d px",roi.width(),roi.height());
        dc.TextOut(px(13),px(65),line);
        line.Format(L"총 %llu 픽셀",static_cast<unsigned long long>(roi.width())*roi.height());
        dc.TextOut(px(13),px(87),line);
        dc.TextOut(px(13),px(109), ready?(histogram.hasTransparency?L"투명 픽셀 포함 · 예":L"투명 픽셀 포함 · 아니요"):(failed?L"분석을 시작할 수 없습니다.":L"결과 대기 중"));
    }
    const wchar_t* channels[]={L"R   빨강",L"G   초록",L"B   파랑",L"A   알파"};
    COLORREF colors[]={RGB(212,87,75),RGB(42,152,106),RGB(67,126,205),RGB(150,111,178)};
    int y=px(145);
    int band=(std::max)(px(49),(std::min)(px(106),(area.Height()-y-px(55))/4));
    for(int c=0;c<4;++c,y+=band){
        auto& rect=charts[c];
        rect.SetRect(px(13),y+px(19),area.right-px(13),y+band-px(5));
        dc.TextOut(px(13),y,channels[c]);
        dc.FillSolidRect(rect,dark?RGB(48,58,61):RGB(233,239,234));
        if(!ready || rect.Height()<=0 || rect.Width()<=0) continue;
        const auto& bins=histogram.bins[c];
        auto maximum=*std::max_element(bins.begin(),bins.end());
        if(maximum==0) continue;
        line.Format(L"%llu",static_cast<unsigned long long>(maximum));
        SIZE size=dc.GetTextExtent(line);
        dc.TextOut(rect.right-size.cx,y,line);
        for(int i=0;i<256;++i){
            if(!bins[i]) continue;
            int left=rect.left+i*rect.Width()/256;
            int right=(std::max)(left+1,static_cast<int>(rect.left)+(i+1)*rect.Width()/256);
            int h=(std::max)(1,static_cast<int>(static_cast<double>(bins[i])*rect.Height()/maximum));
            dc.FillSolidRect(left,rect.bottom-h,right-left,h,colors[c]);
        }
        if(c==hoverChannel && hoverBin>=0)
            dc.FillSolidRect(rect.left+rect.Width()*hoverBin/256,rect.top,1,rect.Height(),dark?RGB(255,255,255):RGB(22,22,22));
    }
    dc.TextOut(px(13),y,L"0"); 
    dc.TextOut(area.right-px(37),y,L"255");
    if(ready&&hoverChannel>=0&&hoverBin>=0&&histogram.pixelCount){
        auto n=histogram.bins[hoverChannel][hoverBin];
        line.Format(L"%c %d   ·   %llu px   ·   %.2f%%",L"RGBA"[hoverChannel],hoverBin,static_cast<unsigned long long>(n),100.0*n/histogram.pixelCount);
    }else line=L"가로축 값   ·   세로축 픽셀 수";
    dc.TextOut(px(13),y+px(20),line);
    dc.SelectObject(old);
}
void PaintPanel::OnMouseMove(UINT,CPoint p){
    p.y+=scrollY;
    int channel=-1,bin=-1;
    for(int c=0;c<4;++c){
        auto box=charts[c];
        if(box.PtInRect(p)&&box.Width()>0){
            channel=c;
            bin=Bounded(((p.x-box.left+1)*256-1)/box.Width(),0,255);
            break;
        }
    }
    if(channel!=hoverChannel||bin!=hoverBin){
        hoverChannel=channel;
        hoverBin=bin;
        UpdateAccessibleName();
        Invalidate(FALSE);
    }
    TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,m_hWnd,0};
    TrackMouseEvent(&event);
}
LRESULT PaintPanel::OnMouseLeave(WPARAM,LPARAM){
    if(GetFocus()!=this)hoverChannel=hoverBin=-1;
    UpdateAccessibleName();
    Invalidate(FALSE);
    return 0;
}
void PaintPanel::OnLButtonDown(UINT flags,CPoint point){SetFocus();OnMouseMove(flags,point);}
void PaintPanel::OnSize(UINT type,int w,int h){
    CWnd::OnSize(type,w,h);
    int extent=MulDiv(396,dpi,96);
    scrollY=Bounded(scrollY,0,(std::max)(0,extent-h));
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,extent-1,static_cast<UINT>((std::max)(0,h)),scrollY,0};
    SetScrollInfo(SB_VERT,&info,TRUE);
}
void PaintPanel::OnVScroll(UINT cmd,UINT,CScrollBar*){
    SCROLLINFO info{sizeof(info),SIF_ALL};GetScrollInfo(SB_VERT,&info);
    int pos=scrollY;
    if(cmd==SB_LINEUP)pos-=MulDiv(24,dpi,96);
    else if(cmd==SB_LINEDOWN)pos+=MulDiv(24,dpi,96);
    else if(cmd==SB_PAGEUP)pos-=info.nPage;
    else if(cmd==SB_PAGEDOWN)pos+=info.nPage;
    else if(cmd==SB_THUMBTRACK||cmd==SB_THUMBPOSITION)pos=info.nTrackPos;
    scrollY=Bounded(pos,0,(std::max)(0,info.nMax+1-static_cast<int>(info.nPage)));
    SetScrollPos(SB_VERT,scrollY,TRUE);Invalidate(FALSE);
}
BOOL PaintPanel::OnMouseWheel(UINT,short delta,CPoint){OnVScroll(delta>0?SB_LINEUP:SB_LINEDOWN,0,nullptr);return TRUE;}
bool PaintPanel::HandleKey(WPARAM key){
    if(key!=VK_LEFT&&key!=VK_RIGHT&&key!=VK_UP&&key!=VK_DOWN&&key!=VK_HOME&&key!=VK_END)return false;
    if(hoverChannel<0){hoverChannel=0;hoverBin=0;}
    if(key==VK_LEFT||key==VK_RIGHT)hoverBin=Bounded(hoverBin+(key==VK_LEFT?-1:1),0,255);
    if(key==VK_UP||key==VK_DOWN)hoverChannel=Bounded(hoverChannel+(key==VK_UP?-1:1),0,3);
    if(key==VK_HOME)hoverBin=0;
    if(key==VK_END)hoverBin=255;
    UpdateAccessibleName();Invalidate(FALSE);return true;
}
void PaintPanel::UpdateAccessibleName(){
    CString name=L"Custom Analysis";
    if(roi.empty())name+=L" · 영역 없음";
    else{
        CString summary;summary.Format(L" · X %d · Y %d · 너비 %d · 높이 %d · %llu px",
            roi.left,roi.top,roi.width(),roi.height(),static_cast<unsigned long long>(roi.width())*roi.height());
        name+=summary;
        if(ready)name+=histogram.hasTransparency?L" · 투명 포함":L" · 불투명";
        else name+=failed?L" · 분석 실패":L" · 결과 대기";
        if(ready&&hoverChannel>=0&&hoverBin>=0){
            auto n=histogram.bins[hoverChannel][hoverBin];
            summary.Format(L" · %c[%d] %llu (%.2f%%)",L"RGBA"[hoverChannel],hoverBin,static_cast<unsigned long long>(n),100.0*n/histogram.pixelCount);
            name+=summary;
        }
    }
    CString prior;GetWindowText(prior);
    if(prior!=name){SetWindowText(name);::NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,m_hWnd,OBJID_CLIENT,CHILDID_SELF);}
}
