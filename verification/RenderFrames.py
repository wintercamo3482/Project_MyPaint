"""Record DWM frames of a synthetic MyPaint fixture using Windows Graphics Capture.

Run RenderBuild.ps1 first. Controls only the process launched by this test.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import time
import zlib

from UIInput import chunk, packed, send, title, user, wait, windows


class Memory(c.Structure):
    _fields_ = [("size", w.DWORD), ("faults", w.DWORD)] + [
        (k, c.c_size_t) for k in ("peakWorking", "working", "peakPaged", "paged",
                                   "peakNonpaged", "nonpaged", "pagefile",
                                   "peakPagefile", "private")]


def winapi(dll, name, result, *args):
    f = getattr(dll, name)
    f.restype, f.argtypes = result, args
    return f


winapi(user,"SetWindowPos", w.BOOL,w.HWND,w.HWND,c.c_int,c.c_int,c.c_int,c.c_int,w.UINT)
winapi(user,"GetParent",w.HWND,w.HWND)
winapi(user,"GetGuiResources",w.DWORD,w.HANDLE,w.DWORD)
winapi(user,"ShowWindow",w.BOOL,w.HWND,c.c_int)
winapi(user,"InvalidateRect",w.BOOL,w.HWND,c.POINTER(w.RECT),w.BOOL)
memory_info=winapi(c.WinDLL("psapi"),"GetProcessMemoryInfo",w.BOOL,w.HANDLE,c.POINTER(Memory),w.DWORD)
handle_count=winapi(c.WinDLL("kernel32"),"GetProcessHandleCount",w.BOOL,w.HANDLE,c.POINTER(w.DWORD))


def usage(app):
    mem=Memory()
    mem.size=c.sizeof(mem)
    count=w.DWORD()
    assert memory_info(int(app._handle),c.byref(mem),mem.size)
    assert handle_count(int(app._handle),c.byref(count))
    return dict(private_bytes=mem.private, handles=count.value,
                gdi=user.GetGuiResources(int(app._handle),0),user=user.GetGuiResources(int(app._handle),1))


def make_image(path,width,height,transparent):
    white=b"\xff"*4
    clear=b"\x00"*4
    row=b"\0"+white*width
    corner=b"\0"+clear*32+white*(width-32)
    data=corner*32+row*(height-32) if transparent else row*height
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,8,6,0,0,0))+
                     chunk(b"IDAT",zlib.compress(data))+chunk(b"IEND",b""))


def command_ids():
    source=(Path(__file__).parents[1]/"MyPaint"/"PaintUI.h").read_text(encoding="utf-8-sig")
    body=source.split("enum PaintCommand {",1)[1].split("}",1)[0]
    items={}
    n=0
    for item in body.strip().split(","):
        name,_,value=item.strip().partition("=")
        if value:
            n=items[value.split("+")[0]]+int(value.split("+")[1]) if "+" in value else int(value)
        items[name]=n
        n+=1
    return items


def monitor(dll,app,hwnd,folder,case,percent,seconds,full,zoom_mode,probe,disable_transition,evidence,restore_cycles):
    canvas=user.GetDlgItem(hwnd,1100)
    ids=command_ids()
    def command(name):
        send(hwnd,0x111,ids[name],0)
    def mouse(msg,x,y,down=False):
        send(canvas,msg,int(down),packed(round(x),round(y)))
    def drag(a,b):
        mouse(0x201,*a,True);mouse(0x200,*b,True);mouse(0x202,*b)
    def setzoom(p):
        bar=user.GetDlgItem(hwnd,1120)
        slider=user.GetDlgItem(bar,1122) if bar else 0
        if zoom_mode=="edit" and p==71:
            edit=user.GetDlgItem(bar,1123)
            assert edit
            value=c.create_unicode_buffer("71%")
            send(edit,0x0c,0,c.addressof(value))
            send(edit,0xb9,1,0)  # EM_SETMODIFY
            send(bar,0x111,1123|(0x200<<16),edit)  # EN_KILLFOCUS
            assert title(edit)=="71%"
            return 71.
        if not slider: slider=user.GetDlgItem(hwnd,1122)
        assert slider
        limit=send(slider,0x401,0,0)
        steps=100 if limit < -20 else 4
        pos=-steps//2 if p==71 and zoom_mode=="matched" else round(steps*math.log2(p/100))
        send(slider,0x405,1,pos)
        send(user.GetParent(slider),0x114,4,slider)
        return 100*2**(pos/steps)
    def size(width,height):
        assert user.SetWindowPos(hwnd,None,0,0,width,height,0x16)
    if disable_transition:
        dwm=winapi(c.WinDLL("dwmapi"),"DwmSetWindowAttribute",c.c_long,w.HWND,w.DWORD,c.c_void_p,w.DWORD)
        yes=w.BOOL(1)
        hr=dwm(hwnd,3,c.byref(yes),c.sizeof(yes))
        assert hr==0, f"test HWND transition attribute HRESULT 0x{hr&0xffffffff:08x}"
    def geometry():
        rect=w.RECT()
        return (rect.left,rect.top,rect.right,rect.bottom) if dll.capture_geometry(c.byref(rect)) else None
    def tickle():
        # Small invalidation produces an initial DWM update on a motionless desktop.
        user.InvalidateRect(canvas,c.byref(w.RECT(0,0,8,8)),False)
    def get_geometry():
        tickle()
        time.sleep(.18)
        return wait(geometry,"WGC did not yield a calibrated white document",4)

    send(hwnd,0x111,5811,0)
    size(1227,785)
    command("CmdZoom100")
    exact=100. if probe=="control" else setzoom(percent)
    time.sleep(.35)
    result=dll.capture_start(hwnd,app.pid)
    assert result==0, f"WGC StartCapture HRESULT 0x{result&0xffffffff:08x}"
    sequence=[]
    resource=[]
    report=dict(case=case,zoom=percent,effective_zoom=exact,zoom_mode=zoom_mode,dpi=user.GetDpiForWindow(hwnd),phases=sequence,resources=resource)
    report["transition_disabled_on_test_hwnd"]=disable_transition
    def checkpoint():
        (folder/(case+"-progress.json")).write_text(json.dumps(report,indent=2),encoding="utf-8")
    try:
        def phase(name,runner,common=False):
            box=get_geometry()
            left,top,right,bottom=box
            width,height=right-left,bottom-top
            if common:
                # All transition sizes/zooms share this interior. Targets stay clear of the gestures.
                points=[(left+int(width*f),top+int(height*g)) for f,g in ((.33,.34),(.40,.47),(.48,.57))]
            else:
                points=[(left+int(width*f),top+int(height*g)) for f,g in ((.52,.32),(.64,.50),(.72,.65))]
            centers=(w.POINT*3)(*(w.POINT(*p) for p in points))
            idx=len(sequence)+1
            if evidence and name==("minimize-restore" if probe in ("control","restore") else "roi-move"):
                dll.capture_evidence(idx,str(folder/(case+"-"+name)))
            dll.capture_phase(idx,centers)
            if idx==1: dll.capture_snapshot(str(folder/(case+"-seed.bmp")))
            tickle()
            start=time.perf_counter()
            count=runner(start,box)
            time.sleep(.15)
            dll.capture_phase(0,None)
            values=(c.c_int*6)()
            dll.capture_counts(idx,values)
            entry=dict(name=name,id=idx,operations=count,seconds=round(time.perf_counter()-start,3),
                       white_box=box,patches=points)
            entry.update(zip(("frames","white","dark","other","recoveries","excluded"),values))
            sequence.append(entry)
            checkpoint()
            print(case,name,dict(zip(("frames","white","dark","other","recoveries","excluded"),values)),flush=True)
        def location(box,x,y):
            return (int(box[0]+(box[2]-box[0])*x),int(box[1]+(box[3]-box[1])*y))
        def spin(start,action,interval=.018):
            i=0
            while time.perf_counter()-start<seconds:
                action(i)
                i+=1
                time.sleep(interval)
            return i
        def idle(start,box):
            time.sleep(seconds)
            return 0
        def hover(start,box):
            return spin(start,lambda i: mouse(0x200,*location(box,.09+(i%35)/560,.30)))
        def brush(start,box):
            first=location(box,.06,.12);mouse(0x201,*first,True)
            i=spin(start, lambda i: mouse(0x200,*location(box,.06+(i%32)/450,.12+(i%9)/360),True))
            mouse(0x202,*first)
            return i
        def roi(start,box):
            a=location(box,.08,.15);b=location(box,.25,.30)
            drag(a,b)
            center=location(box,.16,.22)
            mouse(0x201,*center,True)
            i=spin(start,lambda i: mouse(0x200,center[0]+int(20*math.sin(i*.2)),center[1]+int(16*math.sin(i*.3)),True))
            mouse(0x202,*center)
            return i
        def changes(start,box):
            i=0
            while time.perf_counter()-start<seconds:
                setzoom(100 if i%2==0 else 71)
                command("CmdLayers")
                size(1180 if i%2==0 else 1227,760 if i%2==0 else 785)
                i+=1
                time.sleep(.14)
            if i%2: command("CmdLayers")
            size(1227,785)
            setzoom(percent)
            return i
        def restores(start,box):
            i=0
            events=[]
            while (i<restore_cycles if restore_cycles else time.perf_counter()-start<seconds):
                events.append(["minimize",time.perf_counter_ns()//100])
                user.ShowWindow(hwnd,6)
                time.sleep(.20)
                events.append(["restore",time.perf_counter_ns()//100])
                user.ShowWindow(hwnd,4)
                events.append(["restore-returned",time.perf_counter_ns()//100])
                time.sleep(.50)
                i+=1
            report["restore_events_qpc100ns"]=events
            return i
        def cover(start,box):
            rect=w.RECT()
            winapi(user,"GetWindowRect",w.BOOL,w.HWND,c.POINTER(w.RECT))(hwnd,c.byref(rect))
            create=winapi(user,"CreateWindowExW",w.HWND,w.DWORD,c.c_wchar_p,c.c_wchar_p,w.DWORD,
                          c.c_int,c.c_int,c.c_int,c.c_int,w.HWND,w.HMENU,w.HINSTANCE,c.c_void_p)
            # Independent, unowned blank test window. The capture item remains the editor.
            overlay=create(0x08000080,"STATIC","",0x80000000,rect.left,rect.top,rect.right-rect.left,
                           rect.bottom-rect.top,None,None,None,None)
            assert overlay
            try:
                return spin(start,lambda i:user.ShowWindow(overlay,4 if i%2==0 else 0),.24)
            finally:
                winapi(user,"DestroyWindow",w.BOOL,w.HWND)(overlay)
        get_geometry()
        if probe in ("restore","control"):
            phase("minimize-restore",restores,True)
            phase("settled",lambda start,box: (time.sleep(1) or 0),True)
            return report
        if probe=="extras":
            command("CmdLayerAdd")
            phase("layer-visibility",lambda start,box:spin(start,lambda i:command("CmdLayerToggle"),.10))
            phase("vertical-scroll",lambda start,box:spin(start,lambda i:send(canvas,0x115,1 if i%2==0 else 0,0),.10))
            phase("covered-uncovered",cover)
            command("CmdLayerMerge")
            command("CmdSave")
            return report
        command("CmdSelect")
        box=get_geometry()
        drag(location(box,.10,.12),location(box,.26,.26))
        resource.append(dict(stage="ready",**usage(app)))
        phase("selection-idle",idle)
        phase("pointer",hover)
        command("CmdBrush")
        phase("brush",brush)
        resource.append(dict(stage="after-brush",**usage(app)))
        command("CmdAnalysis")
        phase("roi-move",roi)
        command("CmdPencil")
        if full:
            phase("zoom-panel-resize",changes,True)
            phase("minimize-restore",restores,True)
            # Warm both sizes, then inspect resource ownership across exact closed cycles.
            for i in range(105):
                size(1180,760);command("CmdLayers")
                size(1227,785);command("CmdLayers")
                if i in (4,54,104):
                    tickle();time.sleep(.22)
                    resource.append(dict(stage=f"cycle-{i-4}",**usage(app)))
                    checkpoint()
        command("CmdSave")
        resource.append(dict(stage="saved",**usage(app)))
        checkpoint()
        return report
    finally:
        result=dll.capture_stop(str(folder/(case+"-frames.csv")))
        assert result==0, f"WGC capture HRESULT 0x{result&0xffffffff:08x}"


def main():
    p=argparse.ArgumentParser()
    p.add_argument("exe",type=Path)
    p.add_argument("output",type=Path)
    p.add_argument("--dll",type=Path,default=Path(".work/round2/C/RenderCapture.dll"))
    p.add_argument("--seconds",type=float,default=10)
    p.add_argument("--cases",nargs="+",default=["white71","white100","4k","alpha"])
    p.add_argument("--zoom-mode",choices=["nearest","matched","edit"],default="nearest")
    p.add_argument("--core",action="store_true")
    p.add_argument("--probe",choices=["normal","restore","control","extras"],default="normal")
    p.add_argument("--disable-test-window-transition",action="store_true")
    p.add_argument("--evidence",action="store_true")
    p.add_argument("--restore-cycles",type=int,default=0)
    args=p.parse_args()
    user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
    exe=args.exe.resolve(strict=True)
    folder=args.output.resolve()
    folder.mkdir(parents=True,exist_ok=True)
    dll=c.CDLL(str(args.dll.resolve(strict=True)))
    winapi(dll,"capture_start",c.c_long,w.HWND,w.DWORD)
    winapi(dll,"capture_geometry",w.BOOL,c.POINTER(w.RECT))
    winapi(dll,"capture_phase",None,c.c_int,c.POINTER(w.POINT))
    winapi(dll,"capture_counts",None,c.c_int,c.POINTER(c.c_int))
    winapi(dll,"capture_snapshot",None,c.c_wchar_p)
    winapi(dll,"capture_evidence",None,c.c_int,c.c_wchar_p)
    winapi(dll,"capture_stop",c.c_long,c.c_wchar_p)
    winapi(dll,"check_saved",c.c_long,c.c_wchar_p,c.POINTER(c.c_int),c.POINTER(c.c_int))
    reports=[]
    for case in args.cases:
        width,height=(3840,2160) if case=="4k" else (800,600)
        pct=71 if case=="white71" else 100
        with tempfile.TemporaryDirectory(dir=folder) as temp:
            path=Path(temp)/"Drawing.png"
            make_image(path,width,height,case=="alpha")
            si=subprocess.STARTUPINFO();si.dwFlags|=subprocess.STARTF_USESHOWWINDOW;si.wShowWindow=4
            app=subprocess.Popen([str(exe),str(path)],cwd=temp,startupinfo=si)
            try:
                hwnd=wait(lambda:next((v for v in windows(app.pid) if user.GetDlgItem(v,1100) and "Drawing.png" in title(v)),0),"fixture window",12)
                result=monitor(dll,app,hwnd,folder,case,pct,args.seconds,case=="white71" and not args.core,args.zoom_mode,args.probe,args.disable_test_window_transition,args.evidence,args.restore_cycles)
                dark=c.c_int();alpha=c.c_int()
                assert dll.check_saved(str(path),c.byref(dark),c.byref(alpha))==0
                result["saved_brush_pixels"]=dark.value
                result["transparent_corner_preserved"]=alpha.value==0 if case=="alpha" else None
                if args.probe=="normal": assert result["saved_brush_pixels"]>0
                assert result["transparent_corner_preserved"] is not False
                reports.append(result)
                (folder/"summary.json").write_text(json.dumps(dict(sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),cases=reports),indent=2),encoding="utf-8")
                user.PostMessageW(hwnd,0x10,0,0)
                app.wait(6)
            finally:
                if app.poll() is None:
                    app.terminate();app.wait(6)


if __name__=="__main__":
    main()
