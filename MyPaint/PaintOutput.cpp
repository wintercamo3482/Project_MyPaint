#include "pch.h"
#include "PaintOutput.h"
#include <afxdlgs.h>
#include <algorithm>
#include <cmath>
#include <commdlg.h>
#include <deque>
#include <vector>

namespace paint {
namespace {
struct Page {
    // Page setup's paper size and margins are in hundredths of a millimetre.
    POINT paper{21000,29700};
    RECT margins{1500,1500,1500,1500};
    HGLOBAL mode=nullptr, names=nullptr;
    ~Page() {
        if (mode) ::GlobalFree(mode);
        if (names) ::GlobalFree(names);
    }
};
Page& settings() { static Page page; return page; }

CRect fit(int width,int height,CRect bounds)
{
    if (bounds.IsRectEmpty() || width <= 0 || height <= 0) return {};
    const double scale=(std::min)(bounds.Width()/double(width),bounds.Height()/double(height));
    const int w=(std::max)(1,int(std::lround(width*scale)));
    const int h=(std::max)(1,int(std::lround(height*scale)));
    const CPoint corner(bounds.left+(bounds.Width()-w)/2,bounds.top+(bounds.Height()-h)/2);
    return CRect(corner,CSize(w,h));
}

// Composite into small top-down BGRX bands. Paper is white, including behind transparent pixels.
bool drawDocument(HDC dc, const Document& doc, CRect bounds)
{
    const CRect image=fit(doc.width(),doc.height(),bounds);
    if (image.IsRectEmpty()) return false;
    const int columns=(std::min)(image.Width(),doc.width());
    const int rows=(std::min)(image.Height(),doc.height());
    std::vector<RGBQUAD> pixels(size_t(columns)*16);
    std::vector<Pixel> source(doc.width());
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(info.bmiHeader);
    info.bmiHeader.biWidth=columns;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    info.bmiHeader.biCompression=BI_RGB;
    const auto flatten=[](BYTE c,BYTE a) { return BYTE((unsigned(c)*a+255u*(255-a)+127)/255); };
    for (int first=0;first<rows;first+=16) {
        const int n=(std::min)(16,rows-first);
        for (int line=0;line<n;++line) {
            const int y=int(std::int64_t(first+line)*doc.height()/rows);
            doc.compositeRow(0,y,doc.width(),source.data());
            auto* dest=pixels.data()+size_t(line)*columns;
            for (int x=0;x<columns;++x) {
                const Pixel p=source[size_t(x)*doc.width()/columns];
                dest[x]={flatten(p.b,p.a),flatten(p.g,p.a),flatten(p.r,p.a),0};
            }
        }
        const int top=MulDiv(first,image.Height(),rows), bottom=MulDiv(first+n,image.Height(),rows);
        info.bmiHeader.biHeight=-n;
        if (::StretchDIBits(dc,image.left,image.top+top,image.Width(),bottom-top,0,0,columns,n,
                            pixels.data(),&info,DIB_RGB_COLORS,SRCCOPY)==GDI_ERROR) return false;
    }
    return true;
}

class Preview : public CDialog {
public:
    explicit Preview(const Document& image) : doc(image) {}
private:
    const Document& doc;
    CButton printButton, closeButton;
    BOOL OnInitDialog() override {
        CDialog::OnInitDialog();
        SetWindowTextW(L"MyPaint · 인쇄 미리 보기");
        printButton.Create(L"인쇄(&P)…",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_DEFPUSHBUTTON,CRect{},this,IDOK);
        closeButton.Create(L"닫기",WS_CHILD|WS_VISIBLE|WS_TABSTOP,CRect{},this,IDCANCEL);
        CFont* font=CFont::FromHandle(static_cast<HFONT>(::GetStockObject(DEFAULT_GUI_FONT)));
        printButton.SetFont(font); closeButton.SetFont(font);
        CRect client; GetClientRect(client); layout(client.Width(),client.Height());
        CenterWindow();
        return TRUE;
    }
    void layout(int w,int h) {
        if (!printButton.GetSafeHwnd()) return;
        printButton.MoveWindow((std::max)(4,w-180),h-36,80,28);
        closeButton.MoveWindow((std::max)(90,w-92),h-36,80,28);
        Invalidate(FALSE);
    }
    afx_msg void OnSize(UINT type,int w,int h) { CDialog::OnSize(type,w,h); layout(w,h); }
    afx_msg void OnPaint() {
        CPaintDC dc(this);
        CRect area; GetClientRect(area);
        dc.FillSolidRect(area,RGB(225,231,233));
        area.DeflateRect(16,14,16,48);
        const auto& page=settings();
        const CRect paper=fit(page.paper.x,page.paper.y,area);
        if (paper.IsRectEmpty()) return;
        CRect shadow=paper; shadow.OffsetRect(2,3); dc.FillSolidRect(shadow,RGB(192,199,202));
        dc.FillSolidRect(paper,RGB(255,255,255));
        CRect content=paper;
        content.DeflateRect(MulDiv(page.margins.left,paper.Width(),page.paper.x),
                            MulDiv(page.margins.top,paper.Height(),page.paper.y),
                            MulDiv(page.margins.right,paper.Width(),page.paper.x),
                            MulDiv(page.margins.bottom,paper.Height(),page.paper.y));
        try { drawDocument(dc,doc,content); } catch (const std::bad_alloc&) {
            dc.DrawText(L"미리 보기에 필요한 메모리가 부족합니다.",content,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(Preview,CDialog)
    ON_WM_PAINT()
    ON_WM_SIZE()
END_MESSAGE_MAP()
}

void SetupPage(CWnd& owner)
{
    auto& page=settings();
    PAGESETUPDLGW dlg{};
    dlg.lStructSize=sizeof(dlg); dlg.hwndOwner=owner.GetSafeHwnd();
    dlg.hDevMode=page.mode; dlg.hDevNames=page.names;
    dlg.Flags=PSD_INHUNDREDTHSOFMILLIMETERS|PSD_MARGINS;
    dlg.rtMargin=page.margins;
    if (::PageSetupDlgW(&dlg)) {
        page.margins=dlg.rtMargin;
        if (dlg.ptPaperSize.x>0 && dlg.ptPaperSize.y>0) page.paper=dlg.ptPaperSize;
    } else if (::CommDlgExtendedError()) {
        owner.MessageBox(L"페이지 설정을 열 수 없습니다. 설치된 프린터를 확인하세요.",L"MyPaint",MB_ICONINFORMATION);
    }
    page.mode=dlg.hDevMode; page.names=dlg.hDevNames;
}

void PrintImage(CWnd& owner,const Document& doc)
{
    auto& page=settings();
    PRINTDLGW dlg{};
    dlg.lStructSize=sizeof(dlg); dlg.hwndOwner=owner.GetSafeHwnd();
    dlg.hDevMode=page.mode; dlg.hDevNames=page.names;
    dlg.Flags=PD_RETURNDC|PD_NOPAGENUMS|PD_NOSELECTION|PD_USEDEVMODECOPIESANDCOLLATE;
    dlg.nCopies=1;
    const BOOL ready=::PrintDlgW(&dlg);
    page.mode=dlg.hDevMode; page.names=dlg.hDevNames;
    if (!ready || !dlg.hDC) {
        if (dlg.hDC) ::DeleteDC(dlg.hDC);
        if (::CommDlgExtendedError()) owner.MessageBox(L"프린터를 열 수 없습니다.",L"MyPaint",MB_ICONWARNING);
        return;
    }
    HDC dc=dlg.hDC;
    const int dx=GetDeviceCaps(dc,LOGPIXELSX),dy=GetDeviceCaps(dc,LOGPIXELSY);
    const int ox=GetDeviceCaps(dc,PHYSICALOFFSETX),oy=GetDeviceCaps(dc,PHYSICALOFFSETY);
    CRect printable(0,0,GetDeviceCaps(dc,HORZRES),GetDeviceCaps(dc,VERTRES));
    CRect margins(MulDiv(page.margins.left,dx,2540)-ox,MulDiv(page.margins.top,dy,2540)-oy,
                  GetDeviceCaps(dc,PHYSICALWIDTH)-MulDiv(page.margins.right,dx,2540)-ox,
                  GetDeviceCaps(dc,PHYSICALHEIGHT)-MulDiv(page.margins.bottom,dy,2540)-oy);
    CRect bounds; bounds.IntersectRect(printable,margins);
    DOCINFOW job{}; job.cbSize=sizeof(job); job.lpszDocName=L"MyPaint";
    if (dlg.Flags & PD_PRINTTOFILE) job.lpszOutput=L"FILE:";
    const bool started=::StartDocW(dc,&job)>0;
    bool ok=started && ::StartPage(dc)>0;
    if (ok) {
        try { ok=drawDocument(dc,doc,bounds); } catch (const std::bad_alloc&) { ok=false; }
    }
    if (ok) ok=::EndPage(dc)>0 && ::EndDoc(dc)>0;
    if (!ok && started) ::AbortDoc(dc);
    ::DeleteDC(dc);
    if (!ok) owner.MessageBox(L"인쇄를 완료하지 못했습니다.",L"MyPaint",MB_ICONWARNING);
}

void PreviewImage(CWnd& owner,const Document& doc)
{
    // Standard DLGTEMPLATE followed by three zero WORDs for menu, class and title.
    alignas(DWORD) WORD bytes[32]{};
    auto* form=reinterpret_cast<DLGTEMPLATE*>(bytes);
    form->style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN|DS_MODALFRAME;
    form->cx=350; form->cy=270;
    Preview dialog(doc);
    if (dialog.InitModalIndirect(form,&owner) && dialog.DoModal()==IDOK) PrintImage(owner,doc);
}

bool RemoveBackground(Document& doc)
{
    if (doc.active<0 || size_t(doc.active)>=doc.layers.size()) return false;
    auto layer=doc.layers[doc.active].raster;
    const int w=layer.width(),h=layer.height();
    if (w<1 || h<1) return false;
    const Pixel corners[]{layer.get(0,0),layer.get(w-1,0),layer.get(0,h-1),layer.get(w-1,h-1)};
    const auto similar=[](Pixel a,Pixel b) {
        return std::abs(int(a.r)-b.r)<=24 && std::abs(int(a.g)-b.g)<=24 &&
               std::abs(int(a.b)-b.b)<=24 && std::abs(int(a.a)-b.a)<=24;
    };
    Pixel background{}; int votes=0;
    for (auto a : corners) {
        if (!a.a) continue;
        int score=0; for (auto b : corners) if (similar(a,b)) ++score;
        if (score>votes) { votes=score; background=a; }
    }
    if (!votes) return false;
    struct Run { int left,right,y; };
    std::deque<Run> spans;
    bool changed=false;
    auto candidate=[&](int x,int y) { auto p=layer.get(x,y); return p.a && similar(p,background); };
    auto seed=[&](int x,int y) {
        if (!candidate(x,y)) return x;
        int left=x,right=x;
        while (left>0 && candidate(left-1,y)) --left;
        while (right+1<w && candidate(right+1,y)) ++right;
        for (int c=left;c<=right;++c) { auto p=layer.get(c,y); p.a=0; layer.set(c,y,p); }
        spans.push_back({left,right,y}); changed=true; return right;
    };
    for (int x=0;x<w;++x) x=seed(x,0);
    if (h>1) for (int x=0;x<w;++x) x=seed(x,h-1);
    for (int y=1;y<h-1;++y) { seed(0,y); if (w>1) seed(w-1,y); }
    while (!spans.empty()) {
        const Run run=spans.front(); spans.pop_front();
        for (int y : {run.y-1,run.y+1}) {
            if (y<0 || y>=h) continue;
            for (int x=run.left;x<=run.right;++x) x=seed(x,y);
        }
    }
    if (changed) doc.layers[doc.active].raster=std::move(layer);
    return changed;
}
}
