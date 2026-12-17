#pragma once
#include <afxdialogex.h>
#include "PaintCanvas.h"
#include "PaintPanel.h"
#include "PaintShell.h"
#include "PaintStatus.h"
#include "PaintPreferences.h"
#include <memory>

class CMyPaintDlg : public CDialogEx {
public:
    explicit CMyPaintDlg(CWnd* parent=nullptr);
    paint::Document doc;
    paint::History history;
    Tool tool=Tool::Pencil;
    UINT shapePreset=0;
    bool statusVisible=true, toolbarVisible=true, fullScreen=false;
    bool toolbarPeek=false;
    int toolbarHeight=0;
    ULONGLONG toolbarLastHover=0;
    WINDOWPLACEMENT normalPlacement{sizeof(WINDOWPLACEMENT)};
    LONG_PTR normalStyle=0;
    paint::Pixel primary{31,50,61,255},secondary{255,255,255,255};
    bool dark=false,checker=true,grid=false,ruler=false,layersVisible=false;
    bool outline=true,shapeFill=false,transparentSelect=false;
    int brushSize=3,brushType=0,dpi=96,opacity=100;
    LOGFONT textFont{};
    PaintCanvas canvas;
    void BeginEdit();
    void Changed();
    void EndEdit(bool commit=true);
    void Refresh(bool reanalyze=true);
    void UpdateROI(bool submit);
    void SetStatus(const CString& value);
    void UpdateStatus();
    void PutText(CPoint point,paint::Pixel color,const CString& text,int width);
    void RunCommand(UINT id);
    void ReportFailure();
    void ResizeCanvas(int width,int height);
    int Px(int n) const { return MulDiv(n,dpi,96); }
protected:
    BOOL OnInitDialog() override;
    BOOL PreTranslateMessage(MSG*) override;
    BOOL OnCommand(WPARAM,LPARAM) override;
    void OnOK() override {}
    void OnCancel() override {canvas.Cancel();}
    afx_msg void OnClose();
    afx_msg void OnDestroy();
    afx_msg void OnSize(UINT,int,int);
    afx_msg void OnTimer(UINT_PTR);
    afx_msg void OnPaint();
    afx_msg void OnGetMinMaxInfo(MINMAXINFO*);
    afx_msg void OnDrawItem(int,LPDRAWITEMSTRUCT);
    afx_msg void OnInitMenuPopup(CMenu*,UINT,BOOL);
    afx_msg BOOL OnEraseBkgnd(CDC*);
    afx_msg void OnMeasureItem(int,LPMEASUREITEMSTRUCT);
    afx_msg LRESULT OnAnalysis(WPARAM,LPARAM);
    afx_msg LRESULT OnDpi(WPARAM,LPARAM);
    afx_msg HBRUSH OnCtlColor(CDC*,CWnd*,UINT);
    DECLARE_MESSAGE_MAP()
private:
    struct Button {
        std::unique_ptr<CButton> ctrl;
        UINT command;
        CString label;
        unsigned long long appearance=~0ULL;
    };
    struct Group { CRect bounds; CString name; };
    std::vector<Button> buttons;
    std::vector<Group> ribbonGroups;
    PaintStatus statusStrip;
    bool popupActive=false, altFocus=false;
    int ribbonTop=0;
    void CreateRibbon();
    int LayoutRibbon(int width);
    void DrawRibbon(CDC& dc);
    bool RibbonKey(MSG*);
    bool OpenRibbonMenu(UINT);
    void RefreshRibbon();
    static void Place(CWnd&,const CRect&,bool);
    CMenu menu;
    std::vector<std::unique_ptr<CMenu>> popups;
    CFont uiFont;
    CBrush surface;
    CToolTipCtrl tips;
    CListBox layerList;
    PaintPanel panel;
    AnalysisWorker worker;
    PaintShare share;
    PaintNavigator navigator;
    AppTheme appTheme=AppTheme::System;
    void SetAppTheme(AppTheme);
    void EditImageProperties();
    afx_msg void OnSettingChange(UINT,LPCTSTR);
    AnalysisKey key{};
    std::unique_ptr<paint::Document> before;
    bool changed=false,initialized=false,closing=false,wasMinimized=false;
    CString filename,status;
    CRect layerCaption{};
    void CreateCommands();
    void Layout();
    void Theme();
    void UpdateTitle();
    void SelectTool(Tool);
    bool CanReplace();
    bool Save(bool choose);
    void Open(const CString&);
    void NewDocument(paint::Document,const CString&);
    void ClipboardCopy(bool cut);
    void ClipboardPaste();
    void InsertRaster(paint::Raster, const CString&);
    void ExtendedCommand(UINT);
    bool SaveLayerProject(const CString&);
    void RememberFile(const CString&);
    CMenu* recentMenu=nullptr;
    std::vector<CString> recentFiles;
    void ClearSelected();
    void Transform(UINT);
    void LayerCommand(UINT);
    bool Prompt(const CString&,const CString&,CString&,const CString& label2=L"",CString* value2=nullptr);
    void ResizeOrSkew(bool);
    void SetMenuState(CMenu*,UINT,bool,bool);
};
