#include "pch.h"
#include "MyPaintDlg.h"
#include <limits>
#include <stdexcept>

namespace {
bool InPolygon(const std::vector<CPoint>& p,int x,int y){
    if(p.size()<3) return false;
    bool inside=false;
    for(size_t i=0,j=p.size()-1;i<p.size();j=i++){
        if((p[i].y>y)!=(p[j].y>y) &&
           x < (static_cast<double>(p[j].x-p[i].x)*(y-p[i].y)/(p[j].y-p[i].y)+p[i].x)) inside=!inside;
    }
    return inside;
}
bool Contains(paint::Rect r,CPoint p){return p.x>=r.left&&p.x<r.right&&p.y>=r.top&&p.y<r.bottom;}
CPoint Corner(paint::Rect r,int i){
    return CPoint(i&1?r.right-1:r.left,i&2?r.bottom-1:r.top);
}
}
BEGIN_MESSAGE_MAP(PaintCanvas,CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_HSCROLL()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_RBUTTONDOWN()
    ON_WM_RBUTTONUP()
    ON_WM_MBUTTONDOWN()
    ON_WM_MBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_CAPTURECHANGED()
    ON_WM_SETCURSOR()
END_MESSAGE_MAP()
int PaintCanvas::Margin() const {return owner->Px(12);}
double PaintCanvas::Scale() const {return zoom*owner->dpi/96.0;}
CPoint PaintCanvas::ToImage(CPoint p) const {
    return CPoint(static_cast<int>(std::floor((p.x-origin.x)/Scale()+1.e-9)),
                  static_cast<int>(std::floor((p.y-origin.y)/Scale()+1.e-9)));
}
CPoint PaintCanvas::ToView(CPoint p) const {
    return CPoint(origin.x+static_cast<int>(std::ceil(p.x*Scale()-1.e-9)),
                  origin.y+static_cast<int>(std::ceil(p.y*Scale()-1.e-9)));
}
CRect PaintCanvas::Box(paint::Rect r) const {return CRect(ToView({r.left,r.top}),ToView({r.right,r.bottom}));}
void PaintCanvas::Reset(bool resetZoom){
    ++documentEpoch; // A frame from an old image must never be a fallback for a new one.
    Cancel();offset={};layoutScale=0;
    if(resetZoom)zoom=1;
    Arrange();
}
void PaintCanvas::Reflow(){Arrange();}
void PaintCanvas::Arrange(const CPoint* zoomAnchor){
    if(!GetSafeHwnd()||!owner)return;
    CRect client;GetClientRect(client);
    if(client.IsRectEmpty())return;
    const CRect previous=viewport;
    const auto previousOrigin=origin,previousLimit=scrollLimit;
    const double previousScale=layoutScale;
    const double scale=Scale();
    const int margin=Margin(),strip=owner->Px(14),band=owner->ruler?owner->Px(21):0;
    const CSize extent(static_cast<int>(std::ceil(owner->doc.width()*scale-1.e-9)),
                       static_cast<int>(std::ceil(owner->doc.height()*scale-1.e-9)));
    const CSize content(extent.cx+2*margin,extent.cy+2*margin);
    bool horizontal=false,vertical=false;
    do {
        const int w=client.Width()-band-(vertical?strip:0),h=client.Height()-band-(horizontal?strip:0);
        bool nextH=content.cx>w,nextV=content.cy>h;
        if(nextH==horizontal && nextV==vertical)break;
        horizontal=nextH;vertical=nextV;
    } while(true);
    viewport={band,band,(std::max)(band,int(client.right)-(vertical?strip:0)),
                        (std::max)(band,int(client.bottom)-(horizontal?strip:0))};
    horizontalBar=horizontal?CRect(viewport.left,viewport.bottom,viewport.right,client.bottom):CRect(0,0,0,0);
    verticalBar=vertical?CRect(viewport.right,viewport.top,client.right,viewport.bottom):CRect(0,0,0,0);
    scrollLimit={int((std::max)(0L,content.cx-viewport.Width())),int((std::max)(0L,content.cy-viewport.Height()))};
    CPoint base(viewport.left+(std::max)(margin,(viewport.Width()-int(extent.cx))/2),
                viewport.top+(std::max)(margin,(viewport.Height()-int(extent.cy))/2));
    if(layoutScale>0 && (zoomAnchor||previous!=viewport||layoutScale!=scale)){
        const auto oldFocus=zoomAnchor?*zoomAnchor:previous.CenterPoint(),newFocus=zoomAnchor?*zoomAnchor:viewport.CenterPoint();
        const double x=(oldFocus.x-origin.x)/layoutScale,y=(oldFocus.y-origin.y)/layoutScale;
        offset={int(std::lround(base.x+x*scale-newFocus.x)),int(std::lround(base.y+y*scale-newFocus.y))};
    }
    offset.x=Bounded(offset.x,0,scrollLimit.x);offset.y=Bounded(offset.y,0,scrollLimit.y);
    origin={base.x-offset.x,base.y-offset.y};layoutScale=scale;
    if(EditingText()){
        const auto at=ToView(textAt);
        inlineText.SetWindowPos(nullptr,at.x,at.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    if(previousScale!=layoutScale||previous!=viewport||previousOrigin!=origin||previousLimit!=scrollLimit)
        Invalidate(FALSE);
}
void PaintCanvas::ZoomAt(double z,CPoint anchor){
    FinishText(true);
    zoom=ClampZoom(z);Arrange(&anchor);
    owner->Refresh(false);
}
void PaintCanvas::OnSize(UINT t,int w,int h){CWnd::OnSize(t,w,h);if(w>0&&h>0)Arrange();}
CRect PaintCanvas::Thumb(bool horizontal) const{
    CRect bar=horizontal?horizontalBar:verticalBar;
    if(bar.IsRectEmpty())return bar;
    const int span=horizontal?bar.Width():bar.Height(),page=horizontal?viewport.Width():viewport.Height();
    const int limit=horizontal?scrollLimit.x:scrollLimit.y,pos=horizontal?offset.x:offset.y;
    const int length=(std::min)(span,(std::max)(owner->Px(24),MulDiv(span,page,(std::max)(1,page+limit))));
    const int trackOffset=limit?MulDiv(span-length,pos,limit):0;
    if(horizontal){bar.left+=trackOffset;bar.right=bar.left+length;bar.DeflateRect(1,owner->Px(3));}
    else{bar.top+=trackOffset;bar.bottom=bar.top+length;bar.DeflateRect(owner->Px(3),1);}
    return bar;
}
bool PaintCanvas::BeginScroll(CPoint p){
    const bool h=horizontalBar.PtInRect(p)!=FALSE;
    if(!h&&!verticalBar.PtInRect(p))return false;
    const CRect thumb=Thumb(h);
    const auto z=h?p.x:p.y,first=h?thumb.left:thumb.top,lastPos=h?thumb.right:thumb.bottom;
    if(z>=first&&z<lastPos){drag=h?Drag::HThumb:Drag::VThumb;panStart=p;originalOffset=offset;SetCapture();}
    else Scroll(h,z<first?SB_PAGEUP:SB_PAGEDOWN);
    return true;
}
void PaintCanvas::Scroll(bool h,UINT code){
    FinishText(true);
    auto& pos=h?offset.x:offset.y;
    const int page=h?viewport.Width():viewport.Height();
    switch(code){
    case SB_LINEUP:pos-=owner->Px(24);break;
    case SB_LINEDOWN:pos+=owner->Px(24);break;
    case SB_PAGEUP:pos-=page;break;
    case SB_PAGEDOWN:pos+=page;break;
    case SB_TOP:pos=0;break;
    case SB_BOTTOM:pos=h?scrollLimit.x:scrollLimit.y;break;
    default:return;
    }
    Arrange();
}
void PaintCanvas::OnHScroll(UINT c,UINT,CScrollBar*){Scroll(true,c);}
void PaintCanvas::OnVScroll(UINT c,UINT,CScrollBar*){Scroll(false,c);}
BOOL PaintCanvas::OnMouseWheel(UINT flags,short delta,CPoint p){
    FinishText(true);ScreenToClient(&p);
    if(flags&MK_CONTROL)ZoomAt(zoom*std::pow(1.25,delta/120.0),p);
    else{(flags&MK_SHIFT?offset.x:offset.y)-=delta*owner->Px(64)/120;Arrange();}
    return TRUE;
}
void PaintCanvas::DrawBars(CDC& dc){
    const COLORREF track=owner->dark?RGB(42,46,49):RGB(232,235,232);
    const COLORREF grip=owner->dark?RGB(119,130,133):RGB(142,151,148);
    for(bool h:{true,false}){
        auto bar=h?horizontalBar:verticalBar;
        if(!bar.IsRectEmpty()){dc.FillSolidRect(bar,track);dc.FillSolidRect(Thumb(h),grip);}
    }
}
BOOL PaintCanvas::OnEraseBkgnd(CDC*){
#ifdef MYPAINT_PAINT_DIAGNOSTICS
    ++counters.erases;
#endif
    return TRUE; // OnPaint owns both successful publication and recovery.
}
namespace {
struct SavedCanvasDC {
    HDC handle;int saved;
    explicit SavedCanvasDC(HDC dc):handle(dc),saved(::SaveDC(dc)){if(!saved)throw std::runtime_error("canvas SaveDC");}
    ~SavedCanvasDC(){::RestoreDC(handle,saved);}
};
struct LocalCanvasDamage {
    bool& active;
    bool previous;
    explicit LocalCanvasDamage(bool& flag):active(flag),previous(flag){active=true;}
    ~LocalCanvasDamage(){active=previous;}
};
#ifdef MYPAINT_PAINT_DIAGNOSTICS
LONGLONG tick(){LARGE_INTEGER t{};QueryPerformanceCounter(&t);return t.QuadPart;}
#endif
}
void PaintCanvas::PaintRegion(const CRect& dirty){
    const DWORD surround=owner->dark?0x001f2529:0x00dce2df;
    for(int y=dirty.top;y<dirty.bottom;++y)std::fill_n(stage.Row(y)+dirty.left,dirty.Width(),surround);
    const CRect document=Box({0,0,owner->doc.width(),owner->doc.height()});
    CRect visible,dst;visible.IntersectRect(dirty,viewport);
    if(dst.IntersectRect(document,visible)){
        const int w=dst.Width();columns.resize(w);
        const int startX=ToImage(dst.TopLeft()).x;
        for(int i=0;i<w;++i)columns[i]=ToImage({dst.left+i,dst.top}).x;
        const int sourceCount=columns.back()-startX+1;
        samples.resize(sourceCount);
        int previousY=-1;DWORD* prior=nullptr;
        for(int sy=dst.top;sy<dst.bottom;++sy){
            DWORD* target=stage.Row(sy)+dst.left;
            const int y=ToImage({dst.left,sy}).y;
            if(y==previousY&&prior){std::copy_n(prior,w,target);continue;}
            owner->doc.compositeRow(startX,y,sourceCount,samples.data());
            int lastX=-1;DWORD value=0;
            for(int i=0;i<w;++i){
                const int x=columns[i];
                if(x!=lastX){
                    const auto p=samples[x-startX];
                    const unsigned bg=owner->checker&&((x/8+y/8)&1)?214:255;
                    auto mix=[&](unsigned c){return (c*p.a+bg*(255-p.a)+127)/255;};
                    value=(mix(p.r)<<16)|(mix(p.g)<<8)|mix(p.b);lastX=x;
                }
                target[i]=value;
            }
            prior=target;previousY=y;
        }
    }
    CDC& dc=*stage.DC();
    SavedCanvasDC saved(stage.Handle());
    if(dc.IntersectClipRect(dirty)==ERROR)throw std::runtime_error("canvas clip");
    {
        SavedCanvasDC clipped(stage.Handle());
        if(dc.IntersectClipRect(viewport)==ERROR)throw std::runtime_error("canvas viewport");
        if(owner->grid&&Scale()>=4&&!dst.IsRectEmpty()){
            const CPoint lo=ToImage(dst.TopLeft()),hi=ToImage(dst.BottomRight());
            for(int x=lo.x;x<=hi.x;++x)dc.FillSolidRect(ToView({x,0}).x,dst.top,1,dst.Height(),RGB(167,174,174));
            for(int y=lo.y;y<=hi.y;++y)dc.FillSolidRect(dst.left,ToView({0,y}).y,dst.Width(),1,RGB(167,174,174));
        }
        dc.Draw3dRect(document.left-1,document.top-1,document.Width()+2,document.Height()+2,RGB(129,144,139),RGB(129,144,139));
        Overlay(dc);
    }
    if(owner->ruler){
        CRect client;GetClientRect(client);int band=owner->Px(21);
        const auto bg=owner->dark?RGB(49,55,57):RGB(241,242,233),fg=owner->dark?RGB(218,224,223):RGB(50,65,60);
        dc.FillSolidRect(0,0,client.Width(),band,bg);dc.FillSolidRect(0,0,band,client.Height(),bg);
        dc.SetBkMode(TRANSPARENT);dc.SetTextColor(fg);dc.SelectStockObject(DEFAULT_GUI_FONT);
        int step=1;while(step*Scale()<owner->Px(55))step*=2;
        for(int axis=0;axis<2;++axis){
            int extent=axis?owner->doc.height():owner->doc.width();
            int first=(std::max)(0,(int)(axis?ToImage({0,0}).y:ToImage({0,0}).x))/step*step;
            for(int v=first;v<=extent;v+=step){
                auto g=ToView({v,v});int z=axis?g.y:g.x;
                if(z>(axis?viewport.bottom:viewport.right))break;
                CString label;label.Format(L"%d",v);
                if(axis){dc.FillSolidRect(0,z,band,1,fg);dc.TextOut(0,z+1,label);}
                else{dc.FillSolidRect(z,0,1,band,fg);dc.TextOut(z+2,0,label);}
            }
        }
    }
    DrawBars(dc);
    ::GdiFlush(); // GDI must finish before the next direct access to this DIB.
}
void PaintCanvas::Fallback(CDC& dc,const CRect& clip){
    CRect reuse;
    if(frontEpoch!=documentEpoch||!reuse.IntersectRect(front.Bounds(),clip)){
        dc.FillSolidRect(clip,owner->dark?RGB(31,37,41):RGB(220,226,223));
        return;
    }
    // Exposed strips from a resize have no previous pixels.
    if(reuse!=clip){
        if(clip.right>reuse.right)dc.FillSolidRect(reuse.right,clip.top,clip.right-reuse.right,clip.Height(),owner->dark?RGB(31,37,41):RGB(220,226,223));
        if(clip.bottom>reuse.bottom)dc.FillSolidRect(clip.left,reuse.bottom,reuse.Width(),clip.bottom-reuse.bottom,owner->dark?RGB(31,37,41):RGB(220,226,223));
    }
    ::BitBlt(dc.GetSafeHdc(),reuse.left,reuse.top,reuse.Width(),reuse.Height(),front.Handle(),reuse.left,reuse.top,SRCCOPY);
}
void PaintCanvas::OnPaint(){
    // Keep disjoint ROI edges disjoint when repairing the memory buffers.
    alignas(RGNDATA) unsigned char regionBytes[sizeof(RGNDATAHEADER)+96*sizeof(RECT)]{};
    auto data=reinterpret_cast<RGNDATA*>(regionBytes);
    CRgn update;
    DWORD regionLength=0;
    if(update.CreateRectRgn(0,0,0,0)&&GetUpdateRgn(&update,FALSE)==COMPLEXREGION){
        regionLength=::GetRegionData(reinterpret_cast<HRGN>(update.GetSafeHandle()),sizeof(regionBytes),data);
    }
    CPaintDC dc(this);
    CRect client;GetClientRect(client);
    CRect dirty;
    if(!owner||!dirty.IntersectRect(client,&dc.m_ps.rcPaint))return;
    const bool animated=!selection.empty()&&owner->tool!=Tool::Analysis;
    if(animated&&!selectionTimer)selectionTimer=SetTimer(74,130,nullptr);
    if(!animated&&selectionTimer){KillTimer(selectionTimer);selectionTimer=0;dashPhase=0;}
#ifdef MYPAINT_PAINT_DIAGNOSTICS
    auto& event=counters.samples[counters.paints++%counters.samples.size()];event={};
    event.clip=counters.lastClip=dirty;event.start=counters.lastStart=tick();
    event.width=client.Width();event.height=client.Height();event.document=documentEpoch;
    counters.lastComposed=counters.lastPresented=0;
#endif
    const bool fresh=frontEpoch!=documentEpoch||!front.Fits(client.Width(),client.Height());
    const auto* slices=reinterpret_cast<const RECT*>(data->Buffer);
    const bool complex=!fresh && regionLength>=sizeof(RGNDATAHEADER) && data->rdh.nCount<=96;
    try{
#ifdef MYPAINT_PAINT_DIAGNOSTICS
        if(injectFailure){injectFailure=false;throw std::runtime_error("injected paint failure");}
        if(!stage.Fits(client.Width(),client.Height()))++counters.allocations;
#endif
        if(!stage.Create(client.Width(),client.Height()))throw std::runtime_error("canvas allocation");
        if(complex){
            for(DWORD i=0;i<data->rdh.nCount;++i){
                CRect slice;if(slice.IntersectRect(dirty,slices+i))PaintRegion(slice);
            }
        }else PaintRegion(fresh?client:dirty);
#ifdef MYPAINT_PAINT_DIAGNOSTICS
        event.composed=counters.lastComposed=tick();++counters.completions;
        if(fresh||client==dirty)++counters.fullRenders;else ++counters.partialRenders;
#endif
        if(!::BitBlt(dc.GetSafeHdc(),dirty.left,dirty.top,dirty.Width(),dirty.Height(),stage.Handle(),dirty.left,dirty.top,SRCCOPY))
            throw std::runtime_error("canvas presentation");
        ::GdiFlush();
#ifdef MYPAINT_PAINT_DIAGNOSTICS
        ++counters.presents;event.presented=counters.lastPresented=tick();
#endif
        if(fresh)front.Swap(stage);
        else if(complex){
            for(DWORD i=0;i<data->rdh.nCount;++i){CRect slice;if(slice.IntersectRect(dirty,slices+i))front.CopyFrom(stage,slice);}
        }else front.CopyFrom(stage,dirty);
        frontEpoch=documentEpoch;
        retries=0;
        return;
    }catch(CException* e){e->Delete();}catch(const std::exception&){}
#ifdef MYPAINT_PAINT_DIAGNOSTICS
    event.failed=true;++counters.failures;++counters.fallbacks;
#endif
    Fallback(dc,dirty);
    if(!recoveryTimer&&retries<3){++retries;recoveryTimer=SetTimer(75,120,nullptr);}
}
void PaintCanvas::SelectionBorder(CDC& dc,const CRect& box) const{
    CRect clip;dc.GetClipBox(clip);
    const int unit=(std::max)(2,owner->Px(4));
    const int phase=int(dashPhase%unsigned(2*unit));
    auto edge=[&](bool h,int fixed,int lo,int hi){
        int startAt=(std::max)(lo,int(h?clip.left:clip.top)),stop=(std::min)(hi,int(h?clip.right:clip.bottom));
        if(fixed<(h?clip.top:clip.left)||fixed>=(h?clip.bottom:clip.right))return;
        for(int position=startAt;position<stop;){
            int rel=(position-lo+phase)%(2*unit),n=(std::min)(stop-position,unit-rel%unit);
            COLORREF color=rel<unit?RGB(38,48,49):RGB(247,250,246);
            if(h)dc.FillSolidRect(position,fixed,n,1,color);else dc.FillSolidRect(fixed,position,1,n,color);
            position+=n;
        }
    };
    edge(true,box.top,box.left,box.right);edge(true,box.bottom-1,box.left,box.right);
    edge(false,box.left,box.top,box.bottom);edge(false,box.right-1,box.top,box.bottom);
}

void PaintCanvas::Overlay(CDC& dc){
    dc.SetBkMode(TRANSPARENT);
    CPen dash(PS_DASH,1,RGB(25,120,112)),preview(PS_SOLID,1,PixelColor(color));
    SavedCanvasDC saved(dc.GetSafeHdc());
    auto pen=dc.SelectObject(&dash);
    auto brush=dc.SelectStockObject(NULL_BRUSH);
    if(owner->tool!=Tool::Analysis){
        for(int i=0;i<3;++i){
            auto g=Grip(i);dc.FillSolidRect(g,RGB(248,250,248));dc.Draw3dRect(g,RGB(116,130,124),RGB(116,130,124));
        }
        if(drag==Drag::ResizeCanvas)dc.Rectangle(Box(original));
    }
    if(keyboardCursor&&GetFocus()==this){
        auto p=ToView(keyPoint);
        dc.MoveTo(p.x-owner->Px(5),p.y);dc.LineTo(p.x+owner->Px(6),p.y);
        dc.MoveTo(p.x,p.y-owner->Px(5));dc.LineTo(p.x,p.y+owner->Px(6));
    }
    paint::Rect r=owner->tool==Tool::Analysis?roi:selection;
    if(drag==Drag::MoveSelection){
        CPoint shift=last-start;r.left+=shift.x;r.right+=shift.x;r.top+=shift.y;r.bottom+=shift.y;
    }
    if(!r.empty()){
        CRect box=Box(r);
        if(owner->tool==Tool::Analysis)dc.Rectangle(box);else SelectionBorder(dc,box);
        if(owner->tool==Tool::Analysis){
            for(int i=0;i<4;++i){
                int x=i&1?box.right:box.left,y=i&2?box.bottom:box.top;
                int h=owner->Px(3);
                dc.FillSolidRect(x-h,y-h,2*h+1,2*h+1,RGB(14,115,101));
            }
        }
    }
    const auto& poly=drag==Drag::Lasso?path:polygon;
    if(!poly.empty()&&owner->tool!=Tool::Analysis){
        CSize shift=drag==Drag::MoveSelection?last-start:CSize(0,0);
        dc.MoveTo(ToView(poly.front()+shift));
        for(auto p:poly)dc.LineTo(ToView(p+shift));
        if(drag!=Drag::Lasso)dc.LineTo(ToView(poly.front()+shift));
    }
    if(drag==Drag::Shape||curvePending||drag==Drag::Curve){
        dc.SelectObject(&preview);
        CPoint a=ToView(curvePending?curveStart:start),b=ToView(curvePending?curveEnd:last);
        CRect box(a,b);box.NormalizeRect();
        if(owner->tool==Tool::Line||owner->tool==Tool::Curve){
            CPoint ctrl=ToView(last);
            dc.MoveTo(a);
            if(curvePending){
                for(int i=1;i<=96;++i){
                    double t=i/96.0,s=1-t;
                    dc.LineTo(static_cast<int>(s*s*a.x+2*s*t*ctrl.x+t*t*b.x),static_cast<int>(s*s*a.y+2*s*t*ctrl.y+t*t*b.y));
                }
            }else dc.LineTo(b);
        }else if(owner->shapePreset){
            auto pts=extras::ShapePoints(owner->shapePreset,box);
            if(pts.size()>2) dc.Polygon(pts.data(),int(pts.size()));
        }else if(owner->tool==Tool::Ellipse)dc.Ellipse(box);
        else if(owner->tool==Tool::RoundRect)dc.RoundRect(box,{12,12});
        else dc.Rectangle(box);
    }
    if(!sketch.empty()){
        dc.MoveTo(ToView(sketch.front()));
        for(auto point:sketch)dc.LineTo(ToView(point));
        dc.LineTo(cursor);
    }
    dc.SelectObject(brush);dc.SelectObject(pen);
}
void PaintCanvas::Stamp(CPoint p){
    int width=owner->brushSize;
    int radius=width/2;
    auto& raster=owner->doc.layers[owner->doc.active].raster;
    bool brush=owner->tool==Tool::Brush;
    int type=brush?owner->brushType:-1;
    for(int v=0;v<width;++v)for(int u=0;u<width;++u){
        int x=p.x+u-radius,y=p.y+v-radius;
        if(x<0||y<0||x>=raster.width()||y>=raster.height())continue;
        double dx=(u+0.5)-width/2.0,dy=(v+0.5)-width/2.0;
        if(type==3&&std::abs(dx+dy)>width/4.0+0.25)continue;
        if(type!=1&&type!=6&&dx*dx+dy*dy>width*width/4.0)continue;
        if(type==2){noise=noise*1664525u+1013904223u;if((noise>>28)>3)continue;}
        unsigned grain=(static_cast<unsigned>(x)*2654435761u)^(static_cast<unsigned>(y)*2246822519u);
        grain^=grain>>13;
        unsigned strength=brush?owner->opacity:100;
        if(type==4)strength=strength*(72+((x+y/3)&3)*9)/100;
        if(type==5){if(grain%7==0)continue;strength=strength*(45+grain%51)/100;}
        if(type==6)strength=strength*63/100;
        if(type==7){if(grain%9==0)continue;strength=strength*(40+grain%45)/100;}
        if(type==8){double distance=std::sqrt(dx*dx+dy*dy)/(width*0.5);strength=static_cast<unsigned>(strength*(0.16+0.27*distance));}
        paint::Pixel ink=color;
        if(brush&&(strength<100||ink.a<255)){
            auto bg=strokeBase.get(x,y);
            unsigned a=(ink.a*strength+50)/100,total=a*255+bg.a*(255-a);
            if(!a)continue;
            auto mix=[&](unsigned s,unsigned d){return static_cast<std::uint8_t>((s*a*255+d*bg.a*(255-a)+total/2)/total);};
            ink={mix(ink.r,bg.r),mix(ink.g,bg.g),mix(ink.b,bg.b),static_cast<std::uint8_t>((total+127)/255)};
        }
        if(SamePixel(raster.get(x,y),ink))continue;
        raster.set(x,y,ink);owner->Changed();
    }
}
void PaintCanvas::Stroke(CPoint a,CPoint b){
    int dx=std::abs(b.x-a.x),sx=a.x<b.x?1:-1,dy=-std::abs(b.y-a.y),sy=a.y<b.y?1:-1,err=dx+dy;
    for(;;){
        Stamp(a);
        if(a==b)break;
        int e=2*err;
        if(e>=dy){err+=dy;a.x+=sx;}
        if(e<=dx){err+=dx;a.y+=sy;}
    }
}
void PaintCanvas::Fill(CPoint p){
    auto& r=owner->doc.layers[owner->doc.active].raster;
    auto target=r.get(p.x,p.y);
    if(SamePixel(target,color))return;
    std::vector<CPoint> todo{p};
    while(!todo.empty()){
        auto at=todo.back();todo.pop_back();
        int left=at.x,right=at.x;
        if(!SamePixel(r.get(left,at.y),target))continue;
        while(left>0&&SamePixel(r.get(left-1,at.y),target))--left;
        while(right+1<r.width()&&SamePixel(r.get(right+1,at.y),target))++right;
        bool above=false,below=false;
        for(int x=left;x<=right;++x){
            r.set(x,at.y,color);
            bool a=at.y>0&&SamePixel(r.get(x,at.y-1),target);
            bool b=at.y+1<r.height()&&SamePixel(r.get(x,at.y+1),target);
            if(a&&!above)todo.emplace_back(x,at.y-1);
            if(b&&!below)todo.emplace_back(x,at.y+1);
            above=a;below=b;
        }
    }
    owner->Changed();
}
void PaintCanvas::Shape(CPoint a,CPoint b,CPoint control,bool curve){
    if(curve){
        int steps=(std::min)(400000,(int)(std::hypot(double(a.x-control.x),double(a.y-control.y))+std::hypot(double(b.x-control.x),double(b.y-control.y)))+1);
        CPoint prev=a;
        for(int i=1;i<=steps;++i){
            double t=static_cast<double>(i)/steps,s=1-t;
            CPoint point(static_cast<int>(std::round(s*s*a.x+2*s*t*control.x+t*t*b.x)),static_cast<int>(std::round(s*s*a.y+2*s*t*control.y+t*t*b.y)));
            Stroke(prev,point);prev=point;
        }
        return;
    }
    if(owner->tool==Tool::Line){Stroke(a,b);return;}
    auto box=paint::inclusiveROI(a.x,a.y,b.x,b.y,owner->doc.width(),owner->doc.height());
    if(box.empty())return;
    auto& r=owner->doc.layers[owner->doc.active].raster;
    int width=box.width(),height=box.height(),edge=owner->brushSize;
    const auto second=owner->secondary;
    const auto first=color;
    auto polygonAt=[&](std::initializer_list<std::pair<double,double>> points){
        std::vector<CPoint> poly;
        for(auto point:points)poly.emplace_back(box.left+static_cast<int>((width-1)*point.first),box.top+static_cast<int>((height-1)*point.second));
        return poly;
    };
    std::vector<CPoint> poly;
    if(owner->shapePreset==extras::Polygon) poly=sketch;
    else if(owner->shapePreset) poly=extras::ShapePoints(owner->shapePreset,CRect(box.left,box.top,box.right,box.bottom));
    else switch(owner->tool){
    case Tool::Triangle:poly=polygonAt({{0.5,0},{1,1},{0,1}});break;
    case Tool::Diamond:poly=polygonAt({{0.5,0},{1,0.5},{0.5,1},{0,0.5}});break;
    case Tool::Arrow:poly=polygonAt({{0,0.28},{0.58,0.28},{0.58,0},{1,0.5},{0.58,1},{0.58,0.72},{0,0.72}});break;
    case Tool::Star:{
        for(int i=0;i<10;++i){
            double ang=-1.57079632679+i*0.628318530718,radius=i%2?0.21:0.5;
            poly.emplace_back(box.left+static_cast<int>((width-1)*(0.5+radius*std::cos(ang))),box.top+static_cast<int>((height-1)*(0.5+radius*std::sin(ang))));
        }break;}
    default:break;
    }
    if(!poly.empty()&&!owner->shapeFill){
        for(size_t i=0;i<poly.size();++i)Stroke(poly[i],poly[(i+1)%poly.size()]);
        return;
    }
    auto inside=[&](int x,int y,int inset){
        double w=width-2.0*inset,h=height-2.0*inset;
        double dx=x-box.left+0.5-inset,dy=y-box.top+0.5-inset;
        if(w<=0||h<=0||dx<0||dy<0||dx>w||dy>h)return false;
        if(owner->tool==Tool::Ellipse){double u=2*dx/w-1,v=2*dy/h-1;return u*u+v*v<=1;}
        if(owner->tool==Tool::RoundRect){
            double rr=(std::min)(w,h)/5;
            double u=(std::max)(0.0,(std::max)(rr-dx,dx-(w-rr)));
            double v=(std::max)(0.0,(std::max)(rr-dy,dy-(h-rr)));
            return u*u+v*v<=rr*rr;
        }
        return true;
    };
    for(int y=box.top;y<box.bottom;++y)for(int x=box.left;x<box.right;++x){
        bool outer=poly.empty()?inside(x,y,0):InPolygon(poly,x,y);
        if(!outer)continue;
        bool boundary=poly.empty()&&owner->outline&&!inside(x,y,edge);
        if(!boundary&&!owner->shapeFill)continue;
        paint::Pixel value=boundary?first:second;
        if(!SamePixel(r.get(x,y),value)){r.set(x,y,value);owner->Changed();}
    }
    if(owner->outline&&!poly.empty())for(size_t i=0;i<poly.size();++i)Stroke(poly[i],poly[(i+1)%poly.size()]);
}
bool PaintCanvas::Selected(int x,int y) const {return Contains(selection,{x,y})&&(polygon.empty()||InPolygon(polygon,x,y));}
void PaintCanvas::DamageBox(CRect box,bool outlineOnly){
    box.NormalizeRect();
    const int pad=owner->Px(5)+1;
    box.InflateRect(pad,pad);
    if(!outlineOnly||box.Width()<=4*pad||box.Height()<=4*pad){InvalidateRect(box,FALSE);return;}
    InvalidateRect(CRect(box.left,box.top,box.right,box.top+2*pad+1),FALSE);
    InvalidateRect(CRect(box.left,box.bottom-2*pad-1,box.right,box.bottom),FALSE);
    InvalidateRect(CRect(box.left,box.top,box.left+2*pad+1,box.bottom),FALSE);
    InvalidateRect(CRect(box.right-2*pad-1,box.top,box.right,box.bottom),FALSE);
}
void PaintCanvas::DamageOverlay(){
    if(drag==Drag::ResizeCanvas){DamageBox(Box(original),true);return;}
    if(drag==Drag::Shape||curvePending||drag==Drag::Curve){
        CRect shape(ToView(curvePending?curveStart:start),ToView(curvePending?curveEnd:last));
        shape.NormalizeRect();
        if(curvePending){auto p=ToView(last);shape.left=(std::min)(shape.left,p.x);shape.top=(std::min)(shape.top,p.y);
            shape.right=(std::max)(shape.right,p.x);shape.bottom=(std::max)(shape.bottom,p.y);}
        const int stroke=int(std::ceil((owner->brushSize+1)*Scale()));shape.InflateRect(stroke,stroke);
        DamageBox(shape,false);return;
    }
    if(!sketch.empty())DamageBox(CRect(ToView(sketch.back()),cursor),false);
    if(drag==Drag::Lasso){if(!path.empty())DamageBox(CRect(ToView(path.back()),cursor),false);return;}
    auto selected=owner->tool==Tool::Analysis?roi:selection;
    if(selected.empty())return;
    if(drag==Drag::MoveSelection){CSize delta=last-start;selected.left+=delta.cx;selected.right+=delta.cx;selected.top+=delta.cy;selected.bottom+=delta.cy;}
    DamageBox(Box(selected),polygon.empty()||owner->tool==Tool::Analysis);
}
void PaintCanvas::ClearSelection(){if(!selection.empty())DamageBox(Box(selection),polygon.empty());selection={};polygon.clear();owner->UpdateStatus();}
void PaintCanvas::SelectAll(){
    Cancel();
    selection={0,0,owner->doc.width(),owner->doc.height()};
    DamageOverlay();owner->UpdateStatus();
}
void PaintCanvas::MoveSelection(CPoint delta){
    if(!delta.x&&!delta.y)return;
    auto& r=owner->doc.layers[owner->doc.active].raster;
    auto src=r;
    for(int y=selection.top;y<selection.bottom;++y)for(int x=selection.left;x<selection.right;++x){
        if(Selected(x,y))r.set(x,y,{0,0,0,0});
    }
    for(int y=selection.top;y<selection.bottom;++y)for(int x=selection.left;x<selection.right;++x){
        if(!Selected(x,y))continue;
        auto p=src.get(x,y);
        if(owner->transparentSelect&&(!p.a||SamePixel(p,owner->secondary)))continue;
        r.set(x+delta.x,y+delta.y,p);
    }
    for(auto& p:polygon)p+=delta;
    selection=paint::inclusiveROI(selection.left+delta.x,selection.top+delta.y,selection.right-1+delta.x,selection.bottom-1+delta.y,r.width(),r.height());
    if(selection.empty())polygon.clear();
    owner->Changed();
}
void PaintCanvas::Down(CPoint client,bool secondary){
    FinishText(true);
    SetFocus();
    if(drag!=Drag::None)return;
    if(BeginScroll(client))return;
    if(!viewport.PtInRect(client))return;
    start=last=ToImage(client);cursor=client;
    const int w=owner->doc.width(),h=owner->doc.height();
    color=secondary?owner->secondary:owner->primary;
    if(owner->tool!=Tool::Analysis){
        for(int i=0;i<3;++i)if(Grip(i).PtInRect(client)){
            handle=i;drag=Drag::ResizeCanvas;original={0,0,w,h};SetCapture();return;
        }
    }
    if(owner->shapePreset==extras::Polygon){
        if(!owner->doc.layers[owner->doc.active].visible)return;
        if(secondary){FinishPolygon();return;}
        if(Contains({0,0,w,h},start) && (sketch.empty()||sketch.back()!=start))sketch.push_back(start);
        DamageOverlay();return;
    }
    if(owner->tool==Tool::Analysis){
        original=roi;
        if(!roi.empty()){
            CRect box=Box(roi);
            for(int i=0;i<4;++i){
                int x=i&1?box.right:box.left,y=i&2?box.bottom:box.top;
                if(std::abs(x-client.x)<=owner->Px(4)&&std::abs(y-client.y)<=owner->Px(4)){
                    handle=i;drag=Drag::ResizeRoi;break;
                }
            }
        }
        if(drag==Drag::None)drag=Contains(roi,start)?Drag::MoveRoi:Drag::Roi;
    }else if(!Contains({0,0,w,h},start))return;
    else if(owner->tool==Tool::Select||owner->tool==Tool::Lasso){
        if(Selected(start.x,start.y)){drag=Drag::MoveSelection;owner->BeginEdit();}
        else{
            DamageOverlay();
            original=selection;previousPolygon=std::move(polygon);selection={};
            drag=owner->tool==Tool::Lasso?Drag::Lasso:Drag::Select;path.clear();
        }
    }else if(owner->tool==Tool::Pick){
        auto picked=owner->doc.composite(start.x,start.y);
        (secondary?owner->secondary:owner->primary)=picked;owner->Refresh(false);return;
    }else if(owner->tool==Tool::Zoom){ZoomAt(zoom*(secondary?0.8:1.25),client);return;}
    else if(!owner->doc.layers[owner->doc.active].visible){
        owner->SetStatus(L"숨겨진 레이어입니다. 레이어를 표시한 뒤 편집하세요.");return;
    }else if(owner->tool==Tool::Text){StartText(start,color);return;}
    else if(owner->tool==Tool::Fill){owner->BeginEdit();Fill(start);owner->EndEdit();return;}
    else if(owner->tool==Tool::Pencil||owner->tool==Tool::Brush||owner->tool==Tool::Eraser){
        owner->BeginEdit();drag=Drag::Stroke;strokeDamage.SetRectEmpty();
        if(owner->tool==Tool::Brush)strokeBase=owner->doc.layers[owner->doc.active].raster;
        if(owner->tool==Tool::Eraser)color={0,0,0,0};
        Stamp(start);
    }else drag=curvePending?Drag::Curve:Drag::Shape;
    SetCapture();
    UpdateDrag(client);
}
void PaintCanvas::UpdateDrag(CPoint client){
    if(drag==Drag::HThumb||drag==Drag::VThumb){
        bool h=drag==Drag::HThumb;auto thumb=Thumb(h);
        int travel=h?horizontalBar.Width()-thumb.Width()-2:verticalBar.Height()-thumb.Height()-2;
        if(travel>0){
            if(h)offset.x=originalOffset.x+MulDiv(client.x-panStart.x,scrollLimit.x,travel);
            else offset.y=originalOffset.y+MulDiv(client.y-panStart.y,scrollLimit.y,travel);
            Arrange();
        }
        return;
    }
    bool preview=drag!=Drag::None&&drag!=Drag::Stroke&&drag!=Drag::Pan;
    preview=preview||curvePending||!sketch.empty();
    if(preview)DamageOverlay();
    CPoint p=ToImage(client);cursor=client;
    int w=owner->doc.width(),h=owner->doc.height();
    if(drag==Drag::Pan){offset=originalOffset+panStart-client;Reflow();return;}
    if(drag==Drag::ResizeCanvas){
        if(handle!=1)original.right=Bounded(w+p.x-start.x,1,65535);
        if(handle!=0)original.bottom=Bounded(h+p.y-start.y,1,65535);
        CString s;s.Format(L"캔버스 크기   %d × %d px",original.right,original.bottom);owner->SetStatus(s);DamageOverlay();return;
    }
    if(drag==Drag::Roi||drag==Drag::Select){
        auto rect=paint::inclusiveROI(start.x,start.y,p.x,p.y,w,h);
        if(drag==Drag::Roi)roi=rect;else selection=rect;
    }else if(drag==Drag::MoveRoi){
        int dx=Bounded(p.x-start.x,-original.left,w-original.right),dy=Bounded(p.y-start.y,-original.top,h-original.bottom);
        roi={original.left+dx,original.top+dy,original.right+dx,original.bottom+dy};
    }else if(drag==Drag::ResizeRoi){
        auto anchor=Corner(original,3-handle),moving=Corner(original,handle)+(p-start);
        roi=paint::inclusiveROI(anchor.x,anchor.y,moving.x,moving.y,w,h);
    }else if(drag==Drag::Lasso){
        p.x=Bounded(p.x,0,w-1);p.y=Bounded(p.y,0,h-1);
        if(!path.empty())DamageBox(CRect(ToView(path.back()),ToView(p)),false);
        if(path.empty()||path.back()!=p)path.push_back(p);
    }else if(drag==Drag::Stroke){
        p.x=Bounded(p.x,-32,w+32);p.y=Bounded(p.y,-32,h+32);
        Stroke(last,p);
        CRect dirty(ToView(last),ToView(p));dirty.NormalizeRect();
        int padding=static_cast<int>(std::ceil((owner->brushSize+1)*Scale()))+2;
        dirty.InflateRect(padding,padding);InvalidateRect(dirty,FALSE);
        strokeDamage.UnionRect(strokeDamage,dirty);
        last=p;return;
    }
    if(owner->tool==Tool::Analysis&&drag!=Drag::None)owner->UpdateROI(false);
    if(drag==Drag::Select||drag==Drag::Roi||drag==Drag::ResizeRoi||drag==Drag::MoveRoi)owner->UpdateStatus();
    last=p;
    if(preview)DamageOverlay();
}
void PaintCanvas::Up(CPoint client){
    if(drag==Drag::None)return;
    UpdateDrag(client);
    if(drag==Drag::MoveSelection)DamageBox(Box(selection),false);
    if(drag!=Drag::Stroke&&drag!=Drag::Pan&&drag!=Drag::HThumb&&drag!=Drag::VThumb)DamageOverlay();
    Drag completed=drag;drag=Drag::None;
    if(::GetCapture()==m_hWnd)ReleaseCapture();
    LocalCanvasDamage bounded(boundedPaint);
    if(completed==Drag::Stroke){strokeBase={};owner->EndEdit();}
    else if(completed==Drag::ResizeCanvas)owner->ResizeCanvas(original.right,original.bottom);
    else if(completed==Drag::MoveSelection){MoveSelection(last-start);owner->EndEdit();if(!selection.empty())DamageBox(Box(selection),false);}
    else if(completed==Drag::Shape&&owner->tool==Tool::Curve){
        curveStart=start;curveEnd=last;curvePending=true;
        owner->SetStatus(L"곡선이 지나갈 방향을 클릭하거나 드래그하세요.");
    }else if(completed==Drag::Shape||completed==Drag::Curve){
        owner->BeginEdit();
        if(completed==Drag::Curve){Shape(curveStart,curveEnd,last,true);curvePending=false;}
        else Shape(start,last,last,false);
        owner->EndEdit();
    }else if(completed==Drag::Lasso&&!path.empty()){
        int x0=path[0].x,y0=path[0].y,x1=x0,y1=y0;
        for(auto point:path){x0=(std::min)(x0,(int)point.x);x1=(std::max)(x1,(int)point.x);y0=(std::min)(y0,(int)point.y);y1=(std::max)(y1,(int)point.y);}
        if(path.size()>=3){selection=paint::inclusiveROI(x0,y0,x1,y1,owner->doc.width(),owner->doc.height());polygon=std::move(path);}
    }else if(completed==Drag::Roi||completed==Drag::ResizeRoi||completed==Drag::MoveRoi)owner->UpdateROI(true);
    previousPolygon.clear();
    if(completed==Drag::Lasso)owner->UpdateStatus();
    if(completed!=Drag::Stroke&&completed!=Drag::Pan&&completed!=Drag::HThumb&&completed!=Drag::VThumb)DamageOverlay();
}
void PaintCanvas::Cancel(bool clear){
    FinishText(false);
    DamageOverlay();
    if(!sketch.empty()||drag==Drag::Lasso)Invalidate(FALSE);
    sketch.clear();
    auto old=drag;drag=Drag::None;curvePending=false;keyboardDown=false;strokeBase={};
    if(::GetCapture()==m_hWnd)ReleaseCapture();
    if(old==Drag::Stroke){InvalidateRect(strokeDamage,FALSE);LocalCanvasDamage bounded(boundedPaint);owner->EndEdit(false);}
    else owner->EndEdit(false);
    if(clear){roi={};selection={};polygon.clear();}
    else if(old==Drag::Roi||old==Drag::ResizeRoi||old==Drag::MoveRoi)roi=original;
    else if(old==Drag::Select||old==Drag::Lasso){selection=original;polygon=std::move(previousPolygon);}
    previousPolygon.clear();path.clear();owner->UpdateROI(true);owner->UpdateStatus();DamageOverlay();
}
void PaintCanvas::OnLButtonDown(UINT,CPoint p){Down(p,false);}
void PaintCanvas::OnLButtonUp(UINT,CPoint p){Up(p);}
void PaintCanvas::OnRButtonDown(UINT,CPoint p){Down(p,true);}
void PaintCanvas::OnRButtonUp(UINT,CPoint p){Up(p);}
void PaintCanvas::OnMButtonDown(UINT,CPoint p){
    if(drag!=Drag::None)return;
    SetFocus();drag=Drag::Pan;panStart=p;originalOffset=offset;SetCapture();
}
void PaintCanvas::OnMButtonUp(UINT,CPoint p){if(drag==Drag::Pan)Up(p);}
void PaintCanvas::OnMouseMove(UINT,CPoint p){
    if(!trackingMouse){
        TRACKMOUSEEVENT request{sizeof(request),TME_LEAVE,m_hWnd,0};
        trackingMouse=TrackMouseEvent(&request)!=FALSE;
    }
    UpdateDrag(p);
    if(!sketch.empty())return;
    if(drag==Drag::None&&!curvePending){
        CPoint at=ToImage(p);CString label;
        if(viewport.PtInRect(p)&&Contains({0,0,owner->doc.width(),owner->doc.height()},at)){
            if(owner->tool==Tool::Analysis)label.Format(L"X %d   Y %d     Esc  해제",at.x,at.y);
            else label.Format(L"X %d   Y %d",at.x,at.y);
        }
        owner->SetStatus(label);
    }
}
void PaintCanvas::OnCaptureChanged(CWnd* next){if(drag!=Drag::None)Cancel(false);CWnd::OnCaptureChanged(next);}
BOOL PaintCanvas::OnSetCursor(CWnd*,UINT hit,UINT){
    if(hit!=HTCLIENT)return FALSE;
    CPoint p;GetCursorPos(&p);ScreenToClient(&p);
    if(!viewport.PtInRect(p)){::SetCursor(::LoadCursor(nullptr,IDC_ARROW));return TRUE;}
    if(owner->tool!=Tool::Analysis){
        const LPCTSTR cursors[]={IDC_SIZEWE,IDC_SIZENS,IDC_SIZENWSE};
        for(int i=0;i<3;++i)if(Grip(i).PtInRect(p)){::SetCursor(::LoadCursor(nullptr,cursors[i]));return TRUE;}
    }
    ::SetCursor(::LoadCursor(nullptr,owner->tool==Tool::Text?IDC_IBEAM:IDC_CROSS));return TRUE;
}
CRect PaintCanvas::Grip(int i) const{
    auto b=Box({0,0,owner->doc.width(),owner->doc.height()});int h=owner->Px(4);
    int x=i==1?b.CenterPoint().x:b.right+h+1,y=i==0?b.CenterPoint().y:b.bottom+h+1;
    return CRect(x-h,y-h,x+h+1,y+h+1);
}
bool PaintCanvas::HandleKey(UINT message,WPARAM key,LPARAM flags){
    if(key!=VK_LEFT&&key!=VK_RIGHT&&key!=VK_UP&&key!=VK_DOWN&&key!=VK_SPACE)return false;
    if(message==WM_KEYUP){
        if(key==VK_SPACE&&keyboardDown){keyboardDown=false;Up(ToView(keyPoint));}
        return true;
    }
    if(message!=WM_KEYDOWN)return false;
    if(!keyboardCursor){keyboardCursor=true;keyPoint=ToImage(cursor);keyPoint.x=Bounded(keyPoint.x,0,owner->doc.width()-1);keyPoint.y=Bounded(keyPoint.y,0,owner->doc.height()-1);}
    if(key==VK_SPACE){
        if(!(flags&(1L<<30))&&!keyboardDown){keyboardDown=true;Down(ToView(keyPoint),false);}return true;
    }
    int step=(GetKeyState(VK_SHIFT)&0x8000)?10:1;
    keyPoint.x=Bounded(keyPoint.x+(key==VK_LEFT?-step:key==VK_RIGHT?step:0),0,owner->doc.width()-1);
    keyPoint.y=Bounded(keyPoint.y+(key==VK_UP?-step:key==VK_DOWN?step:0),0,owner->doc.height()-1);
    CPoint p=ToView(keyPoint);CRect box;GetClientRect(box);
    if(p.x<0||p.x>=box.Width()||p.y<0||p.y>=box.Height()){offset+=p-box.CenterPoint();Reflow();p=ToView(keyPoint);}
    if(keyboardDown)UpdateDrag(p);
    CString s;s.Format(L"X %d   Y %d     Space  도구 사용",keyPoint.x,keyPoint.y);owner->SetStatus(s);
    Invalidate(FALSE);return true;
}
LRESULT PaintCanvas::WindowProc(UINT msg,WPARAM w,LPARAM l){
    try{
        if(msg==WM_TIMER&&w==74&&selectionTimer){
            if(!selection.empty()&&owner->tool!=Tool::Analysis&&IsWindowVisible()){
                ++dashPhase;
                auto box=selection;
                if(drag==Drag::MoveSelection){CSize d=last-start;box.left+=d.cx;box.right+=d.cx;box.top+=d.cy;box.bottom+=d.cy;}
                DamageBox(Box(box),true);
            }
            return 0;
        }
        if(msg==WM_TIMER&&w==75&&recoveryTimer){KillTimer(recoveryTimer);recoveryTimer=0;if(retries)Invalidate(FALSE);return 0;}
        if(msg==WM_DESTROY){
            if(selectionTimer){KillTimer(selectionTimer);selectionTimer=0;}
            if(recoveryTimer){KillTimer(recoveryTimer);recoveryTimer=0;}
        }
        if(msg==WM_MOUSELEAVE){trackingMouse=false;if(owner&&drag==Drag::None)owner->SetStatus(L"");return 0;}
        if(msg==WM_LBUTTONDBLCLK && owner && owner->shapePreset==extras::Polygon) {FinishPolygon();return 0;}
        return CWnd::WindowProc(msg,w,l);
    }
    catch(CMemoryException* e){e->Delete();}
    catch(const std::exception&){}
    if(msg!=WM_PAINT&&owner){Cancel(false);owner->ReportFailure();}
    return 0;
}
void PaintCanvas::StartText(CPoint point,paint::Pixel ink){
    CRect area;GetClientRect(area);auto at=ToView(point);
    int width=Bounded(area.right-at.x,owner->Px(72),owner->Px(360));
    int height=(std::min)(owner->Px(140),(std::max)(owner->Px(40),static_cast<int>(area.bottom-at.y)));
    CRect box(at.x,at.y,at.x+width,at.y+height);
    if(!inlineText.Create(WS_CHILD|WS_VISIBLE|WS_BORDER|WS_VSCROLL|ES_MULTILINE|ES_WANTRETURN|ES_AUTOVSCROLL,box,this,1191))return;
    LOGFONT font=owner->textFont;font.lfHeight=static_cast<LONG>(std::round(font.lfHeight*Scale()));
    inlineFont.CreateFontIndirect(&font);inlineText.SetFont(&inlineFont);inlineText.SetLimitText(32767);
    inlineText.SetWindowText(L"");
    CRect format;inlineText.GetRect(&format);
    textWidth=(std::max)(1,static_cast<int>(format.Width()/Scale()));
    textAt=point;textColor=ink;inlineText.SetFocus();
    owner->SetStatus(L"텍스트 입력   ·   Ctrl+Enter 적용   ·   Esc 취소");
}
void PaintCanvas::FinishText(bool apply){
    if(!EditingText())return;
    CString text;
    if(apply)inlineText.GetWindowText(text);
    inlineText.DestroyWindow();inlineFont.DeleteObject();
    if(apply&&!text.IsEmpty())owner->PutText(textAt,textColor,text,textWidth);
    owner->SetStatus(L"");Invalidate(FALSE);
}
bool PaintCanvas::FinishPolygon(){
    if(sketch.size()<3)return false;
    CPoint a=sketch.front(),b=a;
    for(auto p:sketch){a.x=(std::min)(a.x,p.x);a.y=(std::min)(a.y,p.y);b.x=(std::max)(b.x,p.x);b.y=(std::max)(b.y,p.y);}
    color=owner->primary;
    owner->BeginEdit();Shape(a,b,b,false);sketch.clear();owner->EndEdit();Invalidate(FALSE);return true;
}
