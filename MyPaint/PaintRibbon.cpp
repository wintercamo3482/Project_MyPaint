#include "pch.h"
#include "MyPaintDlg.h"
#include <climits>
#include <list>

namespace {
// IDs for popup launchers. Entries inside each popup retain their document command IDs.
enum Launcher : UINT { FileMenu=6200, EditMenu, ViewMenu, SettingsMenu, MoreMenu,
    SelectionMenu, ImageMenu, ToolsMenu, BrushMenu, ShapesMenu, ColorsMenu, LayersMenu };
constexpr UINT SecondaryPalette=6300;
constexpr UINT gallery[]={CmdLine,CmdCurve,CmdRect,CmdEllipse,CmdRoundRect,
    CmdTriangle,CmdDiamond,CmdArrow,CmdStar,extras::Heart};
constexpr UINT toolsInGroup[]={CmdPencil,CmdFill,CmdText,CmdEraser,CmdPick,CmdMagnify};
struct Spec {UINT id; const wchar_t* name; const wchar_t* tip;};
const Spec controls[]={
    {FileMenu,L"파일",L"파일 (Alt+F)"},{EditMenu,L"편집",L"편집 (Alt+E)"},{ViewMenu,L"보기",L"보기 (Alt+V)"},
    {CmdSave,L"저장",L"저장 (Ctrl+S)"},{CmdUndo,L"실행 취소",L"실행 취소 (Ctrl+Z)"},{CmdRedo,L"다시 실행",L"다시 실행 (Ctrl+Y)"},
    {MoreMenu,L"모든 명령",L"모든 명령"},{SettingsMenu,L"설정",L"설정 · 테마"},
    {CmdSelect,L"사각 선택",L"사각형 영역 선택 및 이동"},{SelectionMenu,L"선택 옵션",L"선택 도구와 옵션"},
    {CmdCrop,L"자르기",L"선택 영역 자르기"},{CmdResize,L"크기 조정",L"크기 조정 (Ctrl+W)"},{CmdRotateRight,L"회전",L"오른쪽으로 90° 회전"},{ImageMenu,L"이미지 명령",L"회전, 뒤집기, 크기와 이미지 속성"},
    {CmdPencil,L"연필",L"연필"},{CmdFill,L"채우기",L"색으로 채우기"},{CmdText,L"텍스트",L"텍스트 (한글 입력)"},
    {CmdEraser,L"지우개",L"지우개"},{CmdPick,L"스포이트",L"캔버스에서 색 추출"},{CmdMagnify,L"돋보기",L"돋보기"},
    {ToolsMenu,L"도구 목록",L"모든 도구 및 글꼴"},
    {CmdBrush,L"브러시",L"현재 브러시로 칠하기"},{BrushMenu,L"브러시 옵션",L"브러시 종류, 굵기 및 불투명도"},
    {CmdLine,L"선",L"선"},{CmdCurve,L"곡선",L"곡선"},{CmdRect,L"사각형",L"사각형"},{CmdEllipse,L"타원",L"타원"},{CmdRoundRect,L"둥근 사각형",L"둥근 사각형"},
    {CmdTriangle,L"삼각형",L"삼각형"},{CmdDiamond,L"마름모",L"마름모"},{CmdArrow,L"화살표",L"오른쪽 화살표"},
    {CmdStar,L"별",L"별"},{extras::Heart,L"하트",L"하트"},{ShapesMenu,L"도형 목록",L"모든 도형, 윤곽선 및 채우기"},
    {CmdColor1,L"기본색 편집",L"기본색 편집"},{CmdColor2,L"보조색 편집",L"보조색 편집"},
    {ColorsMenu,L"색 옵션",L"색 편집 및 기본색과 보조색 교환"},
    {CmdLayers,L"레이어",L"레이어 패널 열기/닫기"},{LayersMenu,L"레이어 명령",L"레이어 추가, 병합 및 표시"},
    {CmdAnalysis,L"Custom Analysis",L"Custom Analysis"}
};
struct ThemeColors{
    COLORREF surface,bar,fg,muted,rule,hover,pressed,selected,accent,disabled;
};
ThemeColors Colors(bool dark){
    if(dark)return {RGB(34,40,45),RGB(29,34,39),RGB(230,237,240),RGB(169,184,190),RGB(66,77,83),
        RGB(52,64,71),RGB(60,83,90),RGB(42,72,74),RGB(105,213,197),RGB(113,126,132)};
    return {RGB(249,250,249),RGB(242,245,244),RGB(40,53,61),RGB(81,102,108),RGB(205,214,213),
        RGB(226,236,233),RGB(198,220,214),RGB(212,237,228),RGB(13,108,89),RGB(145,154,156)};
}
bool IsMenu(UINT id){return id>=FileMenu&&id<=LayersMenu;}
bool IsTop(UINT id){return (id>=FileMenu&&id<=MoreMenu)||id==CmdSave||id==CmdUndo||id==CmdRedo;}
bool IsChip(UINT id){return id>=CmdPalette&&id<=CmdPaletteEnd;}
class RibbonButton final:public CButton{
    bool hot=false;
    LRESULT WindowProc(UINT msg,WPARAM w,LPARAM l)override{
        if(msg==WM_WINDOWPOSCHANGING){
            // The owner draws the entire tile at its new size and position.
            reinterpret_cast<WINDOWPOS*>(l)->flags|=SWP_NOCOPYBITS;
        }else if(msg==WM_MOUSEMOVE&&!hot){
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,m_hWnd,0};
            if(TrackMouseEvent(&track)){hot=true;Invalidate(FALSE);}
        }else if(msg==WM_MOUSELEAVE){hot=false;Invalidate(FALSE);}
        else if(msg==WM_RBUTTONUP&&IsChip(GetDlgCtrlID())){
            GetParent()->SendMessage(WM_COMMAND,SecondaryPalette+GetDlgCtrlID()-CmdPalette);return 0;
        }
        return CButton::WindowProc(msg,w,l);
    }
};
struct PopupItem{CString label,shortcut;bool submenu=false,separator=false;};

