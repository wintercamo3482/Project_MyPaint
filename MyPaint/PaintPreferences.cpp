#include "pch.h"
#include "MyPaintDlg.h"
#include <dwmapi.h>
#include <roapi.h>
#include <windows.ui.viewmanagement.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <cmath>

#pragma comment(lib,"dwmapi.lib")
#pragma comment(lib,"runtimeobject.lib")

namespace {
bool lightColor(BYTE r,BYTE g,BYTE b)
{
    return 5 * g + 2 * r + b > 8 * 128;
}

bool systemIsDark()
{
    // The foreground is light on a dark app surface. The system window color
    // supplies a fallback when Windows Runtime activation isn't available.
    const COLORREF fallback=GetSysColor(COLOR_WINDOWTEXT);
    bool result=lightColor(GetRValue(fallback),GetGValue(fallback),GetBValue(fallback));
    HRESULT initialized=RoInitialize(RO_INIT_SINGLETHREADED);
    if(FAILED(initialized))return result;
    {
        namespace view=ABI::Windows::UI::ViewManagement;
        Microsoft::WRL::ComPtr<IInspectable> instance;
        Microsoft::WRL::ComPtr<view::IUISettings3> settings;
        Microsoft::WRL::Wrappers::HStringReference name(RuntimeClass_Windows_UI_ViewManagement_UISettings);
        ABI::Windows::UI::Color foreground{};
        if(SUCCEEDED(RoActivateInstance(name.Get(),&instance))&&SUCCEEDED(instance.As(&settings))&&
           SUCCEEDED(settings->GetColorValue(view::UIColorType_Foreground,&foreground)))
            result=lightColor(foreground.R,foreground.G,foreground.B);
    }
    RoUninitialize();
    return result;
}

void titleTheme(HWND window,bool dark)
{
    BOOL enabled=dark;
    DwmSetWindowAttribute(window,20,&enabled,sizeof(enabled));
}

class CanvasPropertiesDialog : public CDialogEx {
public:
    CanvasPropertiesDialog(CMyPaintDlg& editor,const CString& path)
        : CDialogEx(121,&editor), width(editor.doc.width()),height(editor.doc.height()),owner(editor),file(path) {}
    int width,height;
private:
    CMyPaintDlg& owner;
    CString file;
    CStatic summary,unitLabel;
    CComboBox units;
    int unit=0;
    CRect rect(int x,int y,int w,int h) const {
        CRect r(x,y,x+w,y+h);
        ::MapDialogRect(m_hWnd,&r);
        return r;
    }
    void position(UINT id,int x,int y,int w,int h) {
        GetDlgItem(id)->MoveWindow(rect(x,y,w,h));
    }
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        SetWindowText(L"이미지 속성");
        CRect window,client;GetWindowRect(window);GetClientRect(client);
        CRect desired=rect(0,0,258,149);
        SetWindowPos(nullptr,0,0,desired.Width()+window.Width()-client.Width(),
                     desired.Height()+window.Height()-client.Height(),SWP_NOMOVE|SWP_NOZORDER);
        CString details;
        size_t visible=std::count_if(owner.doc.layers.begin(),owner.doc.layers.end(),
                                      [](const paint::Layer& layer){return layer.visible;});
        details.Format(L"%d × %d px   ·   %llu 픽셀\r\n레이어 %zu개 (표시 %zu개)   ·   RGBA 32비트",
                       width,height,static_cast<unsigned long long>(width)*height,owner.doc.layers.size(),visible);
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if(!file.IsEmpty()&&GetFileAttributesExW(file,GetFileExInfoStandard,&data)){
            ULARGE_INTEGER bytes{};bytes.LowPart=data.nFileSizeLow;bytes.HighPart=data.nFileSizeHigh;
            CString size;size.Format(L"\r\n저장된 파일 크기  %llu 바이트",bytes.QuadPart);details+=size;
        }
        summary.Create(details,WS_CHILD|WS_VISIBLE,rect(10,6,238,36),this);
        unitLabel.Create(L"표시 단위(&U)",WS_CHILD|WS_VISIBLE,rect(10,47,62,12),this);
        units.Create(WS_VISIBLE|WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,rect(78,44,169,62),this,1230);
        units.AddString(L"픽셀");units.AddString(L"인치 (96 px/in)");units.AddString(L"센티미터 (96 px/in)");
        units.SetCurSel(0);
        for(CWnd* c : {static_cast<CWnd*>(&summary),static_cast<CWnd*>(&unitLabel),static_cast<CWnd*>(&units)})
            c->SetFont(GetFont());
        position(1211,10,70,65,14);position(1212,78,68,169,16);
        position(1213,10,94,65,14);position(1214,78,92,169,16);
        position(IDOK,138,122,52,18);position(IDCANCEL,195,122,52,18);
        SetDlgItemText(1211,L"너비(&W)");SetDlgItemText(1213,L"높이(&H)");
        SetDlgItemText(IDOK,L"확인");SetDlgItemText(IDCANCEL,L"취소");
        display();
        static_cast<CEdit*>(GetDlgItem(1212))->SetSel(0,-1);
        GetDlgItem(1212)->SetFocus();CenterWindow();
        titleTheme(m_hWnd,owner.dark);
        return FALSE;
    }
    double pixelsPerUnit() const {return unit==1?96.0:unit==2?96.0/2.54:1.0;}
    void display() {
        auto set=[&](UINT id,int pixels){
            CString s;if(unit==0)s.Format(L"%d",pixels);else s.Format(L"%.4f",pixels/pixelsPerUnit());
            SetDlgItemText(id,s);
        };
        set(1212,width);set(1214,height);
    }
    bool read(UINT id,int& value) const {
        CString s;GetDlgItemText(id,s);s.Trim();
        wchar_t* end=nullptr;
        double n=wcstod(s,&end)*pixelsPerUnit();
        if(end==s.GetString()||*end||!std::isfinite(n)||n<0.5||n>=65535.5||
           (unit==0 && n!=std::floor(n)))return false;
        value=static_cast<int>(std::lround(n));return true;
    }
    bool capture() {
        int w=0,h=0;
        if(!read(1212,w)||!read(1214,h)||!paint::Raster::validSize(w,h)){
            MessageBox(L"지원하는 크기를 입력하세요. 각 변은 1~65,535픽셀이며 총 면적은 268,435,456픽셀 이내여야 합니다.",
                       L"이미지 속성",MB_ICONWARNING);return false;
        }
        width=w;height=h;return true;
    }
    BOOL OnCommand(WPARAM w,LPARAM l) override {
        if(LOWORD(w)==1230 && HIWORD(w)==CBN_SELCHANGE){
            if(capture()){unit=units.GetCurSel();display();}else units.SetCurSel(unit);
            return TRUE;
        }
        return CDialogEx::OnCommand(w,l);
    }
    void OnOK() override {if(capture())CDialogEx::OnOK();}
};

