#include "pch.h"
#include "MyPaint.h"
#include "MyPaintDlg.h"
#include "PaintIO.h"
#include <shellapi.h>
#include <cwctype>
#include <imm.h>
#pragma comment(lib,"imm32.lib")

namespace {
bool Composing(HWND edit){
    HIMC context=ImmGetContext(edit);
    if(!context)return false;
    bool hasText=ImmGetCompositionStringW(context,GCS_COMPSTR,nullptr,0)>0;
    ImmReleaseContext(edit,context);return hasText;
}
}

BEGIN_MESSAGE_MAP(CMyPaintDlg,CDialogEx)
    ON_WM_CLOSE()
    ON_WM_DESTROY()
    ON_WM_SIZE()
    ON_WM_TIMER()
    ON_WM_PAINT()
    ON_WM_GETMINMAXINFO()
    ON_WM_DRAWITEM()
    ON_WM_ERASEBKGND()
    ON_WM_MEASUREITEM()
    ON_WM_INITMENUPOPUP()
    ON_WM_CTLCOLOR()
    ON_WM_SETTINGCHANGE()
    ON_MESSAGE(AnalysisReady,&CMyPaintDlg::OnAnalysis)
    ON_MESSAGE(WM_DPICHANGED,&CMyPaintDlg::OnDpi)
END_MESSAGE_MAP()

