#include "pch.h"
#include "MyPaintDlg.h"
#include "PaintIO.h"
#include "PaintClipboard.h"
#include "PaintProject.h"
#include <afxdlgs.h>

namespace {
class BrushSettings : public CDialog {
public:
    BrushSettings(CWnd* owner,int width,int opacity):CDialog(122,owner),width(width),opacity(opacity){}
    int width,opacity;
private:
    BOOL OnInitDialog() override {
        CDialog::OnInitDialog();
        SendDlgItemMessage(1221,TBM_SETRANGE,TRUE,MAKELONG(1,256));
        SendDlgItemMessage(1222,TBM_SETRANGE,TRUE,MAKELONG(0,100));
        SendDlgItemMessage(1221,TBM_SETPOS,TRUE,width);
        SendDlgItemMessage(1222,TBM_SETPOS,TRUE,opacity);
        labels();
        return TRUE;
    }
    void labels() {
        width=int(SendDlgItemMessage(1221,TBM_GETPOS));
        opacity=int(SendDlgItemMessage(1222,TBM_GETPOS));
        CString value;value.Format(L"%d px",width);SetDlgItemText(1223,value);
        value.Format(L"%d%%",opacity);SetDlgItemText(1224,value);
    }
    afx_msg void OnHScroll(UINT code,UINT pos,CScrollBar* bar){CDialog::OnHScroll(code,pos,bar);labels();}
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(BrushSettings,CDialog)
    ON_WM_HSCROLL()
END_MESSAGE_MAP()
}

void CMyPaintDlg::RememberFile(const CString& path)
{
    if(!recentMenu || path.IsEmpty())return;
    recentFiles.erase(std::remove_if(recentFiles.begin(),recentFiles.end(),[&](const CString& p){
        return p.CompareNoCase(path)==0;
    }),recentFiles.end());
    recentFiles.insert(recentFiles.begin(),path);
    if(recentFiles.size()>8)recentFiles.pop_back();
    while(recentMenu->GetMenuItemCount())recentMenu->DeleteMenu(0,MF_BYPOSITION);
    for(size_t i=0;i<recentFiles.size();++i){
        CString label=recentFiles[i].Mid(recentFiles[i].ReverseFind(L'\\')+1);
        label.Replace(L"&",L"&&");
        recentMenu->AppendMenu(MF_STRING,extras::FirstRecent+i,label);
    }
}

bool CMyPaintDlg::SaveLayerProject(const CString& path)
{
    std::wstring message;
    if(!paint::SaveProject(path,doc,message)){MessageBox(message.c_str(),L"프로젝트 저장",MB_ICONERROR);return false;}
    filename=path;RememberFile(path);history.markSaved();UpdateTitle();SetStatus(L"레이어 프로젝트를 저장했습니다.");return true;
}

void CMyPaintDlg::ExtendedCommand(UINT id)
{
    canvas.FinishText(true);
    if(canvas.ActiveGesture())canvas.Cancel(false);
    if(id>=extras::FirstPreset&&id<=extras::LastPreset){
        SelectTool(Tool::Preset);shapePreset=id;
        SetStatus(id==extras::Polygon?L"꼭짓점을 클릭하고 더블클릭 또는 Enter로 완성하세요.":extras::PresetName(id));return;
    }
    if(id>=extras::FirstRecent&&id<=extras::LastRecent){
        const size_t i=id-extras::FirstRecent;
        if(i<recentFiles.size()){
            const CString path=recentFiles[i];
            if(CanReplace())Open(path);
        }
        return;
    }
    switch(id){
    case extras::ImagePreview:navigator.Toggle(*this);break;
    case extras::ThemeSystem:SetAppTheme(AppTheme::System);break;
    case extras::ThemeLight:SetAppTheme(AppTheme::Light);break;
    case extras::ThemeDark:SetAppTheme(AppTheme::Dark);break;
    case extras::Share:share.Show(*this,doc);break;
    case extras::Wallpaper:ChooseWallpaper(*this,doc);break;
    case extras::SaveProject:{
        CString hint=filename.IsEmpty()?L"그림.mypaint":filename;
        if(hint.Right(8).CompareNoCase(L".mypaint")){
            int dot=hint.ReverseFind(L'.');if(dot>hint.ReverseFind(L'\\'))hint=hint.Left(dot);
            hint+=L".mypaint";
        }
        CFileDialog dlg(FALSE,L"mypaint",hint,OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST,
                        L"MyPaint 레이어 프로젝트|*.mypaint||",this,0,FALSE);
        if(dlg.DoModal()==IDOK)SaveLayerProject(dlg.GetPathName());break;
    }
    case extras::ImportLayer:{
        CFileDialog dlg(TRUE,nullptr,nullptr,OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR,
                        L"이미지|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff|모든 파일|*.*||",this,0,FALSE);
        if(dlg.DoModal()!=IDOK)break;
        paint::Raster raster;std::wstring error;
        if(!paint::LoadImageFile(dlg.GetPathName(),raster,error)){MessageBox(error.c_str(),L"가져오기",MB_ICONWARNING);break;}
        InsertRaster(std::move(raster),L"가져온 그림");
        if(!error.empty())SetStatus(error.c_str());
        break;
    }
    case extras::CopyVisible:{
        const auto r=canvas.selection.empty()?paint::Rect{0,0,doc.width(),doc.height()}:canvas.selection;
        paint::Raster image(r.width(),r.height());
        std::vector<paint::Pixel> row(r.width());
        for(int y=r.top;y<r.bottom;++y){
            doc.compositeRow(r.left,y,r.width(),row.data());
            if(!canvas.polygon.empty())for(int x=r.left;x<r.right;++x)if(!canvas.Selected(x,y))row[x-r.left]={};
            image.writeRow(0,y-r.top,r.width(),row.data());
        }
        if(!paint::CopyPixels(*this,image))MessageBox(L"그림을 복사할 수 없습니다.",L"복사",MB_ICONWARNING);
        break;
    }
    case extras::StatusBar:statusVisible=!statusVisible;Layout();break;
    case extras::Toolbar:case extras::AutoToolbar:
        toolbarVisible=id==extras::Toolbar;toolbarPeek=false;
        if(toolbarVisible)KillTimer(2101);
        else if(!SetTimer(2101,100,nullptr))toolbarVisible=true;
        Layout();break;
    case extras::BrushSettings:{
        BrushSettings dialog(this,brushSize,opacity);
        if(dialog.DoModal()==IDOK){brushSize=dialog.width;opacity=dialog.opacity;}
        break;
    }
    case extras::FullScreen:{
        if(!fullScreen){
            MONITORINFO monitor{sizeof(MONITORINFO)};
            if(!GetMonitorInfo(MonitorFromWindow(m_hWnd,MONITOR_DEFAULTTONEAREST),&monitor))break;
            GetWindowPlacement(&normalPlacement);normalStyle=GetWindowLongPtr(m_hWnd,GWL_STYLE);
            fullScreen=true;SetWindowLongPtr(m_hWnd,GWL_STYLE,normalStyle&~(WS_CAPTION|WS_THICKFRAME));
            CRect r(monitor.rcMonitor);SetWindowPos(nullptr,r.left,r.top,r.Width(),r.Height(),SWP_NOZORDER|SWP_FRAMECHANGED);
        }else{
            fullScreen=false;SetWindowLongPtr(m_hWnd,GWL_STYLE,normalStyle);SetWindowPlacement(&normalPlacement);
            SetWindowPos(nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
        }
        Layout();canvas.SetFocus();break;
    }
    }
}