// All strokes are specified in a 20-DIP icon box, including previews used by the shape tools.
class Glyph{
    CDC& dc;
    CPoint center;
    int radius;
    CPoint p(int x,int y)const{return {center.x+MulDiv(x,radius,10),center.y+MulDiv(y,radius,10)};}
    void path(std::initializer_list<CPoint> vertices,bool closed=false){
        std::vector<POINT> screen;for(const auto& v:vertices)screen.push_back(p(v.x,v.y));
        if(closed)dc.Polygon(screen.data(),int(screen.size()));else dc.Polyline(screen.data(),int(screen.size()));
    }
    void rect(int x,int y,int r,int b){dc.Rectangle(CRect(p(x,y),p(r,b)));}
    void oval(int x,int y,int r,int b){dc.Ellipse(CRect(p(x,y),p(r,b)));}
    void bez(CPoint a,CPoint b,CPoint c,CPoint d){
        POINT points[]={p(a.x,a.y),p(b.x,b.y),p(c.x,c.y),p(d.x,d.y)};dc.PolyBezier(points,4);
    }
public:
    Glyph(CDC& dc,CPoint at,int size):dc(dc),center(at),radius(size){}
    void draw(UINT id){
        switch(id){
        case CmdSave:path({{-8,-8},{5,-8},{8,-5},{8,8},{-8,8}},true);rect(-5,-8,3,-2);rect(-4,2,5,8);break;
        case CmdUndo:case CmdRedo:{int s=id==CmdUndo?1:-1;path({{s*-3,-8},{s*-8,-3},{s*-3,2}});bez({s*-8,-3},{s*10,-5},{s*11,3},{s*6,8});break;}
        case MoreMenu:oval(-9,-1,-6,2);oval(-1,-1,2,2);oval(6,-1,9,2);break;
        case SettingsMenu:
            path({{-3,-8},{-3,-10},{3,-10},{3,-8},{6,-6},{8,-6},{10,-2},{8,0},{8,3},{9,5},{6,8},{4,7},{1,9},{-2,9},{-4,7},{-7,8},{-10,4},{-8,2},{-8,-2},{-9,-5},{-6,-8}},true);oval(-3,-3,4,4);break;
        case CmdSelect:
            path({{-8,-2},{-8,-7},{-3,-7}});path({{2,-7},{8,-7},{8,-3}});
            path({{8,1},{8,7},{3,7}});path({{-2,7},{-8,7},{-8,3}});break;
        case CmdCrop:path({{-9,-5},{5,-5},{5,9}});path({{-5,-9},{-5,5},{9,5}});break;
        case CmdResize:rect(-8,-5,6,8);path({{0,1},{8,-7},{3,-7}});path({{8,-7},{8,-2}});break;
        case CmdRotateRight:bez({-8,3},{-8,-8},{5,-10},{8,-1});path({{3,-2},{8,1},{9,-4}});path({{-5,6},{0,8},{5,6}});break;
        case CmdPencil:path({{-8,8},{-7,3},{4,-8},{8,-4},{-3,7}},true);path({{2,-6},{6,-2}});break;
        case CmdBrush:case BrushMenu:
            path({{-1,0},{5,-9},{8,-8},{4,2}},true);bez({-1,1},{-8,0},{-4,7},{-9,8});bez({-9,8},{-3,10},{4,8},{4,2});break;
        case CmdEraser:path({{-9,2},{1,-8},{8,-1},{0,7},{-4,7}},true);path({{-5,-1},{3,6}});path({{0,7},{9,7}});break;
        case CmdFill:path({{-8,1},{-1,-6},{6,1},{-1,8}},true);path({{-4,-9},{3,-2}});path({{-7,2},{4,2}});oval(6,4,10,8);break;
        case CmdPick:path({{-7,7},{-6,3},{3,-6},{6,-3},{-3,6}},true);path({{1,-7},{7,-1}});path({{4,-6},{7,-9},{9,-7},{6,-4}});break;
        case CmdMagnify:oval(-8,-8,4,4);path({{2,2},{8,8}});break;
        case CmdText:path({{-8,-4},{-8,-7},{8,-7},{8,-4}});path({{0,-7},{0,8}});path({{-4,8},{4,8}});break;
        case CmdLine:path({{-8,7},{8,-7}});break;
        case CmdCurve:bez({-8,6},{1,8},{-2,-10},{8,-6});break;
        case CmdRect:rect(-8,-6,9,7);break;
        case CmdRoundRect:dc.RoundRect(CRect(p(-8,-6),p(9,7)),{radius/2,radius/2});break;
        case CmdEllipse:oval(-8,-6,9,7);break;
        case CmdTriangle:path({{0,-8},{9,7},{-9,7}},true);break;
        case CmdDiamond:path({{0,-8},{8,0},{0,8},{-8,0}},true);break;
        case CmdArrow:path({{-9,-3},{1,-3},{1,-7},{9,0},{1,7},{1,3},{-9,3}},true);break;
        case CmdStar:path({{0,-9},{2,-3},{8,-3},{3,1},{5,8},{0,4},{-5,8},{-3,1},{-8,-3},{-2,-3}},true);break;
        case extras::Heart:{auto pts=extras::ShapePoints(id,CRect(p(-8,-7),p(9,8)));dc.Polygon(pts.data(),int(pts.size()));break;}
        case CmdLayers:case LayersMenu:path({{-9,-3},{0,-8},{9,-3},{0,2}},true);path({{-9,1},{0,6},{9,1}});path({{-9,5},{0,10},{9,5}});break;
        case CmdAnalysis:
            path({{-9,-7},{-9,8},{9,8}});path({{-5,5},{-5,0},{-2,0},{-2,5}});path({{0,5},{0,-8},{3,-8},{3,5}});path({{5,5},{5,-3},{8,-3},{8,5}});break;
        case ColorsMenu:oval(-8,-8,8,8);path({{-4,4},{3,-3}});oval(1,-5,5,-1);break;
        case ShapesMenu:rect(-8,-6,2,5);oval(-1,-1,9,8);break;
        case ImageMenu:rect(-9,-7,9,7);path({{-7,5},{-2,0},{1,2},{5,-2},{8,2}});break;
        case ToolsMenu:path({{-8,7},{4,-7},{7,-4},{-5,8}},true);break;
        default:break;
        }
    }
};
}

