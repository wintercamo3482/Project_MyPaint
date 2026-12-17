// Diagnostic-only Windows Graphics Capture helper. Captures only the specified test HWND.
// Uses Windows SDK COM ABI and D3D11; the editor never loads this helper.
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <wincodec.h>
#include <dxgi.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include <cwchar>

#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"dwmapi.lib")
#pragma comment(lib,"runtimeobject.lib")
#pragma comment(lib,"windowscodecs.lib")
#pragma comment(lib,"ole32.lib")
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace capture=ABI::Windows::Graphics::Capture;
namespace gfx=ABI::Windows::Graphics;
namespace interop=Windows::Graphics::DirectX::Direct3D11;
namespace {
struct Patches {
    int phase=0;
    std::array<POINT,3> centers{};
    LONGLONG since=0;
};
struct Sample { LONGLONG time; int phase; int luminance[3]; int title,ribbon,status,canvasLeft,canvasTop,clientWidth,clientHeight; };
struct Result { int frames=0,white=0,dark=0,other=0,recoveries=0,excluded=0; };
HWND host=nullptr,canvas=nullptr;
std::atomic<bool> stopping{false};
std::atomic<HRESULT> status{E_PENDING};
std::mutex mutex;
Patches patches;
std::thread worker;
std::vector<Sample> samples;
std::array<Result,128> results{};
std::array<bool,128> wasDark{};
LONGLONG frequency=0;
std::wstring snapshot;
unsigned saved=0;
RECT whiteBox{};
int evidencePhase=0,evidenceIndex=0;
std::wstring evidencePrefix;
void check(HRESULT s){if(FAILED(s))throw s;}
LONGLONG time100ns(){
    LARGE_INTEGER n;QueryPerformanceCounter(&n);
    return n.QuadPart/frequency*10000000+(n.QuadPart%frequency)*10000000/frequency;
}
template<class T>void closeObject(ComPtr<T>& obj){
    if(obj){ComPtr<ABI::Windows::Foundation::IClosable> c;if(SUCCEEDED(obj.As(&c)))c->Close();obj.Reset();}
}
bool writeBmp(const wchar_t* filename,const D3D11_MAPPED_SUBRESOURCE& map,int w,int h){
    FILE* f=nullptr;if(_wfopen_s(&f,filename,L"wb")||!f)return false;
    BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};
    file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);
    file.bfSize=file.bfOffBits+w*h*4;
    info.biSize=sizeof(info);info.biWidth=w;info.biHeight=-h;info.biPlanes=1;info.biBitCount=32;
    bool ok=fwrite(&file,sizeof(file),1,f)==1&&fwrite(&info,sizeof(info),1,f)==1;
    for(int y=0;ok&&y<h;++y)
        ok=fwrite(static_cast<const BYTE*>(map.pData)+y*map.RowPitch,size_t(w)*4,1,f)==1;
    return fclose(f)==0&&ok;
}
void observe(const D3D11_MAPPED_SUBRESOURCE& map,int w,int h,LONGLONG stamp){
    RECT window{};POINT origin{};
    bool geometry=SUCCEEDED(DwmGetWindowAttribute(host,DWMWA_EXTENDED_FRAME_BOUNDS,&window,sizeof(window)))&&
        ClientToScreen(canvas,&origin)&&!IsIconic(host)&&IsWindowVisible(host);
    std::lock_guard<std::mutex> guard(mutex);
    if(geometry && abs(w-(window.right-window.left))<=2 && abs(h-(window.bottom-window.top))<=2){
        RECT client{};GetClientRect(canvas,&client);
        const int ox=origin.x-window.left,oy=origin.y-window.top;
        auto whiteAt=[&](int x,int y){
            x+=ox;y+=oy;
            if(x<0||x>=w||y<0||y>=h)return false;
            auto p=static_cast<const BYTE*>(map.pData)+y*map.RowPitch+4*x;
            return p[0]>=250&&p[1]>=250&&p[2]>=250;
        };
        int y=client.bottom/2,bestL=0,bestR=0,left=0;
        for(int x=0;x<=client.right;++x){
            if(x<client.right&&whiteAt(x,y))continue;
            if(x-left>bestR-bestL){bestL=left;bestR=x;}left=x+1;
        }
        int x=(bestL+bestR)/2,top=y,bottom=y;
        while(top>0&&whiteAt(x,top-1))--top;
        while(bottom<client.bottom&&whiteAt(x,bottom))++bottom;
        if(bestR-bestL>160&&bottom-top>130)whiteBox={bestL,top,bestR,bottom};
    }
    const int id=patches.phase;if(id<=0||id>=128)return;
    Result& r=results[id];
    if(!geometry||abs(w-(window.right-window.left))>2||abs(h-(window.bottom-window.top))>2||
       stamp<patches.since){++r.excluded;return;}
    Sample s{};s.phase=id;s.time=stamp;
    const auto brightness=[&](int x,int y){
        if(x<0||x>=w||y<0||y>=h)return -1;
        const BYTE* p=static_cast<const BYTE*>(map.pData)+y*map.RowPitch+x*4;
        return (p[0]+p[1]+p[2])/3;
    };
    s.title=brightness(w/2,12);s.ribbon=brightness(w/2,90);s.status=brightness(w/2,h-12);
    s.canvasLeft=origin.x-window.left;s.canvasTop=origin.y-window.top;
    RECT actual{};GetClientRect(canvas,&actual);s.clientWidth=actual.right;s.clientHeight=actual.bottom;
    for(int i=0;i<3;++i){
        int x=origin.x-window.left+patches.centers[i].x;
        int y=origin.y-window.top+patches.centers[i].y;
        if(x<2||y<2||x+2>=w||y+2>=h){++r.excluded;return;}
        unsigned sum=0;
        for(int dy=-2;dy<=2;++dy){
            const BYTE* p=static_cast<const BYTE*>(map.pData)+(y+dy)*map.RowPitch+(x-2)*4;
            for(int dx=-2;dx<=2;++dx,p+=4)sum+=(unsigned(p[0])+p[1]+p[2])/3;
        }
        s.luminance[i]=sum/25;
    }
    ++r.frames;
    bool white=true,dark=true;
    for(auto v:s.luminance){white&=v>=245;dark&=v<90;}
    if(white){++r.white;if(wasDark[id])++r.recoveries;wasDark[id]=false;}
    else if(dark){++r.dark;wasDark[id]=true;}else ++r.other;
    if(samples.size()<32000)samples.push_back(s);
    if(id==evidencePhase&&evidenceIndex<3&&((evidenceIndex==1&&dark)||(evidenceIndex!=1&&white))){
        // Explicit evidence-only run, separate from timing and resource trials.
        const wchar_t* suffix[]={L"-white.bmp",L"-dark.bmp",L"-restored.bmp"};
        if(writeBmp((evidencePrefix+suffix[evidenceIndex]).c_str(),map,w,h))++evidenceIndex;
    }
    if(!snapshot.empty()&&white){if(writeBmp(snapshot.c_str(),map,w,h))++saved;snapshot.clear();}
}
void run(){
    auto initialized=RoInitialize(RO_INIT_MULTITHREADED);
    try{
        check(initialized);
        ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
        HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx);
        if(FAILED(hr))check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                             nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
        ComPtr<IDXGIDevice> dx;check(dev.As(&dx));
        ComPtr<IInspectable> inspect;check(CreateDirect3D11DeviceFromDXGIDevice(dx.Get(),&inspect));
        ComPtr<gfx::DirectX::Direct3D11::IDirect3DDevice> gpu;check(inspect.As(&gpu));
        ComPtr<IGraphicsCaptureItemInterop> factory;
        check(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(),
                                     IID_PPV_ARGS(&factory)));
        ComPtr<capture::IGraphicsCaptureItem> item;check(factory->CreateForWindow(host,IID_PPV_ARGS(&item)));
        gfx::SizeInt32 size{};check(item->get_Size(&size));
        // Fixed upper size for the test's 1227x785/nearby window changes: no discarded pool during a resize.
        size.Width=(std::max)(size.Width,1500);size.Height=(std::max)(size.Height,960);
        ComPtr<capture::IDirect3D11CaptureFramePoolStatics2> poolFactory;
        check(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(),
                                     IID_PPV_ARGS(&poolFactory)));
        ComPtr<capture::IDirect3D11CaptureFramePool> pool;
        check(poolFactory->CreateFreeThreaded(gpu.Get(),gfx::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized,3,size,&pool));
        ComPtr<capture::IGraphicsCaptureSession> session;check(pool->CreateCaptureSession(item.Get(),&session));
        ComPtr<capture::IGraphicsCaptureSession2> options;
        if(SUCCEEDED(session.As(&options)))options->put_IsCursorCaptureEnabled(FALSE);
        check(session->StartCapture());status=S_OK;
        ComPtr<ID3D11Texture2D> staging;D3D11_TEXTURE2D_DESC allocated{};
        while(!stopping){
            ComPtr<capture::IDirect3D11CaptureFrame> frame;check(pool->TryGetNextFrame(&frame));
            if(!frame){std::this_thread::sleep_for(std::chrono::milliseconds(2));continue;}
            gfx::SizeInt32 content{};check(frame->get_ContentSize(&content));
            ABI::Windows::Foundation::TimeSpan stamp{};check(frame->get_SystemRelativeTime(&stamp));
            ComPtr<gfx::DirectX::Direct3D11::IDirect3DSurface> surface;check(frame->get_Surface(&surface));
            ComPtr<interop::IDirect3DDxgiInterfaceAccess> access;check(surface.As(&access));
            ComPtr<ID3D11Texture2D> texture;check(access->GetInterface(IID_PPV_ARGS(&texture)));
            D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);
            if(!staging||d.Width!=allocated.Width||d.Height!=allocated.Height){
                allocated=d;d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.MiscFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                staging.Reset();check(dev->CreateTexture2D(&d,nullptr,&staging));
            }
            ctx->CopyResource(staging.Get(),texture.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};check(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
            observe(mapped,(std::min)(content.Width,int(d.Width)),(std::min)(content.Height,int(d.Height)),stamp.Duration);
            ctx->Unmap(staging.Get(),0);closeObject(frame);
        }
        closeObject(session);closeObject(pool);
    }catch(HRESULT hr){status=hr;}catch(...){status=E_FAIL;}
    if(SUCCEEDED(initialized))RoUninitialize();
}
}
extern "C" __declspec(dllexport) HRESULT capture_start(HWND hwnd,DWORD pid){
    DWORD actual=0;GetWindowThreadProcessId(hwnd,&actual);
    if(actual!=pid||!pid||worker.joinable()||!GetDlgItem(hwnd,1100))return E_INVALIDARG;
    host=hwnd;canvas=GetDlgItem(hwnd,1100);stopping=false;status=E_PENDING;
    LARGE_INTEGER q{};QueryPerformanceFrequency(&q);frequency=q.QuadPart;
    samples.clear();results={};wasDark={};patches={};snapshot.clear();saved=0;whiteBox={};
    evidencePhase=0;evidenceIndex=0;evidencePrefix.clear();
    worker=std::thread(run);
    for(int i=0;i<500&&status==E_PENDING;++i)Sleep(10);
    return status;
}
extern "C" __declspec(dllexport) BOOL capture_geometry(RECT* rect){
    std::lock_guard<std::mutex> guard(mutex);*rect=whiteBox;return !IsRectEmpty(rect);
}
extern "C" __declspec(dllexport) void capture_phase(int id,const POINT* centers){
    std::lock_guard<std::mutex> guard(mutex);patches.phase=id;patches.since=time100ns();
    if(centers)std::copy_n(centers,3,patches.centers.begin());
}
extern "C" __declspec(dllexport) void capture_counts(int id,int* values){
    std::lock_guard<std::mutex> guard(mutex);const Result r=results.at(id);
    values[0]=r.frames;values[1]=r.white;values[2]=r.dark;values[3]=r.other;values[4]=r.recoveries;values[5]=r.excluded;
}
extern "C" __declspec(dllexport) void capture_snapshot(const wchar_t* path){
    std::lock_guard<std::mutex> guard(mutex);snapshot=path;
}
extern "C" __declspec(dllexport) void capture_evidence(int id,const wchar_t* prefix){
    std::lock_guard<std::mutex> guard(mutex);evidencePhase=id;evidencePrefix=prefix;
}
extern "C" __declspec(dllexport) HRESULT capture_stop(const wchar_t* path){
    stopping=true;if(worker.joinable())worker.join();
    FILE* f=nullptr;if(_wfopen_s(&f,path,L"wb")||!f)return E_FAIL;
    fputs("phase,qpc100ns,patch1,patch2,patch3,title,ribbon,status,canvas_left,canvas_top,canvas_width,canvas_height\n",f);
    for(const auto& s:samples)fprintf(f,"%d,%lld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",s.phase,s.time,s.luminance[0],s.luminance[1],s.luminance[2],s.title,s.ribbon,s.status,s.canvasLeft,s.canvasTop,s.clientWidth,s.clientHeight);
    fclose(f);
    return status;
}
extern "C" __declspec(dllexport) HRESULT check_saved(const wchar_t* path,int* dark,int* alpha){
    HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HRESULT result=S_OK;
    try {
        ComPtr<IWICImagingFactory> f;check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));
        ComPtr<IWICBitmapDecoder> dec;check(f->CreateDecoderFromFilename(path,nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&dec));
        ComPtr<IWICBitmapFrameDecode> frame;check(dec->GetFrame(0,&frame));
        ComPtr<IWICFormatConverter> rgba;check(f->CreateFormatConverter(&rgba));
        check(rgba->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        UINT width=0,height=0;check(rgba->GetSize(&width,&height));
        width=(std::min)(width,1200u);height=(std::min)(height,900u);
        WICRect rect{0,0,int(width),int(height)};std::vector<BYTE> pixels(size_t(width)*height*4);
        check(rgba->CopyPixels(&rect,width*4,UINT(pixels.size()),pixels.data()));
        *alpha=pixels[3];*dark=0;
        for(size_t i=0;i<pixels.size();i+=4)if(pixels[i]<160&&pixels[i+1]<160&&pixels[i+2]<160&&pixels[i+3]==255)++*dark;
    }catch(HRESULT hr){result=hr;}catch(...){result=E_FAIL;}
    if(SUCCEEDED(init))CoUninitialize();return result;
}