BYTE compositeByte(BYTE channel,BYTE alpha,BYTE background)
{
    return static_cast<BYTE>((channel*alpha+background*(255-alpha)+127)/255);
}
}

void CMyPaintDlg::EditImageProperties()
{
    CanvasPropertiesDialog dialog(*this,filename);
    if(dialog.DoModal()==IDOK)ResizeCanvas(dialog.width,dialog.height);
}

void CMyPaintDlg::SetAppTheme(AppTheme mode)
{
    appTheme=mode;
    dark=mode==AppTheme::System?systemIsDark():mode==AppTheme::Dark;
    titleTheme(m_hWnd,dark);
    if(navigator.GetSafeHwnd()){titleTheme(navigator.m_hWnd,dark);navigator.Invalidate(FALSE);}
    Theme();
}

void CMyPaintDlg::OnSettingChange(UINT flags,LPCTSTR area)
{
    CDialogEx::OnSettingChange(flags,area);
    if(initialized&&!closing&&appTheme==AppTheme::System)SetAppTheme(appTheme);
}

BEGIN_MESSAGE_MAP(PaintNavigator,CWnd)
    ON_WM_PAINT()
    ON_WM_SIZE()
    ON_WM_ERASEBKGND()
    ON_WM_GETMINMAXINFO()
    ON_MESSAGE(WM_DPICHANGED,&PaintNavigator::OnDpi)
END_MESSAGE_MAP()

