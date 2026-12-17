#include "pch.h"
#include "PaintStatus.h"
#include "MyPaintDlg.h"
#include <cwctype>

namespace {
enum { Bar=1120, Minus=1121, Slider=1122, Percent=1123, Plus=1124, Fit=1125 };
CString ZoomLabel(double zoom){
    CString value; value.Format(L"%.2f",zoom*100);
    value.TrimRight(L"0"); value.TrimRight(L"."); return value+L"%";
}
}
BEGIN_MESSAGE_MAP(PaintStatus,CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_DRAWITEM()
    ON_WM_CTLCOLOR()
    ON_WM_HSCROLL()
    ON_NOTIFY(NM_CUSTOMDRAW,Slider,OnTrackDraw)
END_MESSAGE_MAP()

BOOL PaintStatus::CreateBar(CMyPaintDlg& dialog){
    owner=&dialog;
    if(!CreateEx(WS_EX_CONTROLPARENT,AfxRegisterWndClass(0),L"상태 표시줄",
        WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN,CRect{},&dialog,Bar))return FALSE;
    const DWORD button=WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW;
    if(!percent.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,CRect{},this,Percent) ||
       !minus.Create(L"축소",button,CRect{},this,Minus) ||
       !slider.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,CRect{},this,Slider) ||
       !plus.Create(L"확대",button,CRect{},this,Plus) ||
       !fit.Create(L"창에 맞추기",button,CRect{},this,Fit))return FALSE;
    percent.SetLimitText(12);
    slider.SetWindowText(L"캔버스 배율"); slider.SetRange(-400,500);slider.SetPageSize(25);
    Update(dialog,L"");return TRUE;
}

