#pragma once
#include "PaintUI.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <memory>

struct AnalysisKey {
    unsigned long long document=0, edit=0, request=0;
    bool operator==(const AnalysisKey& r) const {return document==r.document && edit==r.edit && request==r.request;}
};
class AnalysisWorker {
public:
    ~AnalysisWorker();
    void Start(HWND window);
    void Submit(const paint::Document& doc,paint::Rect roi,AnalysisKey key);
    void Cancel();
    void Stop();
    bool Take(AnalysisKey key,paint::Histogram& result,bool* failed=nullptr);
private:
    struct Request { paint::Document doc; paint::Rect rect; AnalysisKey key; unsigned long long ticket; };
    void Run();
    HWND target=nullptr;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    std::unique_ptr<Request> pending;
    paint::Histogram histogram{};
    AnalysisKey resultKey{};
    bool ready=false,stopping=false,failed=false;
    std::atomic<unsigned long long> ticket{0};
};
class PaintPanel : public CWnd {
public:
    bool dark=false;
    int dpi=96;
    paint::Rect roi{};
    paint::Histogram histogram{};
    bool ready=false,failed=false;
    bool HandleKey(WPARAM key);
    void UpdateAccessibleName();
protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) {return TRUE;}
    afx_msg void OnMouseMove(UINT,CPoint);
    afx_msg void OnLButtonDown(UINT,CPoint);
    afx_msg void OnSize(UINT,int,int);
    afx_msg void OnVScroll(UINT,UINT,CScrollBar*);
    afx_msg BOOL OnMouseWheel(UINT,short,CPoint);
    afx_msg LRESULT OnMouseLeave(WPARAM,LPARAM);
    DECLARE_MESSAGE_MAP()
private:
    int hoverChannel=-1,hoverBin=-1;
    int scrollY=0;
    CRect charts[4]{};
};