void PaintNavigator::Toggle(CMyPaintDlg& editor)
{
    if(GetSafeHwnd()){DestroyWindow();return;}
    owner=&editor;dpi=owner->dpi;
    CRect main;owner->GetWindowRect(main);
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if(!GetMonitorInfo(MonitorFromWindow(owner->m_hWnd,MONITOR_DEFAULTTONEAREST),&monitor))return;
    CRect work=monitor.rcWork;
    int width=(std::min)(editor.Px(320),work.Width()),height=(std::min)(editor.Px(230),work.Height());
    int x=Bounded(main.right-width-editor.Px(18),work.left,work.right-width);
    int y=Bounded(main.top+editor.Px(145),work.top,work.bottom-height);
    auto cls=AfxRegisterWndClass(CS_HREDRAW|CS_VREDRAW,::LoadCursor(nullptr,IDC_ARROW),nullptr,nullptr);
    if(!CreateEx(WS_EX_TOOLWINDOW,cls,L"이미지 미리 보기",WS_POPUP|WS_CAPTION|WS_THICKFRAME|WS_SYSMENU,
                 CRect(CPoint(x,y),CSize(width,height)),owner,0)){
        editor.ReportFailure();return;
    }
    titleTheme(m_hWnd,editor.dark);
    ShowWindow(SW_SHOWNOACTIVATE);
}

void PaintNavigator::OnGetMinMaxInfo(MINMAXINFO* sizes)
{
    CWnd::OnGetMinMaxInfo(sizes);
    sizes->ptMinTrackSize={MulDiv(150,dpi,96),MulDiv(110,dpi,96)};
}

LRESULT PaintNavigator::OnDpi(WPARAM w,LPARAM l)
{
    dpi=LOWORD(w);
    const RECT& bounds=*reinterpret_cast<RECT*>(l);
    SetWindowPos(nullptr,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOZORDER|SWP_NOACTIVATE);
    Invalidate(FALSE);return 0;
}

void PaintNavigator::OnSize(UINT type,int cx,int cy)
{
    CWnd::OnSize(type,cx,cy);Invalidate(FALSE);
}

void PaintNavigator::OnPaint()
{
    CPaintDC dc(this);
    CRect client;GetClientRect(client);
    const COLORREF surface=owner->dark?RGB(34,43,47):RGB(225,232,229);
    CRect area=client;
    area.DeflateRect(MulDiv(8,dpi,96),MulDiv(8,dpi,96));
    if(area.IsRectEmpty()){dc.FillSolidRect(client,surface);return;}
    const auto& doc=owner->doc;
    const double scale=(std::min)(area.Width()/double(doc.width()),area.Height()/double(doc.height()));
    const int w=(std::max)(1,int(std::lround(doc.width()*scale))),h=(std::max)(1,int(std::lround(doc.height()*scale)));
    const int ox=area.left+(area.Width()-w)/2,oy=area.top+(area.Height()-h)/2;
    const int saved=dc.SaveDC();
    dc.ExcludeClipRect(ox,oy,ox+w,oy+h);dc.FillSolidRect(client,surface);dc.RestoreDC(saved);
    const int checkerSize=(std::max)(1,MulDiv(8,dpi,96));
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(info.bmiHeader);
    info.bmiHeader.biWidth=w;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    try{
        std::vector<RGBQUAD> band(size_t(w)*16);
        std::vector<paint::Pixel> sampled(w);
        int previous=-1;
        for(int top=0;top<h;top+=16){
            const int rows=(std::min)(16,h-top);
            for(int i=0;i<rows;++i){
                const int y=top+i;
                const int sy=int((std::int64_t(y)*2+1)*doc.height()/(2*h));
                if(sy!=previous){
                    for(int x=0;x<w;++x){
                        int sx=int((std::int64_t(x)*2+1)*doc.width()/(2*w));
                        sampled[x]=doc.composite(sx,sy);
                    }
                    previous=sy;
                }
                for(int x=0;x<w;++x){
                    const paint::Pixel p=sampled[x];
                    BYTE bg=((x/checkerSize+y/checkerSize)&1)?200:244;
                    band[size_t(i)*w+x]={compositeByte(p.b,p.a,bg),compositeByte(p.g,p.a,bg),compositeByte(p.r,p.a,bg),0};
                }
            }
            info.bmiHeader.biHeight=-rows;
            ::SetDIBitsToDevice(dc,ox,oy+top,w,rows,0,0,0,rows,band.data(),&info,DIB_RGB_COLORS);
        }
    }catch(const std::bad_alloc&){
        dc.SetTextColor(owner->dark?RGB(238,238,238):RGB(32,35,34));dc.SetBkMode(TRANSPARENT);
        dc.DrawText(L"미리 보기에 필요한 메모리가 부족합니다.",area,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
}
