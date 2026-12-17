#pragma once
#include "PaintUI.h"
#include "PaintFrameBuffer.h"
#include <vector>
#ifdef MYPAINT_PAINT_DIAGNOSTICS
struct CanvasPaintSample {
    CRect clip{};
    std::uint64_t document=0;
    int width=0,height=0;
    LONGLONG start=0,composed=0,presented=0;
    bool failed=false;
};
struct CanvasPaintStats {
    std::uint64_t paints=0,erases=0,allocations=0,completions=0,presents=0,failures=0,fallbacks=0,fullRenders=0,partialRenders=0;
    CRect lastClip{};
    LONGLONG lastStart=0,lastComposed=0,lastPresented=0;
    std::array<CanvasPaintSample,256> samples{};
};
#endif
class CMyPaintDlg;
class PaintCanvas : public CWnd {
public:
    CMyPaintDlg* owner=nullptr;
    paint::Rect roi{},selection{};
    std::vector<CPoint> polygon;
    double zoom=1;
    CPoint ToImage(CPoint) const;
    CPoint ToView(CPoint) const;
    CRect Viewport() const {return viewport;}
    bool GesturePaintPending() const {return boundedPaint;}
#ifdef MYPAINT_PAINT_DIAGNOSTICS
    const CanvasPaintStats& PaintStats() const {return counters;}
    void FailNextPaint() {injectFailure=true;}
#endif
    void Reset(bool resetZoom=true);
    void ZoomAt(double,CPoint);
    void Reflow();
    void Cancel(bool clear=true);
    void SelectAll();
    bool Selected(int x,int y) const;
    bool FinishPolygon();
    void ClearSelection();
    bool ActiveGesture() const { return drag!=Drag::None; }
    bool HandleKey(UINT message,WPARAM key,LPARAM flags);
    bool EditingText() const {return inlineText.GetSafeHwnd()!=nullptr;}
    HWND TextWindow() const {return inlineText.GetSafeHwnd();}
    void FinishText(bool apply);
protected:
    LRESULT WindowProc(UINT,WPARAM,LPARAM) override;
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*);
    afx_msg void OnSize(UINT,int,int);
    afx_msg void OnHScroll(UINT,UINT,CScrollBar*);
    afx_msg void OnVScroll(UINT,UINT,CScrollBar*);
    afx_msg BOOL OnMouseWheel(UINT,short,CPoint);
    afx_msg void OnLButtonDown(UINT,CPoint);
    afx_msg void OnLButtonUp(UINT,CPoint);
    afx_msg void OnRButtonDown(UINT,CPoint);
    afx_msg void OnRButtonUp(UINT,CPoint);
    afx_msg void OnMButtonDown(UINT,CPoint);
    afx_msg void OnMButtonUp(UINT,CPoint);
    afx_msg void OnMouseMove(UINT,CPoint);
    afx_msg void OnCaptureChanged(CWnd*);
    afx_msg BOOL OnSetCursor(CWnd*,UINT,UINT);
    DECLARE_MESSAGE_MAP()
private:
    enum class Drag { None, Stroke, Shape, Curve, Roi, MoveRoi, ResizeRoi, Select, Lasso, MoveSelection, Pan, ResizeCanvas, HThumb, VThumb };
    Drag drag=Drag::None;
    CPoint start{},last{},cursor{},panStart{},offset{},originalOffset{},curveStart{},curveEnd{};
    int handle=-1;
    bool curvePending=false;
    bool keyboardCursor=false,keyboardDown=false;
    CPoint keyPoint{};
    paint::Raster strokeBase;
    CEdit inlineText;
    CFont inlineFont;
    CPoint textAt{};
    paint::Pixel textColor{};
    int textWidth=0;
    void StartText(CPoint,paint::Pixel);
    paint::Rect original{};
    paint::Pixel color{};
    std::vector<CPoint> path;
    std::vector<CPoint> previousPolygon;
    std::vector<CPoint> sketch;
    unsigned noise=1;
    PaintFrameBuffer front,stage;
    std::uint64_t documentEpoch=1,frontEpoch=0;
    std::vector<int> columns;
    std::vector<paint::Pixel> samples;
    CRect viewport{},horizontalBar{},verticalBar{};
    CRect strokeDamage{};
    CPoint origin{},scrollLimit{};
    double layoutScale=0;
    bool boundedPaint=false,trackingMouse=false;
    UINT_PTR selectionTimer=0,recoveryTimer=0;
    unsigned dashPhase=0,retries=0;
    void SelectionBorder(CDC&,const CRect&) const;
    void Arrange(const CPoint* zoomAnchor=nullptr);
    void PaintRegion(const CRect&);
    void Fallback(CDC&,const CRect&);
    void DamageOverlay();
    void DamageBox(CRect,bool outlineOnly);
    void DrawBars(CDC&);
    CRect Thumb(bool horizontal) const;
    bool BeginScroll(CPoint);
#ifdef MYPAINT_PAINT_DIAGNOSTICS
    CanvasPaintStats counters;
    bool injectFailure=false;
#endif
    int Margin() const;
    double Scale() const;
    CRect Box(paint::Rect r) const;
    CRect Grip(int index) const;
    void Scroll(bool horizontal,UINT code);
    void Down(CPoint,bool secondary);
    void Up(CPoint);
    void UpdateDrag(CPoint);
    void Stroke(CPoint,CPoint);
    void Stamp(CPoint);
    void Fill(CPoint);
    void Shape(CPoint,CPoint,CPoint,bool);
    void MoveSelection(CPoint);
    void Overlay(CDC&);
};
