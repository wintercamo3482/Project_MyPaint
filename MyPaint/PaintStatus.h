#pragma once
#include <afxcmn.h>
#include <afxwin.h>

class CMyPaintDlg;
class PaintStatus : public CWnd {
public:
    BOOL CreateBar(CMyPaintDlg& dialog);
    void Update(CMyPaintDlg& dialog,const CString& message);
protected:
    BOOL PreTranslateMessage(MSG*) override;
    BOOL OnCommand(WPARAM,LPARAM) override;
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*);
    afx_msg void OnSize(UINT,int,int);
    afx_msg void OnDrawItem(int,LPDRAWITEMSTRUCT);
    afx_msg HBRUSH OnCtlColor(CDC*,CWnd*,UINT);
    afx_msg void OnHScroll(UINT,UINT,CScrollBar*);
    afx_msg void OnTrackDraw(NMHDR*,LRESULT*);
    DECLARE_MESSAGE_MAP()
private:
    CMyPaintDlg* owner=nullptr;
    CEdit percent;
    CSliderCtrl slider;
    CButton minus,plus,fit;
    CBrush background;
    CFont font;
    CRect fields[3]{};
    CString labels[3],displayZoom;
    COLORREF surface=0,ink=0,line=0,accent=0;
    int dpi=0;
    bool dark=false;
    void Arrange();
    void Commit();
    void SetZoom(double);
};