CMyPaintDlg::CMyPaintDlg(CWnd* parent):CDialogEx(IDD_MYPAINT_DIALOG,parent){}
BOOL CMyPaintDlg::OnInitDialog(){
    CDialogEx::OnInitDialog();
    ModifyStyle(0,WS_CLIPCHILDREN);
    HICON icon=AfxGetApp()->LoadIcon(120);
    SetIcon(icon,TRUE);SetIcon(icon,FALSE);
    CClientDC dc(this);dpi=dc.GetDeviceCaps(LOGPIXELSX);
    using DpiGetter=UINT(WINAPI*)(HWND);
    auto user=GetModuleHandleW(L"user32.dll");
    auto getDpi=reinterpret_cast<DpiGetter>(GetProcAddress(user,"GetDpiForWindow"));
    if(getDpi)dpi=static_cast<int>(getDpi(m_hWnd));
    textFont.lfHeight=-24;textFont.lfWeight=FW_NORMAL;textFont.lfCharSet=DEFAULT_CHARSET;
    wcscpy_s(textFont.lfFaceName,L"Malgun Gothic");
    canvas.owner=this;
    auto cls=AfxRegisterWndClass(CS_DBLCLKS,::LoadCursor(nullptr,IDC_ARROW),nullptr,nullptr);
    canvas.CreateEx(0,cls,L"그림 캔버스",WS_CHILD|WS_VISIBLE|WS_TABSTOP,{0,0,1,1},this,CanvasId);
    panel.CreateEx(0,cls,L"Custom Analysis 결과",WS_CHILD|WS_TABSTOP|WS_VSCROLL,{0,0,1,1},this,PanelId);
    layerList.Create(WS_CHILD|WS_BORDER|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP,{0,0,1,1},this,LayerListId);
    tips.Create(this,TTS_ALWAYSTIP);tips.SetMaxTipWidth(360);
    CreateCommands();
    worker.Start(m_hWnd);
    initialized=true;SetAppTheme(appTheme);Layout();Refresh();
    canvas.SetFocus();
    int argc=0;LPWSTR* args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(args){
        CString path=argc==2?args[1]:L"";
        LocalFree(args);
        if(!path.IsEmpty()&&GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES)Open(path);
    }
    return FALSE;
}
void CMyPaintDlg::CreateCommands(){
    menu.CreateMenu();
    auto submenu=[&](const wchar_t* title,std::initializer_list<std::pair<UINT,const wchar_t*>> entries){
        auto m=std::make_unique<CMenu>();m->CreatePopupMenu();
        for(auto entry:entries){
            if(entry.first)m->AppendMenuW(MF_STRING,entry.first,entry.second);
            else m->AppendMenuW(MF_SEPARATOR);
        }
        menu.AppendMenuW(MF_POPUP,reinterpret_cast<UINT_PTR>(m->GetSafeHmenu()),title);
        popups.push_back(std::move(m));
    };
    submenu(L"파일(&F)",{{CmdNew,L"새로 만들기\tCtrl+N"},{CmdOpen,L"열기…\tCtrl+O"},{CmdSave,L"저장\tCtrl+S"},{CmdSaveAs,L"다른 이름으로 저장…\tF12"},{0,L""},{CmdPageSetup,L"페이지 설정…"},{CmdPreview,L"인쇄 미리 보기"},{CmdPrint,L"인쇄…\tCtrl+P"},{0,L""},{CmdExit,L"끝내기\tAlt+F4"}});
    submenu(L"편집(&E)",{{CmdUndo,L"실행 취소\tCtrl+Z"},{CmdRedo,L"다시 실행\tCtrl+Y"},{0,L""},{CmdCut,L"잘라내기\tCtrl+X"},{CmdCopy,L"복사\tCtrl+C"},{CmdPaste,L"붙여넣기\tCtrl+V"},{CmdDelete,L"선택 삭제\tDel"},{CmdSelectAll,L"모두 선택\tCtrl+A"},{CmdTransparentSelect,L"투명 선택"}});
    submenu(L"이미지(&I)",{{CmdCrop,L"선택 영역 자르기"},{CmdResize,L"크기 조정…\tCtrl+W"},{CmdSkew,L"기울이기…"},{CmdRotateRight,L"오른쪽으로 90° 회전"},{CmdRotateLeft,L"왼쪽으로 90° 회전"},{CmdRotate180,L"180° 회전"},{CmdFlipH,L"좌우 뒤집기"},{CmdFlipV,L"상하 뒤집기"},{CmdRemoveBackground,L"가장자리 배경 제거"},{CmdProperties,L"이미지 속성\tCtrl+E"}});
    submenu(L"도구(&T)",{{CmdSelect,L"사각 선택"},{CmdLasso,L"자유 선택"},{0,L""},{CmdPencil,L"연필"},{CmdBrush,L"브러시"},{CmdEraser,L"지우개"},{CmdFill,L"채우기"},{CmdPick,L"스포이트"},{CmdMagnify,L"돋보기"},{CmdText,L"텍스트"},{CmdFont,L"텍스트 글꼴…"},{0,L""},{CmdAnalysis,L"Custom Analysis"},{CmdAnalysisClear,L"분석 영역 해제\tEsc"}});
    submenu(L"도형(&S)",{{CmdLine,L"선"},{CmdCurve,L"곡선"},{CmdRect,L"사각형"},{CmdEllipse,L"타원"},{CmdRoundRect,L"둥근 사각형"},{CmdTriangle,L"삼각형"},{CmdDiamond,L"마름모"},{CmdArrow,L"화살표"},{CmdStar,L"별"},{0,L""},{CmdOutline,L"윤곽선"},{CmdShapeFill,L"보조색으로 채우기"}});
    submenu(L"브러시(&B)",{{CmdRoundBrush,L"둥근 브러시"},{CmdSquareBrush,L"납작한 붓글씨 브러시"},{CmdCalligraphy,L"붓글씨 펜"},{CmdAirbrush,L"에어브러시"},{CmdOilBrush,L"유화 브러시"},{CmdCrayon,L"크레용"},{CmdMarker,L"마커"},{CmdNaturalPencil,L"연필 브러시"},{CmdWatercolor,L"수채화 브러시"},{0,L""},{CmdOpacity,L"불투명도…"},{CmdSize1,L"1 px"},{CmdSize3,L"3 px"},{CmdSize5,L"5 px"},{CmdSize9,L"9 px"},{CmdSize16,L"16 px"},{CmdSize32,L"32 px"}});
    submenu(L"색(&C)",{{CmdColor1,L"기본색…"},{CmdColor2,L"보조색…"},{CmdSwap,L"기본색과 보조색 교환"}});
    submenu(L"레이어(&L)",{{CmdLayers,L"레이어 패널"},{CmdLayerAdd,L"새 레이어"},{CmdLayerDuplicate,L"레이어 복제"},{CmdLayerRename,L"이름 바꾸기…"},{CmdLayerToggle,L"표시/숨기기"},{CmdLayerUp,L"위로 이동"},{CmdLayerDown,L"아래로 이동"},{CmdLayerMerge,L"아래 레이어와 병합"},{CmdLayerDelete,L"레이어 삭제"}});
    submenu(L"보기(&V)",{{CmdZoomIn,L"확대\tCtrl++"},{CmdZoomOut,L"축소\tCtrl+-"},{CmdZoom100,L"실제 크기\tCtrl+0"},{0,L""},{CmdGrid,L"픽셀 격자"},{CmdRuler,L"눈금자"},{CmdChecker,L"투명 배경 표시"},{CmdDark,L"어두운 테마"}});
    popups.back()->AppendMenu(MF_STRING,CmdFit,L"창에 맞추기");
    auto* files=popups[0].get();
    files->InsertMenu(CmdSave,MF_BYCOMMAND|MF_STRING,extras::ImportLayer,L"캔버스로 가져오기…");
    files->InsertMenu(CmdExit,MF_BYCOMMAND|MF_STRING,extras::Share,L"공유…");
    files->InsertMenu(CmdExit,MF_BYCOMMAND|MF_STRING,extras::Wallpaper,L"바탕 화면 배경으로 설정…");
    files->InsertMenu(CmdPageSetup,MF_BYCOMMAND|MF_STRING,extras::SaveProject,L"레이어 프로젝트로 저장…");
    auto recent=std::make_unique<CMenu>();recent->CreatePopupMenu();
    recent->AppendMenu(MF_STRING|MF_GRAYED,0,L"최근 파일 없음");
    recentMenu=recent.get();
    files->InsertMenu(CmdSave,MF_BYCOMMAND|MF_POPUP,reinterpret_cast<UINT_PTR>(recent->GetSafeHmenu()),L"최근 파일");
    popups[1]->AppendMenu(MF_STRING,extras::CopyVisible,L"표시되는 레이어 복사");
    for(UINT id=extras::FirstPreset;id<=extras::LastPreset;++id)
        popups[4]->InsertMenu(CmdOutline,MF_BYCOMMAND|MF_STRING,id,extras::PresetName(id));
    auto* view=popups.back().get();
    view->AppendMenu(MF_SEPARATOR);view->AppendMenu(MF_STRING,extras::Toolbar,L"도구 모음 항상 표시");
    view->AppendMenu(MF_STRING,extras::AutoToolbar,L"도구 모음 자동 숨기기");
    popups[5]->InsertMenu(CmdOpacity,MF_BYCOMMAND|MF_STRING,extras::BrushSettings,L"굵기와 불투명도 조정…");
    view->AppendMenu(MF_STRING,extras::StatusBar,L"상태 표시줄");
    view->AppendMenu(MF_STRING,extras::FullScreen,L"전체 화면\tF11");
    view->AppendMenu(MF_STRING,extras::ImagePreview,L"이미지 미리 보기");
    popups.push_back(std::move(recent));
    submenu(L"설정(&S)",{{extras::ThemeSystem,L"테마 · 시스템 설정 사용"},
        {extras::ThemeLight,L"테마 · 밝게"},{extras::ThemeDark,L"테마 · 어둡게"}});
    popups[6]->AppendMenu(MF_SEPARATOR);
    for(int i=0;i<20;++i)popups[6]->AppendMenu(MF_STRING,CmdPalette+i,Palette()[i].name);
    ::SetPropW(m_hWnd,L"MyPaint.CommandMenu",menu.GetSafeHmenu());
    CreateRibbon();
    statusStrip.CreateBar(*this);
}
void CMyPaintDlg::Theme(){
    uiFont.DeleteObject();surface.DeleteObject();
    uiFont.CreateFont(-Px(13),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Malgun Gothic");
    surface.CreateSolidBrush(dark?RGB(34,40,45):RGB(249,250,249));
    layerList.SetFont(&uiFont,FALSE);panel.dpi=dpi;panel.dark=dark;
    for(auto& b:buttons){b.ctrl->SetFont(&uiFont,FALSE);b.appearance=~0ULL;}
    statusStrip.Update(*this,status);RefreshRibbon();
    RedrawWindow(nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
void CMyPaintDlg::Place(CWnd& window,const CRect& bounds,bool show){
    const bool visible=(window.GetStyle()&WS_VISIBLE)!=0;
    if(!show){if(visible)window.ShowWindow(SW_HIDE);return;}
    CRect previous;window.GetWindowRect(previous);window.GetParent()->ScreenToClient(previous);
    if(previous!=bounds||!visible)
        window.SetWindowPos(nullptr,bounds.left,bounds.top,bounds.Width(),bounds.Height(),
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
}
void CMyPaintDlg::Layout(){
    if(!initialized||IsIconic())return;
    CRect client;GetClientRect(client);
    if(client.IsRectEmpty())return;
    const int previousTop=toolbarHeight,top=LayoutRibbon(client.Width());
    toolbarHeight=top;
    const bool statusShown=statusVisible&&!fullScreen;
    const int bottom=(std::max)(top+1,int(client.bottom)-(statusShown?Px(34):0));
    const bool analyze=tool==Tool::Analysis,showLayers=layersVisible&&!analyze;
    const int side=analyze||showLayers?(std::min)(Px(300),client.Width()/2):0;
    const int edge=client.right-side;
    Place(canvas,{0,top,(std::max)(1,edge),bottom},true);
    Place(panel,{edge,top,client.right,bottom},analyze);
    CRect newCaption(edge+Px(12),top+Px(5),client.right-Px(8),top+Px(39));
    if(layerCaption!=newCaption){InvalidateRect(layerCaption,FALSE);layerCaption=newCaption;}
    Place(layerList,{edge+Px(9),top+Px(44),client.right-Px(9),bottom-Px(9)},showLayers);
    Place(statusStrip,{0,bottom,client.right,client.bottom},statusShown);
    if(showLayers)InvalidateRect(layerCaption,FALSE);
    if(previousTop!=top)InvalidateRect(CRect(0,0,client.right,(std::max)(top,previousTop)),FALSE);
}
void CMyPaintDlg::OnSize(UINT type,int cx,int cy){
    CDialogEx::OnSize(type,cx,cy);
    if(type==SIZE_MINIMIZED){wasMinimized=true;return;}
    if(cx<=0||cy<=0)return;
    Layout();
    if(wasMinimized&&initialized){
        wasMinimized=false;
        // Windows may discard the entire redirected client surface while iconic.
        // Repaint each visible child before returning from this one restore transition.
        RedrawWindow(nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
}
void CMyPaintDlg::OnTimer(UINT_PTR timer){
    if(timer!=2101){CDialogEx::OnTimer(timer);return;}
    if(!initialized||closing||popupActive||fullScreen||toolbarVisible||canvas.ActiveGesture()||::GetCapture())return;
    CPoint point;GetCursorPos(&point);ScreenToClient(&point);
    CRect client;GetClientRect(client);
    bool over=GetActiveWindow()==this && client.PtInRect(point) && point.y<(toolbarPeek?toolbarHeight:Px(9));
    ULONGLONG now=GetTickCount64();
    if(over)toolbarLastHover=now;
    bool show=over||(toolbarPeek&&now-toolbarLastHover<450);
    if(show!=toolbarPeek){toolbarPeek=show;Layout();}
}
void CMyPaintDlg::OnGetMinMaxInfo(MINMAXINFO* m){
    CDialogEx::OnGetMinMaxInfo(m);
    m->ptMinTrackSize.x=Px(560);m->ptMinTrackSize.y=Px(460);
}
LRESULT CMyPaintDlg::OnDpi(WPARAM wp,LPARAM lp){
    dpi=LOWORD(wp);
    if(initialized){
        canvas.Cancel(false);
        auto rect=reinterpret_cast<RECT*>(lp);
        SetWindowPos(nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOZORDER|SWP_NOACTIVATE);
        Theme();Layout();canvas.Reflow();
    }
    return 0;
}
BOOL CMyPaintDlg::OnEraseBkgnd(CDC*){return TRUE;}
void CMyPaintDlg::OnPaint(){
    CPaintDC dc(this);CRect clip;dc.GetClipBox(clip);
    dc.FillSolidRect(clip,dark?RGB(34,40,45):RGB(249,250,249));
    if(!initialized)return;
    DrawRibbon(dc);
    if(layerList.IsWindowVisible()&&dc.RectVisible(layerCaption)){
        auto old=dc.SelectObject(&uiFont);dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(dark?RGB(231,237,240):RGB(42,53,64));
        dc.DrawText(L"레이어",layerCaption,DT_SINGLELINE|DT_VCENTER);dc.SelectObject(old);
    }
}
HBRUSH CMyPaintDlg::OnCtlColor(CDC* dc,CWnd* w,UINT type){
    if(initialized&&type==CTLCOLOR_LISTBOX){
        auto bg=dark?RGB(34,40,45):RGB(249,250,249);
        dc->SetBkColor(bg);dc->SetTextColor(dark?RGB(235,240,235):RGB(30,54,49));return surface;
    }
    return CDialogEx::OnCtlColor(dc,w,type);
}
void CMyPaintDlg::SetStatus(const CString& s){status=s;UpdateStatus();}
void CMyPaintDlg::UpdateStatus(){if(initialized&&!closing)statusStrip.Update(*this,status);}
void CMyPaintDlg::UpdateTitle(){
    CString leaf=filename.Mid(filename.ReverseFind(L'\\')+1);
    if(leaf.IsEmpty())leaf=L"제목 없음";
    CString next=(history.dirty()?L"*":L"")+leaf+L" — MyPaint";
    CString current;GetWindowText(current);if(current!=next)SetWindowText(next);
}
void CMyPaintDlg::Refresh(bool reanalyze){
    if(!initialized||closing)return;
    if(reanalyze&&navigator.GetSafeHwnd())navigator.Invalidate(FALSE);
    UpdateTitle();
    if(reanalyze&&!canvas.GesturePaintPending())canvas.Invalidate(FALSE);
    RefreshRibbon();
    if(layersVisible&&tool!=Tool::Analysis){
        int i=0;
        for(auto it=doc.layers.rbegin();it!=doc.layers.rend();++it,++i){
            CString label=it->visible?L"●   ":L"○   ";label+=it->name.c_str();
            CString old;if(i<layerList.GetCount())layerList.GetText(i,old);
            if(old==label)continue;
            if(i<layerList.GetCount())layerList.DeleteString(i);
            layerList.InsertString(i,label);
        }
        while(layerList.GetCount()>i)layerList.DeleteString(i);
        int selected=i-1-doc.active;
        if(layerList.GetCurSel()!=selected)layerList.SetCurSel(selected);
    }
    if(reanalyze)UpdateROI(true);
    statusStrip.Update(*this,status);
}
void CMyPaintDlg::UpdateROI(bool submit){
    if(!initialized||closing)return;
    ++key.request;worker.Cancel();panel.ready=false;panel.failed=false;panel.roi=canvas.roi;
    if(tool==Tool::Analysis&&submit&&!canvas.roi.empty()){
        try{worker.Submit(doc,canvas.roi,key);}
        catch(const std::exception&){panel.failed=true;}
    }
    panel.UpdateAccessibleName();panel.Invalidate(FALSE);
}
LRESULT CMyPaintDlg::OnAnalysis(WPARAM,LPARAM){
    if(!closing&&worker.Take(key,panel.histogram,&panel.failed)){panel.ready=!panel.failed;panel.UpdateAccessibleName();panel.Invalidate(FALSE);}return 0;
}
void CMyPaintDlg::BeginEdit(){
    if(before)EndEdit();
    before=std::make_unique<paint::Document>(doc);changed=false;
}
void CMyPaintDlg::Changed(){
    if(changed)return;
    changed=true;++key.edit;UpdateROI(false);
}
void CMyPaintDlg::EndEdit(bool commit){
    if(!before)return;
    if(!commit){doc=std::move(*before);}
    else if(changed){history.commit(*before,doc);}
    before.reset();changed=false;Refresh();
}
void CMyPaintDlg::SelectTool(Tool next){
    const bool panelChanged=(next==Tool::Analysis)!=(tool==Tool::Analysis);
    shapePreset=0;
    canvas.Cancel(next==Tool::Analysis||tool==Tool::Analysis);
    tool=next;
    SetStatus(tool==Tool::Analysis?L"분석 영역을 드래그하세요.  Esc  해제":L"");
    if(panelChanged)Layout();
    Refresh();canvas.SetFocus();
}
void CMyPaintDlg::ReportFailure(){MessageBox(L"작업을 완료할 수 없습니다. 이미지 크기와 사용 가능한 메모리를 확인하세요.",L"MyPaint",MB_ICONERROR);}
void CMyPaintDlg::OnClose(){if(CanReplace()){closing=true;worker.Stop();EndDialog(IDCANCEL);}}
void CMyPaintDlg::OnDestroy(){
    closing=true;
    KillTimer(2101);
    worker.Stop();
    share.Close();
    if(navigator.GetSafeHwnd())navigator.DestroyWindow();
    ::RemovePropW(m_hWnd,L"MyPaint.CommandMenu");
    for(auto& popup:popups)popup->Detach();
    CDialogEx::OnDestroy();
}
BOOL CMyPaintDlg::OnCommand(WPARAM wp,LPARAM lp){
    UINT id=LOWORD(wp),notification=HIWORD(wp);
    if(id==LayerListId&&notification==LBN_SELCHANGE){
        int index=layerList.GetCurSel();
        if(index!=LB_ERR){doc.active=static_cast<int>(doc.layers.size())-1-index;canvas.ClearSelection();}return TRUE;
    }
    if(notification==BN_CLICKED&&OpenRibbonMenu(id))return TRUE;
    if(id==AnalysisButtonId)id=CmdAnalysis;
    bool extra=id>=extras::SaveProject&&id<=extras::LastRecent;
    if(((id>=CmdNew&&id<CmdLast)||extra)&&notification==0){
        try{if(extra)ExtendedCommand(id);else RunCommand(id);}catch(CMemoryException* e){e->Delete();EndEdit(false);ReportFailure();}catch(const std::exception&){EndEdit(false);ReportFailure();}
        if(!closing)RefreshRibbon();
        return TRUE;
    }
    return CDialogEx::OnCommand(wp,lp);
}
BOOL CMyPaintDlg::PreTranslateMessage(MSG* m){
    if(tips.GetSafeHwnd())tips.RelayEvent(m);
    if(canvas.EditingText()&&m->hwnd==canvas.TextWindow()){
        if(m->message==WM_KEYDOWN){
            bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
            if((m->wParam==VK_RETURN||m->wParam==VK_ESCAPE)&&Composing(m->hwnd))return FALSE;
            if(m->wParam==VK_ESCAPE||(m->wParam==VK_RETURN&&ctrl)||m->wParam==VK_TAB){
                try{canvas.FinishText(m->wParam!=VK_ESCAPE);}catch(const std::exception&){EndEdit(false);ReportFailure();}
                canvas.SetFocus();return TRUE;
            }
            if(ctrl&&m->wParam=='S'){SendMessage(WM_COMMAND,CmdSave);return TRUE;}
        }
        return FALSE;
    }
    if(statusStrip.GetSafeHwnd()&&statusStrip.IsChild(CWnd::FromHandle(m->hwnd)))
        return FALSE;
    if(RibbonKey(m))return TRUE;
    if(m->hwnd==panel.m_hWnd&&m->message==WM_KEYDOWN&&panel.HandleKey(m->wParam))return TRUE;
    if(m->hwnd==canvas.m_hWnd&&(m->message==WM_KEYDOWN||m->message==WM_KEYUP)&&!(GetKeyState(VK_CONTROL)&0x8000)){
        if(canvas.HandleKey(m->message,m->wParam,m->lParam))return TRUE;
    }
    if(m->message==WM_KEYDOWN){
        bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0,shift=(GetKeyState(VK_SHIFT)&0x8000)!=0;
        UINT id=0;
        if(ctrl){
            switch(m->wParam){case 'N':id=CmdNew;break;case 'O':id=CmdOpen;break;case 'S':id=shift?CmdSaveAs:CmdSave;break;case 'P':id=CmdPrint;break;
            case 'Z':id=shift?CmdRedo:CmdUndo;break;case 'Y':id=CmdRedo;break;case 'X':id=CmdCut;break;case 'C':id=CmdCopy;break;case 'V':id=CmdPaste;break;
            case 'A':id=CmdSelectAll;break;case 'E':id=CmdProperties;break;case 'W':id=CmdResize;break;case '0':id=CmdZoom100;break;
            case VK_ADD:case VK_OEM_PLUS:id=CmdZoomIn;break;case VK_SUBTRACT:case VK_OEM_MINUS:id=CmdZoomOut;break;}
        }else if(m->wParam==VK_DELETE)id=CmdDelete;
        else if(m->wParam==VK_F12)id=CmdSaveAs;
        else if(m->wParam==VK_F11||(m->wParam==VK_ESCAPE&&fullScreen)){SendMessage(WM_COMMAND,extras::FullScreen);return TRUE;}
        else if(m->wParam==VK_RETURN && shapePreset==extras::Polygon){canvas.FinishPolygon();return TRUE;}
        else if(m->wParam==VK_ESCAPE){canvas.Cancel();return TRUE;}
        if(id){SendMessage(WM_COMMAND,id);return TRUE;}
    }
    return CDialogEx::PreTranslateMessage(m);
}
void CMyPaintDlg::SetMenuState(CMenu* m,UINT id,bool enabled,bool checked){
    m->EnableMenuItem(id,MF_BYCOMMAND|(enabled?MF_ENABLED:MF_GRAYED));
    m->CheckMenuItem(id,MF_BYCOMMAND|(checked?MF_CHECKED:MF_UNCHECKED));
}
void CMyPaintDlg::OnInitMenuPopup(CMenu* m,UINT index,BOOL system){
    CDialogEx::OnInitMenuPopup(m,index,system);if(system)return;
    bool selection=!canvas.selection.empty();
    for(int i=0;i<m->GetMenuItemCount();++i){
        UINT id=m->GetMenuItemID(i);bool enabled=true,checked=false;
        if(id>=CmdPencil&&id<=CmdAnalysis)checked=static_cast<int>(tool)==int(id-CmdPencil);
        if(id>=extras::FirstPreset&&id<=extras::LastPreset)checked=(id==shapePreset);
        if(id==extras::Toolbar)checked=toolbarVisible;
        if(id==extras::AutoToolbar)checked=!toolbarVisible;
        if(id==extras::StatusBar)checked=statusVisible;
        if(id==extras::FullScreen)checked=fullScreen;
        if(id==extras::ImagePreview)checked=navigator.GetSafeHwnd()!=nullptr;
        if(id==extras::ThemeSystem)checked=appTheme==AppTheme::System;
        if(id==extras::ThemeLight)checked=appTheme==AppTheme::Light;
        if(id==extras::ThemeDark)checked=appTheme==AppTheme::Dark;
        if(id>=CmdRoundBrush&&id<=CmdWatercolor)checked=brushType==int(id-CmdRoundBrush);
        if(id>=CmdSize1&&id<=CmdSize32){const int sizes[]={1,3,5,9,16,32};checked=brushSize==sizes[id-CmdSize1];}
        switch(id){
        case CmdUndo:enabled=history.canUndo();break;case CmdRedo:enabled=history.canRedo();break;
        case CmdCut:case CmdCopy:case CmdDelete:case CmdCrop:enabled=selection;break;
        case CmdLayerDelete:enabled=doc.layers.size()>1;break;
        case CmdLayerDown:case CmdLayerMerge:enabled=doc.active>0;break;case CmdLayerUp:enabled=doc.active+1<static_cast<int>(doc.layers.size());break;
        case CmdChecker:checked=checker;break;case CmdDark:checked=dark;break;case CmdGrid:checked=grid;break;case CmdRuler:checked=ruler;break;
        case CmdTransparentSelect:checked=transparentSelect;break;case CmdShapeFill:checked=shapeFill;break;case CmdOutline:checked=outline;break;case CmdLayers:checked=layersVisible&&tool!=Tool::Analysis;break;
        case CmdLayerToggle:checked=doc.layers[doc.active].visible;break;
        }
        if(id&&id!=UINT(-1))SetMenuState(m,id,enabled,checked);
    }
}