void PaintStatus::Arrange(){
    if(!fit.GetSafeHwnd()||!dpi)return;
    CRect r;GetClientRect(r);
    auto px=[&](int value){return MulDiv(value,dpi,96);};
    int right=r.right-px(8);
    auto place=[&](CWnd& w,int logicalWidth,int logicalHeight,bool show=true){
        if(show){
            int width=px(logicalWidth),height=(std::min)(r.Height(),px(logicalHeight));
            w.SetWindowPos(nullptr,right-width,(r.Height()-height)/2,width,height,
                           SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
            right-=width+px(3);
        }else w.ShowWindow(SW_HIDE);
    };
    place(fit,32,25);place(plus,27,25);place(slider,r.Width()>=px(850)?120:78,24,r.Width()>=px(580));
    place(minus,27,25);place(percent,58,20);
    int left=px(9),bottom=r.bottom;
    int docLeft=(std::max)(left,right-px(138));
    int selLeft=(std::max)(left,docLeft-(r.Width()>=px(700)?px(150):0));
    int pointRight=(std::min)(selLeft,left+px(260));
    fields[0].SetRect(left,1,pointRight,bottom);
    fields[1].SetRect(pointRight,1,(std::min)(docLeft,pointRight+px(150)),bottom);
    fields[2].SetRect(fields[1].right,1,(std::min)(right,int(fields[1].right)+px(138)),bottom);
    Invalidate(FALSE);
}

void PaintStatus::Update(CMyPaintDlg& dialog,const CString& message){
    if(!fit.GetSafeHwnd())return;
    if(dpi!=dialog.dpi||dark!=dialog.dark){
        dpi=dialog.dpi;dark=dialog.dark;
        surface=dark?RGB(36,41,45):RGB(247,249,248);
        ink=dark?RGB(227,233,232):RGB(39,52,54);
        line=dark?RGB(78,87,90):RGB(203,212,210);
        accent=dark?RGB(113,213,192):RGB(20,113,99);
        background.DeleteObject();background.CreateSolidBrush(surface);
        CFont next;next.CreatePointFont(90,L"맑은 고딕");
        LOGFONT lf{};next.GetLogFont(&lf);lf.lfHeight=-MulDiv(12,dpi,96);
        next.DeleteObject();next.CreateFontIndirect(&lf);
        percent.SetFont(&next,FALSE);font.DeleteObject();font.Attach(next.Detach());
        Arrange();RedrawWindow(nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    }
    CString values[3];values[0]=message;
    auto selection=(dialog.tool==Tool::Analysis)?dialog.canvas.roi:dialog.canvas.selection;
    if(!selection.empty())values[1].Format(L"%s  %d × %d",dialog.tool==Tool::Analysis?L"ROI":L"선택",selection.width(),selection.height());
    values[2].Format(L"%d × %d px",dialog.doc.width(),dialog.doc.height());
    for(int i=0;i<3;++i)if(values[i]!=labels[i]){
        labels[i]=values[i];InvalidateRect(fields[i],FALSE);
        if(i==0)SetWindowText(message.IsEmpty()?L"상태 표시줄":message.GetString());
    }
    CString zoom=ZoomLabel(dialog.canvas.zoom);
    if(zoom!=displayZoom){
        displayZoom=zoom;
        if(!percent.GetModify()||GetFocus()!=&percent){percent.SetWindowText(zoom);percent.SetModify(FALSE);}
        slider.SetPos(static_cast<int>(std::lround(100*std::log2(dialog.canvas.zoom))));
    }
}

void PaintStatus::SetZoom(double value){
    if(!std::isfinite(value)||value<=0)return;
    owner->canvas.ZoomAt(ClampZoom(value),owner->canvas.Viewport().CenterPoint());
}
void PaintStatus::Commit(){
    if(percent.GetModify()){
        CString s;percent.GetWindowText(s);s.Trim();
        if(s.Right(1)==L"%"){s.Truncate(s.GetLength()-1);s.TrimRight();}
        const wchar_t* first=s;wchar_t* end=nullptr;double number=std::wcstod(first,&end);
        percent.SetModify(FALSE);
        if(end!=first&&!*end)SetZoom(number/100);
    }
    percent.SetWindowText(displayZoom);percent.SetModify(FALSE);
}
BOOL PaintStatus::PreTranslateMessage(MSG* m){
    if(m->hwnd==percent.GetSafeHwnd()&&m->message==WM_KEYDOWN){
        if(m->wParam=='A'&&(GetKeyState(VK_CONTROL)&0x8000)){percent.SetSel(0,-1);return TRUE;}
        if(m->wParam==VK_RETURN||m->wParam==VK_ESCAPE){
            if(m->wParam==VK_ESCAPE)percent.SetModify(FALSE);
            Commit();owner->canvas.SetFocus();return TRUE;
        }
    }
    return CWnd::PreTranslateMessage(m);
}
BOOL PaintStatus::OnCommand(WPARAM w,LPARAM l){
    UINT id=LOWORD(w);
    if(id==Percent&&HIWORD(w)==EN_KILLFOCUS){if(percent.GetModify())Commit();return TRUE;}
    if(HIWORD(w)==BN_CLICKED&&(id==Minus||id==Plus||id==Fit)){
        owner->SendMessage(WM_COMMAND,id==Minus?CmdZoomOut:(id==Plus?CmdZoomIn:CmdFit));return TRUE;
    }
    return CWnd::OnCommand(w,l);
}
void PaintStatus::OnHScroll(UINT code,UINT pos,CScrollBar* bar){
    if(bar&&bar->GetSafeHwnd()==slider.GetSafeHwnd()){SetZoom(std::pow(2.0,slider.GetPos()/100.0));return;}
    CWnd::OnHScroll(code,pos,bar);
}
BOOL PaintStatus::OnEraseBkgnd(CDC*){return TRUE;}
void PaintStatus::OnSize(UINT type,int w,int h){CWnd::OnSize(type,w,h);Arrange();}
void PaintStatus::OnPaint(){
    CPaintDC dc(this);CRect r;GetClientRect(r);dc.FillSolidRect(r,surface);dc.FillSolidRect(0,0,r.Width(),1,line);
    if(!font.GetSafeHandle())return;
    auto old=dc.SelectObject(&font);dc.SetBkMode(TRANSPARENT);dc.SetTextColor(ink);
    for(int i=0;i<3;++i){
        CRect area=fields[i];if(area.IsRectEmpty())continue;
        if(i)dc.FillSolidRect(area.left,area.Height()/4,1,area.Height()/2,line);
        area.DeflateRect(MulDiv(8,dpi,96),0);dc.DrawText(labels[i],area,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    }
    dc.SelectObject(old);
}
HBRUSH PaintStatus::OnCtlColor(CDC* dc,CWnd*,UINT){dc->SetBkColor(surface);dc->SetTextColor(ink);return background.GetSafeHandle()?(HBRUSH)background.GetSafeHandle():GetSysColorBrush(COLOR_WINDOW);}
void PaintStatus::OnDrawItem(int id,LPDRAWITEMSTRUCT d){
    if(id!=Minus&&id!=Plus&&id!=Fit){CWnd::OnDrawItem(id,d);return;}
    CDC* dc=CDC::FromHandle(d->hDC);CRect r(d->rcItem);dc->FillSolidRect(r,(d->itemState&ODS_SELECTED)?line:surface);
    CPoint c=r.CenterPoint();int n=MulDiv(5,dpi,96);CPen pen(PS_SOLID,(std::max)(1,MulDiv(2,dpi,96)),ink);auto old=dc->SelectObject(&pen);
    if(id==Fit){
        for(int dx:{-1,1})for(int dy:{-1,1}){CPoint p(c.x+dx*(n+1),c.y+dy*n);dc->MoveTo(p.x-dx*n/2,p.y);dc->LineTo(p);dc->LineTo(p.x,p.y-dy*n/2);}
    }else{dc->MoveTo(c.x-n,c.y);dc->LineTo(c.x+n+1,c.y);
        if(id==Plus){dc->MoveTo(c.x,c.y-n);dc->LineTo(c.x,c.y+n+1);}}
    dc->SelectObject(old);if(d->itemState&ODS_FOCUS){r.DeflateRect(1,1);dc->DrawFocusRect(r);}
}
void PaintStatus::OnTrackDraw(NMHDR* head,LRESULT* result){
    auto* draw=reinterpret_cast<NMCUSTOMDRAW*>(head);*result=CDRF_DODEFAULT;
    CDC* dc=CDC::FromHandle(draw->hdc);
    if(draw->dwDrawStage==CDDS_PREPAINT){
        CRect r;slider.GetClientRect(r);dc->FillSolidRect(r,surface);
        if(GetFocus()==&slider){r.DeflateRect(1,1);dc->DrawFocusRect(r);}
        *result=CDRF_NOTIFYITEMDRAW;
    }else if(draw->dwDrawStage==CDDS_ITEMPREPAINT){
        CRect r(draw->rc);
        if(draw->dwItemSpec==TBCD_CHANNEL)dc->FillSolidRect(r.left,r.CenterPoint().y-1,r.Width(),3,line);
        else if(draw->dwItemSpec==TBCD_THUMB){
            CRect track;slider.GetChannelRect(track);
            dc->FillSolidRect(track.left,track.CenterPoint().y-1,(std::max)(0L,r.CenterPoint().x-track.left),3,accent);
            int n=MulDiv(6,dpi,96);auto p=r.CenterPoint();CBrush brush(accent);auto b=dc->SelectObject(&brush);
            auto old=dc->SelectStockObject(NULL_PEN);dc->Ellipse(p.x-n,p.y-n,p.x+n+1,p.y+n+1);dc->SelectObject(old);dc->SelectObject(b);
        }
        *result=CDRF_SKIPDEFAULT;
    }
}
