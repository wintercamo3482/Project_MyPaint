#pragma once
#include <afxwin.h>

enum class AppTheme { System, Light, Dark };
class CMyPaintDlg;

class PaintNavigator : public CWnd {
public:
    void Toggle(CMyPaintDlg& editor);
protected:
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT, int, int);
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnGetMinMaxInfo(MINMAXINFO*);
    afx_msg LRESULT OnDpi(WPARAM,LPARAM);
    DECLARE_MESSAGE_MAP()
private:
    CMyPaintDlg* owner=nullptr;
    int dpi=96;
};
