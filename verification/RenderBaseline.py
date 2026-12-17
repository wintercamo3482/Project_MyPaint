"""Instrument a disposable copy of the pre-fix sources for the diagnostic harness."""
import argparse
from pathlib import Path
import shutil

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("original",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    # Always create a new test-only directory.
    source=args.output.resolve()
    if ".work" not in source.parts or source.exists():
        raise ValueError("use a new directory under .work")
    shutil.copytree(args.original,source)
    defs="""struct CanvasPaintStats {
        unsigned long long paints=0,erases=0,allocations=0,completions=0,presents=0,failures=0,fallbacks=0,fullRenders=0,partialRenders=0;
        CRect lastClip{};
        LONGLONG lastStart=0,lastComposed=0,lastPresented=0;
        int afterFill[3]{},afterUpload[3]{};
    };
    inline LONGLONG renderTick(){LARGE_INTEGER q;QueryPerformanceCounter(&q);return q.QuadPart;}
    """
    h=source/"PaintCanvas.h"
    s=h.read_text(encoding="utf-8-sig")
    s=s.replace("class CMyPaintDlg;",defs+"\n#define MYPAINT_RENDER_BASELINE\nclass CMyPaintDlg;")
    coord="    CPoint ToView(CPoint) const;"
    s=s.replace(coord,"")
    s=s.replace("public:","public:\n"+coord+"""
    CanvasPaintStats counters;
    const CanvasPaintStats& PaintStats() const {return counters;}
    bool observeFill=false,excludeDoc=false;
    """,1)
    s=s.replace("OnEraseBkgnd(CDC*) { return TRUE;","OnEraseBkgnd(CDC*) { ++counters.erases;return TRUE;")
    h.write_text(s,encoding="utf-8-sig")
    cpp=source/"PaintCanvas.cpp"
    s=cpp.read_text(encoding="utf-8-sig")
    a=s.index("    dc.FillSolidRect(paint,")
    b=s.index("    if(dst.IntersectRect",a)
    s=s[:a]+"""
    ++counters.paints;counters.lastClip=paint;counters.lastStart=renderTick();
    CRect client;GetClientRect(client);
    if(client==paint)++counters.fullRenders;else ++counters.partialRenders;
    CRect docRect=Box({0,0,owner->doc.width(),owner->doc.height()}),dst;
    int saved=0;
    if(excludeDoc){saved=dc.SaveDC();dc.ExcludeClipRect(docRect);}
    dc.FillSolidRect(paint,owner->dark?RGB(23,31,35):RGB(219,227,224));
    if(saved)dc.RestoreDC(saved);
    auto sample=[&](int* v){
        if(!observeFill)return;
        for(int i=0;i<3;++i){auto p=ToView({175+75*i,130+61*i});v[i]=int(dc.GetPixel(p));}
    };
    sample(counters.afterFill);
"""+s[b:]
    s=s.replace("std::vector<DWORD> frame","++counters.allocations;std::vector<DWORD> frame")
    s=s.replace("        SetDIBitsToDevice(dc","        counters.lastComposed=renderTick();++counters.completions;\n        SetDIBitsToDevice(dc")
    s=s.replace("        if(owner->grid","        sample(counters.afterUpload);++counters.presents;counters.lastPresented=renderTick();\n        if(owner->grid",1)
    cpp.write_text(s,encoding="utf-8-sig")

if __name__=="__main__":
    main()
