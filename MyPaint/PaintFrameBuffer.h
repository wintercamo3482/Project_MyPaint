#pragma once
#include <afxwin.h>
#include <algorithm>
#include <cstdint>
#include <utility>

// One top-down 32-bit DIB selected into one memory DC for the lifetime of the surface.
class PaintFrameBuffer {
public:
    PaintFrameBuffer() = default;
    PaintFrameBuffer(const PaintFrameBuffer&) = delete;
    PaintFrameBuffer& operator=(const PaintFrameBuffer&) = delete;
    ~PaintFrameBuffer() {
        if(previous_) ::SelectObject(dc_,previous_);
        if(bitmap_) ::DeleteObject(bitmap_);
        if(dc_) ::DeleteDC(dc_);
    }
    bool Fits(int w,int h) const {return bits_ && w==width_ && h==height_;}
    bool Create(int w,int h) {
        if(Fits(w,h))return true;
        if(w<=0 || h<=0 || std::uint64_t(w)*h > 134217728ull)return false;
        PaintFrameBuffer next;
        next.dc_=::CreateCompatibleDC(nullptr);
        if(!next.dc_)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        void* memory=nullptr;
        next.bitmap_=::CreateDIBSection(next.dc_,&info,DIB_RGB_COLORS,&memory,nullptr,0);
        if(!next.bitmap_||!memory)return false;
        HGDIOBJ previous=::SelectObject(next.dc_,next.bitmap_);
        if(!previous||previous==HGDI_ERROR)return false;
        next.previous_=previous;next.bits_=static_cast<DWORD*>(memory);next.width_=w;next.height_=h;
        Swap(next);
        return true;
    }
    void Swap(PaintFrameBuffer& b) {
        std::swap(dc_,b.dc_);std::swap(bitmap_,b.bitmap_);std::swap(previous_,b.previous_);
        std::swap(bits_,b.bits_);std::swap(width_,b.width_);std::swap(height_,b.height_);
    }
    CDC* DC() const {return CDC::FromHandle(dc_);}
    HDC Handle() const {return dc_;}
    DWORD* Row(int y) {return bits_+size_t(y)*width_;}
    void CopyFrom(PaintFrameBuffer& source,const CRect& r) {
        for(int y=r.top;y<r.bottom;++y)std::copy_n(source.Row(y)+r.left,r.Width(),Row(y)+r.left);
    }
    CRect Bounds() const {return {0,0,width_,height_};}
private:
    HDC dc_=nullptr;
    HBITMAP bitmap_=nullptr;
    HGDIOBJ previous_=nullptr;
    DWORD* bits_=nullptr;
    int width_=0,height_=0;
};
