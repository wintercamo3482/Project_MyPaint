// Standalone measurement control. No MyPaint source, rendering cache, or document loader.
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib,"dwmapi.lib")
namespace {
LRESULT CALLBACK canvasProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_ERASEBKGND){
        RECT r{};GetClientRect(h,&r);FillRect(reinterpret_cast<HDC>(w),&r,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));return 1;
    }
    if(m==WM_PAINT){
        PAINTSTRUCT p{};HDC dc=BeginPaint(h,&p);
        FillRect(dc,&p.rcPaint,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));EndPaint(h,&p);return 0;
    }
    return DefWindowProc(h,m,w,l);
}
LRESULT CALLBACK windowProc(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_CREATE){
        auto inst=reinterpret_cast<CREATESTRUCT*>(l)->hInstance;
        CreateWindow(L"MyPaintWhiteControl",L"",WS_CHILD|WS_VISIBLE,0,150,1,1,h,reinterpret_cast<HMENU>(1100),inst,nullptr);
        CreateWindow(L"STATIC",L"WGC reference",WS_CHILD|WS_VISIBLE,12,10,150,25,h,nullptr,inst,nullptr);
        return 0;
    }
    if(m==WM_SIZE){
        if(w!=SIZE_MINIMIZED){
            RECT r{};GetClientRect(h,&r);
            SetWindowPos(GetDlgItem(h,1100),nullptr,0,140,r.right,r.bottom>160?r.bottom-160:1,SWP_NOACTIVATE|SWP_NOZORDER);
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
        }
        return 0;
    }
    if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
    return DefWindowProc(h,m,w,l);
}
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASS c{};c.hInstance=inst;c.lpszClassName=L"MyPaintWhiteControl";c.lpfnWndProc=canvasProc;
    c.hbrBackground=static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    if(!RegisterClass(&c))return 2;
    c.lpszClassName=L"MyPaintWhiteControlHost";c.lpfnWndProc=windowProc;
    if(!RegisterClass(&c))return 3;
    HWND h=CreateWindow(c.lpszClassName,L"Drawing.png - WGC white control",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                        CW_USEDEFAULT,CW_USEDEFAULT,1227,785,nullptr,nullptr,inst,nullptr);
    if(!h)return 4;
    BOOL yes=TRUE;DwmSetWindowAttribute(h,20,&yes,sizeof(yes));ShowWindow(h,show);UpdateWindow(h);
    MSG m{};while(GetMessage(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessage(&m);}return 0;
}
