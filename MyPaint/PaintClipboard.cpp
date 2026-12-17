#include "pch.h"
#include "PaintClipboard.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace paint {
namespace {
struct Clipboard {
    explicit Clipboard(HWND owner) : open(::OpenClipboard(owner) != FALSE) {}
    ~Clipboard() { if (open) ::CloseClipboard(); }
    bool open;
};
struct GlobalBuffer {
    HGLOBAL memory;
    ~GlobalBuffer() { if (memory) ::GlobalFree(memory); }
};
struct Locked {
    explicit Locked(HGLOBAL handle) : memory(handle), data(static_cast<BYTE*>(::GlobalLock(handle))) {}
    ~Locked() { if (data) ::GlobalUnlock(memory); }
    HGLOBAL memory;
    BYTE* data;
};

bool readDib(HGLOBAL handle, Raster& result)
{
    const SIZE_T size = ::GlobalSize(handle);
    if (size < sizeof(BITMAPINFOHEADER)) return false;
    Locked lock(handle);
    if (!lock.data) return false;
    BITMAPINFOHEADER h{};
    std::memcpy(&h, lock.data, sizeof(h));
    if (h.biSize < sizeof(h) || h.biSize > size || h.biHeight == LONG_MIN || h.biPlanes != 1)
        return false;
    const int height = std::abs(h.biHeight);
    if (!Raster::validSize(h.biWidth,height) || (h.biBitCount != 24 && h.biBitCount != 32))
        return false;
    size_t offset = h.biSize;
    bool alpha = false;
    if (h.biCompression == BI_BITFIELDS && h.biBitCount == 32) {
        if (size < sizeof(h) + 3 * sizeof(DWORD)) return false;
        DWORD masks[4]{};
        const bool hasFourth = h.biSize >= sizeof(BITMAPV4HEADER);
        std::memcpy(masks,lock.data+sizeof(h),(hasFourth ? 4 : 3)*sizeof(DWORD));
        if (masks[0] != 0x00ff0000 || masks[1] != 0x0000ff00 || masks[2] != 0x000000ff)
            return false;
        alpha = masks[3] == 0xff000000;
        if (h.biSize == sizeof(h)) offset += 3 * sizeof(DWORD);
    } else if (h.biCompression != BI_RGB) {
        return false;
    }
    offset += static_cast<size_t>(h.biClrUsed) * sizeof(RGBQUAD);
    if (h.biSize >= sizeof(BITMAPV5HEADER)) {
        BITMAPV5HEADER v5{};
        std::memcpy(&v5,lock.data,sizeof(v5));
        if (v5.bV5ProfileSize) return false;
    }
    const size_t stride = (static_cast<size_t>(h.biWidth)*h.biBitCount+31)/32*4;
    if (offset > size || static_cast<size_t>(height) > (size-offset)/stride) return false;
    Raster raster(h.biWidth,height);
    std::vector<Pixel> row(h.biWidth);
    for (int y=0; y<height; ++y) {
        const BYTE* src=lock.data+offset+stride*(h.biHeight < 0 ? y : height-1-y);
        for (auto& p : row) {
            p = {src[2],src[1],src[0],static_cast<BYTE>(alpha ? src[3] : 255)};
            src += h.biBitCount/8;
        }
        raster.writeRow(0,y,h.biWidth,row.data());
    }
    result = std::move(raster);
    return true;
}
}

bool CopyPixels(CWnd& owner, const Raster& raster)
{
    const int w=raster.width(), h=raster.height();
    if (!Raster::validSize(w,h)) return false;
    try {
        std::vector<Pixel> row(w);
        GlobalBuffer buffer{::GlobalAlloc(GMEM_MOVEABLE,sizeof(BITMAPV5HEADER)+size_t(w)*h*4)};
        if (!buffer.memory) return false;
        {
            Locked lock(buffer.memory);
            if (!lock.data) return false;
            BITMAPV5HEADER header{};
            header.bV5Size=sizeof(header);
            header.bV5Width=w; header.bV5Height=-h; header.bV5Planes=1; header.bV5BitCount=32;
            header.bV5Compression=BI_BITFIELDS;
            header.bV5RedMask=0x00ff0000; header.bV5GreenMask=0x0000ff00;
            header.bV5BlueMask=0x000000ff; header.bV5AlphaMask=0xff000000;
            header.bV5CSType=LCS_sRGB; header.bV5Intent=LCS_GM_IMAGES;
            std::memcpy(lock.data,&header,sizeof(header));
            BYTE* dest=lock.data+sizeof(header);
            for (int y=0;y<h;++y) {
                raster.readRow(0,y,w,row.data());
                for (auto p : row) { *dest++=p.b; *dest++=p.g; *dest++=p.r; *dest++=p.a; }
            }
        }
        Clipboard clipboard(owner.GetSafeHwnd());
        if (!clipboard.open || !::EmptyClipboard() || !::SetClipboardData(CF_DIBV5,buffer.memory)) return false;
        buffer.memory=nullptr;
        return true;
    } catch (const std::bad_alloc&) { return false; }
}

bool PastePixels(CWnd& owner, Raster& result)
{
    Clipboard clipboard(owner.GetSafeHwnd());
    if (!clipboard.open) return false;
    try {
        for (UINT format : {UINT(CF_DIBV5),UINT(CF_DIB)}) {
            HGLOBAL handle=::GetClipboardData(format);
            if (handle && readDib(handle,result)) return true;
        }
    } catch (const std::bad_alloc&) {}
    return false;
}
}