void CMyPaintDlg::CreateRibbon(){
    auto add=[&](UINT id,const wchar_t* name,const CString& help){
        Button b{std::make_unique<RibbonButton>(),id,name};
        auto cid=id==CmdAnalysis?UINT(AnalysisButtonId):id;
        b.ctrl->Create(name,BS_OWNERDRAW|BS_NOTIFY|WS_CHILD|WS_TABSTOP,{0,0,1,1},this,cid);
        tips.AddTool(b.ctrl.get(),help);buttons.push_back(std::move(b));
    };
    for(auto& s:controls)add(s.id,s.name,s.tip);
    for(int i=0;i<20;++i){
        CString help;help.Format(L"%s · 클릭: 기본색 / 오른쪽 클릭 또는 Shift+Space: 보조색",Palette()[i].name);
        add(CmdPalette+i,Palette()[i].name,help);
    }
}
int CMyPaintDlg::LayoutRibbon(int width){
    int w=MulDiv(width,96,dpi);
    const int top=fullScreen?0:42;
    const bool expanded=top&&(toolbarVisible||toolbarPeek);
    const int bottom=expanded?145:top;
    // The analysis command follows colors and precedes the layers group.
    const bool wide=w>=1020, medium=w>=792;
    const int gap=wide?9:medium?6:4;
    const int analysisWidth=wide?134:medium?118:48;
    const int cw=wide?21:18,chipCount=wide?10:6;
    const bool paletteExpanded=w>=860;
    std::vector<std::pair<UINT,CRect>> placements;
    std::vector<Group> groups;
    auto box=[&](int x,int y,int a,int h){return CRect(Px(x),Px(y),Px(x+a),Px(y+h));};
    auto put=[&](UINT id,int x,int y,int a,int h){placements.emplace_back(id,box(x,y,a,h));};
    if(top){
        int x=9;
        for(UINT id:{FileMenu,EditMenu,ViewMenu}){put(id,x,5,46,32);x+=47;}
        x+=10;
        for(UINT id:{CmdSave,CmdUndo,CmdRedo}){put(id,x,6,32,30);x+=34;}
        put(MoreMenu,w-81,6,32,30);put(SettingsMenu,w-43,6,32,30);
    }
    if(expanded){
        int x=9;
        auto group=[&](int a,const wchar_t* name){
            int start=x;
            groups.push_back({box(x,top+4,a,93),name});
            x+=a+gap;return start;
        };
        auto split=[&](UINT main,UINT drop,const wchar_t* name,int a){
            int left=group(a,name);
            put(main,left+2,top+7,a-4,40);put(drop,left+2,top+48,a-4,15);
        };
        split(CmdSelect,SelectionMenu,L"선택",wide?56:39);
        if(medium){
            int left=group(66,L"이미지");
            put(CmdCrop,left+1,top+7,31,27);put(CmdResize,left+33,top+7,31,27);
            put(CmdRotateRight,left+1,top+35,31,27);put(ImageMenu,left+33,top+35,31,27);
        }else{int left=group(45,L"이미지");put(ImageMenu,left,top+12,45,44);}
        int toolsLeft=group(medium?95:64,L"도구");
        if(medium){
            for(int i=0;i<6;++i)put(toolsInGroup[i],toolsLeft+1+(i%3)*31,top+7+(i/3)*28,30,27);
        }else{
            put(CmdPencil,toolsLeft,top+7,31,27);put(CmdFill,toolsLeft+32,top+7,31,27);
            put(CmdEraser,toolsLeft,top+35,31,27);put(ToolsMenu,toolsLeft+32,top+35,31,27);
        }
        split(CmdBrush,BrushMenu,L"브러시",wide?60:45);
        int n=wide?5:medium?4:2;
        int left=group(n*23+17,L"도형");
        for(int row=0;row<2;++row)for(int col=0;col<n;++col)
            put(gallery[row*5+col],left+col*23,top+8+row*27,23,26);
        put(ShapesMenu,left+n*23,top+8,17,53);
        int colors=group(paletteExpanded?(wide?85:66)+cw*chipCount+27:50,L"색");
        if(paletteExpanded){
            put(CmdColor1,colors,top+11,wide?42:34,44);put(CmdColor2,colors+(wide?42:34),top+13,wide?38:31,41);
            int first=colors+(wide?85:66);
            for(int row=0;row<2;++row)for(int col=0;col<chipCount;++col)
                put(CmdPalette+row*10+col,first+col*cw,top+12+row*cw,cw,cw);
            put(ColorsMenu,first+chipCount*cw+1,top+13,25,40);
        }else put(ColorsMenu,colors+1,top+10,48,50);
        const int layerWidth=wide?58:48;
        const int available=w-10-x-layerWidth-gap;
        const int analysis=(std::max)(1,(std::min)(analysisWidth,available));
        if(wide){
            // Keep the two panel commands at the right end of the ribbon. At large
            // widths, let the palette group use the available room between groups.
            int trailing=(std::max)(x,w-32-analysis-gap-layerWidth);
            int extra=trailing-x;
            if(extra>0){
                auto& colorsGroup=groups.back();
                colorsGroup.bounds.right+=Px(extra);
                for(auto& placed:placements){
                    const UINT id=placed.first;
                    if(id==CmdColor1||id==CmdColor2||IsChip(id)||id==ColorsMenu)
                        placed.second.OffsetRect(Px(extra/2),0);
                }
                x=trailing;
            }
        }
        put(CmdAnalysis,x,top+7,analysis,86);
        x+=analysis+gap;
        split(CmdLayers,LayersMenu,L"레이어",layerWidth);
    }
    for(auto& b:buttons){
        auto it=std::find_if(placements.begin(),placements.end(),[&](const auto& p){return p.first==b.command;});
        Place(*b.ctrl,it==placements.end()?CRect():it->second,it!=placements.end());
    }
    bool changedBounds=ribbonTop!=Px(top)||ribbonGroups.size()!=groups.size();
    if(!changedBounds)for(size_t i=0;i<groups.size();++i)
        if(groups[i].bounds!=ribbonGroups[i].bounds){changedBounds=true;break;}
    ribbonTop=Px(top);ribbonGroups=std::move(groups);
    if(changedBounds){
        CRect band(0,0,width,Px(bottom));
        RedrawWindow(band,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN);
    }
    return Px(bottom);
}
void CMyPaintDlg::DrawRibbon(CDC& dc){
    if(!ribbonTop)return;
    CRect client;GetClientRect(client);const auto c=Colors(dark);
    CRect top(0,0,client.Width(),ribbonTop);
    if(dc.RectVisible(top)){
        dc.FillSolidRect(top,c.bar);dc.FillSolidRect(0,ribbonTop-1,client.Width(),1,c.rule);
        dc.FillSolidRect(Px(154),Px(9),1,Px(18),c.rule);
    }
    auto old=dc.SelectObject(&uiFont);dc.SetBkMode(TRANSPARENT);dc.SetTextColor(c.muted);
    for(const auto& g:ribbonGroups){
        auto r=g.bounds;r.top=r.bottom-Px(20);
        dc.DrawText(g.name,r,DT_CENTER|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        dc.FillSolidRect(g.bounds.right+Px(1),g.bounds.top+Px(9),1,g.bounds.Height()-Px(16),c.rule);
    }
    if(!ribbonGroups.empty())dc.FillSolidRect(0,toolbarHeight-1,client.Width(),1,c.rule);
    dc.SelectObject(old);
}
void CMyPaintDlg::RefreshRibbon(){
    for(auto& b:buttons){
        UINT id=b.command;
        bool enabled=true,active=false;
        if(id==CmdUndo)enabled=history.canUndo();
        if(id==CmdRedo)enabled=history.canRedo();
        if(id==CmdCrop)enabled=!canvas.selection.empty();
        if(id>=CmdPencil&&id<=CmdAnalysis)active=int(tool)==int(id-CmdPencil);
        if(id==extras::Heart)active=shapePreset==id;
        if(id==CmdLayers)active=layersVisible&&tool!=Tool::Analysis;
        unsigned long long signature=unsigned(active)|(unsigned(enabled)<<1);
        if(IsChip(id)){
            auto color=Palette()[id-CmdPalette].color;
            signature|=(primary==color?4:0)|(secondary==color?8:0);
        }
        if(id==CmdColor1||id==CmdColor2)signature|=static_cast<unsigned long long>(PixelColor(id==CmdColor1?primary:secondary))<<8;
        if(b.appearance==signature)continue;
        b.appearance=signature;
        if((b.ctrl->IsWindowEnabled()!=FALSE)!=enabled)b.ctrl->EnableWindow(enabled);
        b.ctrl->Invalidate(FALSE);
    }
}
void CMyPaintDlg::OnDrawItem(int control,LPDRAWITEMSTRUCT d){
    const auto c=Colors(dark);
    if(d->CtlType==ODT_MENU&&d->itemData){
        auto& item=*reinterpret_cast<const PopupItem*>(d->itemData);
        CDC dc;dc.Attach(d->hDC);CRect r(d->rcItem);dc.FillSolidRect(r,(d->itemState&ODS_SELECTED)?c.selected:c.surface);
        if(item.separator)dc.FillSolidRect(r.left+Px(10),r.CenterPoint().y,r.Width()-Px(20),1,c.rule);
        else{
            dc.SetBkMode(TRANSPARENT);dc.SetTextColor((d->itemState&(ODS_DISABLED|ODS_GRAYED))?c.disabled:c.fg);
            auto font=dc.SelectObject(&uiFont);
            if(d->itemState&ODS_CHECKED){CRect mark=r;mark.right=mark.left+Px(24);dc.DrawText(L"✓",mark,DT_CENTER|DT_VCENTER|DT_SINGLELINE);}
            r.left+=Px(28);r.right-=Px(item.submenu?20:12);
            dc.DrawText(item.label,r,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
            dc.DrawText(item.shortcut,r,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);dc.SelectObject(font);
        }
        dc.Detach();return;
    }
    if(d->CtlType!=ODT_BUTTON){CDialogEx::OnDrawItem(control,d);return;}
    const UINT id=control==AnalysisButtonId?UINT(CmdAnalysis):UINT(control);
    auto it=std::find_if(buttons.begin(),buttons.end(),[&](const Button& b){return b.command==id;});
    if(it==buttons.end()){CDialogEx::OnDrawItem(control,d);return;}
    CDC dc;dc.Attach(d->hDC);int saved=dc.SaveDC();CRect r(d->rcItem);
    bool active=it->appearance!=~0ULL&&(it->appearance&1);
    CPoint point;GetCursorPos(&point);CRect screen;it->ctrl->GetWindowRect(screen);
    bool enabled=!(d->itemState&ODS_DISABLED),hot=enabled&&screen.PtInRect(point);
    auto bg=IsTop(id)?c.bar:c.surface;
    auto tile=(d->itemState&ODS_SELECTED)?c.pressed:active?c.selected:hot?c.hover:bg;
    auto fg=!enabled?c.disabled:active?c.accent:c.fg;
    dc.FillSolidRect(r,bg);dc.SetBkMode(TRANSPARENT);dc.SetTextColor(fg);dc.SelectObject(&uiFont);
    auto round=[&](CRect shape,COLORREF color,COLORREF edge,int radius){
        CPen pen(PS_SOLID,1,edge);CBrush brush(color);
        auto oldPen=dc.SelectObject(&pen);auto oldBrush=dc.SelectObject(&brush);
        dc.RoundRect(shape,{radius,radius});dc.SelectObject(oldBrush);dc.SelectObject(oldPen);
    };
    auto disk=[&](CPoint center,int radius,COLORREF color,COLORREF edge,int weight=1){
        CPen pen(PS_SOLID,weight,edge);CBrush brush(color);
        auto oldPen=dc.SelectObject(&pen);auto oldBrush=dc.SelectObject(&brush);
        dc.Ellipse(center.x-radius,center.y-radius,center.x+radius+1,center.y+radius+1);
        dc.SelectObject(oldBrush);dc.SelectObject(oldPen);
    };
    CRect tileRect=r;tileRect.DeflateRect(1,1);round(tileRect,tile,tile,Px(7));
    const auto center=r.CenterPoint();
    CPen ink(PS_SOLID,(std::max)(1,Px(2)),fg);dc.SelectObject(&ink);dc.SelectStockObject(NULL_BRUSH);
    if(id==FileMenu||id==EditMenu||id==ViewMenu){
        dc.DrawText(it->label,r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
    }else if(IsChip(id)||id==CmdColor1||id==CmdColor2){
        bool chip=IsChip(id);auto color=chip?Palette()[id-CmdPalette].color:id==CmdColor1?primary:secondary;
        int radius=chip?(std::min)(Px(8),(r.Width()-Px(3))/2):id==CmdColor1?Px(15):Px(12);
        auto mid=center;
        if(!chip)mid.y-=Px(4);
        if(chip&&(it->appearance&12)){
            disk(mid,radius+Px(2),bg,(it->appearance&4)?c.accent:c.muted);
            --radius;
        }
        disk(mid,radius,PixelColor(color),chip?c.rule:c.muted);
        if(!chip){CRect label=r;label.top=mid.y+radius;dc.SetTextColor(c.muted);
            dc.DrawText(id==CmdColor1?L"1":L"2",label,DT_SINGLELINE|DT_CENTER|DT_VCENTER);}
    }else if(id==CmdAnalysis){
        const bool full=r.Width()>=Px(102);
        CPoint at(center.x,r.top+Px(23));
        Glyph(dc,at,Px(13)).draw(id);
        CRect caption=r;caption.top=r.bottom-Px(25);
        dc.DrawText(full?L"Custom Analysis":L"분석",caption,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
    }else if(id==SelectionMenu||id==BrushMenu||id==LayersMenu||id==ShapesMenu){
        int x=center.x,y=center.y;dc.MoveTo(x-Px(3),y-Px(1));dc.LineTo(x,y+Px(2));dc.LineTo(x+Px(4),y-Px(2));
    }else{
        const bool large=(id==CmdSelect||id==CmdBrush||id==CmdLayers);
        int radius=large?Px(13):IsTop(id)?Px(9):Px(9);
        Glyph(dc,center,radius).draw(id);
    }
    if((d->itemState&ODS_FOCUS)&&!(d->itemState&ODS_NOFOCUSRECT)){
        auto f=r;f.DeflateRect(Px(2),Px(2));dc.SetTextColor(c.accent);dc.DrawFocusRect(f);
    }
    dc.RestoreDC(saved);dc.Detach();
}
void CMyPaintDlg::OnMeasureItem(int id,LPMEASUREITEMSTRUCT m){
    if(m->CtlType!=ODT_MENU||!m->itemData){CDialogEx::OnMeasureItem(id,m);return;}
    const auto& item=*reinterpret_cast<const PopupItem*>(m->itemData);
    if(item.separator){m->itemHeight=Px(8);m->itemWidth=0;return;}
    CClientDC dc(this);auto old=dc.SelectObject(&uiFont);
    int width=dc.GetTextExtent(item.label).cx+dc.GetTextExtent(item.shortcut).cx+
        Px(item.shortcut.IsEmpty()?48:75);
    m->itemWidth=(std::max)(Px(152),width);m->itemHeight=Px(29);
    dc.SelectObject(old);
}
bool CMyPaintDlg::OpenRibbonMenu(UINT id){
    if(id>=SecondaryPalette&&id<SecondaryPalette+20){
        secondary=Palette()[id-SecondaryPalette].color;RefreshRibbon();return true;
    }
    if(!IsMenu(id))return false;
    if(popupActive)return true;
    CMenu selection;
    CMenu* source=nullptr;
    switch(id){
    case FileMenu:source=popups[0].get();break;
    case EditMenu:source=popups[1].get();break;
    case ImageMenu:source=popups[2].get();break;
    case ToolsMenu:source=popups[3].get();break;
    case ShapesMenu:source=popups[4].get();break;
    case BrushMenu:source=popups[5].get();break;
    case ColorsMenu:source=popups[6].get();break;
    case LayersMenu:source=popups[7].get();break;
    case ViewMenu:source=popups[8].get();break;
    case SettingsMenu:source=popups.back().get();break;
    case MoreMenu:source=&menu;break;
    case SelectionMenu:
        selection.CreatePopupMenu();selection.AppendMenu(MF_STRING,CmdSelect,L"사각 선택");
        selection.AppendMenu(MF_STRING,CmdLasso,L"자유 선택");selection.AppendMenu(MF_STRING,CmdSelectAll,L"모두 선택\tCtrl+A");
        selection.AppendMenu(MF_STRING,CmdTransparentSelect,L"투명 선택");source=&selection;break;
    }
    if(!source)return true;
    CWnd* anchor=GetDlgItem(id);
    if(!anchor||!anchor->IsWindowVisible())anchor=GetDlgItem(MoreMenu);
    CRect location;
    if(anchor&&anchor->IsWindowVisible())anchor->GetWindowRect(location);
    else{GetWindowRect(location);location.bottom=location.top+Px(32);}
    // The command model stays a normal string menu for accessibility and inspection. Theme
    // a disposable native popup; each item's drawing data lives throughout its modal loop.
    CMenu popup;popup.CreatePopupMenu();
    CBrush menuBrush(Colors(dark).surface);
    std::list<PopupItem> entries;
    auto populate=[&](auto&& self,CMenu& target,CMenu& from)->void{
        for(int i=0;i<from.GetMenuItemCount();++i){
            CString text;from.GetMenuString(i,text,MF_BYPOSITION);
            auto state=from.GetMenuState(i,MF_BYPOSITION);
            auto child=from.GetSubMenu(i);
            const bool separator=(state&MF_SEPARATOR)!=0;
            entries.emplace_back();
            auto& data=entries.back();
            int tab=text.Find(L'\t');
            data.label=tab<0?text:text.Left(tab);data.shortcut=tab<0?L"":text.Mid(tab+1);
            data.submenu=child!=nullptr;data.separator=separator;
            if(child){
                CMenu sub;sub.CreatePopupMenu();self(self,sub,*child);
                target.AppendMenu(MF_POPUP,reinterpret_cast<UINT_PTR>(sub.Detach()),text);
            }else if(separator)target.AppendMenu(MF_SEPARATOR);
            else target.AppendMenu(MF_STRING|(state&(MF_DISABLED|MF_GRAYED|MF_CHECKED)),from.GetMenuItemID(i),text);
            MENUITEMINFOW info{sizeof(info)};info.fMask=MIIM_FTYPE|MIIM_DATA;
            info.fType=MFT_OWNERDRAW|(separator?MFT_SEPARATOR:0);info.dwItemData=reinterpret_cast<ULONG_PTR>(&data);
            ::SetMenuItemInfoW(target.GetSafeHmenu(),i,TRUE,&info);
        }
        MENUINFO mi{sizeof(mi)};mi.fMask=MIM_BACKGROUND;mi.hbrBack=static_cast<HBRUSH>(menuBrush);
        ::SetMenuInfo(target.GetSafeHmenu(),&mi);
    };
    populate(populate,popup,*source);
    popupActive=true;
    UINT command=UINT(::TrackPopupMenuEx(popup.GetSafeHmenu(),TPM_LEFTALIGN|TPM_TOPALIGN|TPM_LEFTBUTTON|
        TPM_RIGHTBUTTON|TPM_RETURNCMD,location.left,location.bottom,m_hWnd,nullptr));
    popupActive=false;
    if(command)SendMessage(WM_COMMAND,command);
    return true;
}
bool CMyPaintDlg::RibbonKey(MSG* m){
    if(m->message==WM_SYSKEYDOWN){
        if(m->wParam==VK_MENU){altFocus=true;return true;}
        altFocus=false;
        UINT id=0;
        switch(m->wParam){
        case 'F':id=FileMenu;break;case 'E':id=EditMenu;break;case 'V':id=ViewMenu;break;
        case 'I':id=ImageMenu;break;case 'T':id=ToolsMenu;break;case 'S':id=ShapesMenu;break;
        case 'B':id=BrushMenu;break;case 'C':id=ColorsMenu;break;case 'L':id=LayersMenu;break;
        }
        if(id){OpenRibbonMenu(id);return true;}
        return false;
    }
    if((m->message==WM_SYSKEYUP&&m->wParam==VK_MENU&&altFocus)||
       (m->message==WM_KEYDOWN&&m->wParam==VK_F10&&!(GetKeyState(VK_SHIFT)&0x8000))){
        altFocus=false;
        auto file=GetDlgItem(FileMenu);
        if(file&&file->IsWindowVisible()){
            if(GetFocus()==file)canvas.SetFocus();
            else{SendMessage(WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS));file->SetFocus();}
        }else OpenRibbonMenu(FileMenu);
        return true;
    }
    if(m->message!=WM_KEYDOWN)return false;
    auto current=std::find_if(buttons.begin(),buttons.end(),[&](const Button& b){return b.ctrl->m_hWnd==m->hwnd;});
    if(current==buttons.end())return false;
    UINT navigationKey=UINT(m->wParam);
    if(navigationKey==VK_ESCAPE){canvas.SetFocus();return true;}
    if(IsChip(current->command)&&navigationKey==VK_SPACE&&(GetKeyState(VK_SHIFT)&0x8000)){
        secondary=Palette()[current->command-CmdPalette].color;RefreshRibbon();return true;
    }
    if(navigationKey==VK_RETURN||(navigationKey==VK_DOWN&&IsMenu(current->command))){
        if(IsMenu(current->command))OpenRibbonMenu(current->command);
        else current->ctrl->SendMessage(BM_CLICK);
        return true;
    }
    if(navigationKey!=VK_LEFT&&navigationKey!=VK_RIGHT&&navigationKey!=VK_UP&&navigationKey!=VK_DOWN)return false;
    // Move focus according to visible button geometry, including after a group contracts.
    CRect bounds;current->ctrl->GetWindowRect(bounds);auto a=bounds.CenterPoint();
    const bool horiz=navigationKey==VK_LEFT||navigationKey==VK_RIGHT;
    const int sign=navigationKey==VK_LEFT||navigationKey==VK_UP?-1:1;
    CButton* next=nullptr;long long best=LLONG_MAX;
    for(auto& b:buttons){
        if(!b.ctrl->IsWindowVisible()||!b.ctrl->IsWindowEnabled())continue;
        b.ctrl->GetWindowRect(bounds);auto c=bounds.CenterPoint();
        int forward=sign*(horiz?c.x-a.x:c.y-a.y);
        if(forward<=0)continue;
        int cross=std::abs(horiz?c.y-a.y:c.x-a.x);
        long long score=static_cast<long long>(cross)*1024+forward;
        if(score<best){best=score;next=b.ctrl.get();}
    }
    if(next)next->SetFocus();
    return true;
}
