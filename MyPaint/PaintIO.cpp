#include "pch.h"
#include "PaintIO.h"
#include "PaintModel.h"

#include <wrl/client.h>
#include <wincodec.h>
#include <shlwapi.h>
#include <algorithm>
#include <cwchar>
#include <map>
#include <stdexcept>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

namespace paint {
namespace {
using Microsoft::WRL::ComPtr;

struct CodecFailure {
    HRESULT code;
    const wchar_t* message;
};

void check(HRESULT status, const wchar_t* message)
{
    if (FAILED(status)) throw CodecFailure{status, message};
}

void describe(const CodecFailure& failure, std::wstring& error)
{
    wchar_t code[16] = {};
    swprintf_s(code, L" (0x%08X)", static_cast<unsigned>(failure.code));
    error = failure.message;
    error += code;
}

ComPtr<IWICImagingFactory> makeFactory()
{
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)),
          L"Windows 이미지 구성 요소를 시작할 수 없습니다.");
    return factory;
}

constexpr int bandHeight = 32;

void decode(const wchar_t* path, Raster& output, std::wstring& message)
{
    auto factory = makeFactory();
    ComPtr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromFilename(path, &GUID_VendorMicrosoft, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, &decoder),
          L"이미지를 열 수 없습니다. 파일 형식과 읽기 권한을 확인하세요.");
    UINT frameCount = 0;
    check(decoder->GetFrameCount(&frameCount), L"이미지 프레임 수를 읽을 수 없습니다.");
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, &frame), L"첫 번째 프레임을 읽을 수 없습니다.");
    UINT width = 0, height = 0;
    check(frame->GetSize(&width, &height), L"그림 크기를 확인할 수 없습니다.");
    if (width > INT_MAX || height > INT_MAX ||
        !Raster::validSize(static_cast<int>(width), static_cast<int>(height)))
        throw CodecFailure{WINCODEC_ERR_IMAGESIZEOUTOFRANGE, L"편집할 수 있는 이미지 크기를 초과했습니다."};

    ComPtr<IWICFormatConverter> straight;
    check(factory->CreateFormatConverter(&straight), L"픽셀 변환기를 시작할 수 없습니다.");
    check(straight->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                               nullptr, 0.0, WICBitmapPaletteTypeCustom),
          L"이미지의 색 형식을 읽을 수 없습니다.");
    const int w = static_cast<int>(width), h = static_cast<int>(height);
    const UINT stride = width * 4;
    const int rowsPerBand = (std::min)(bandHeight, h);
    std::vector<BYTE> band(size_t(stride) * rowsPerBand);
    std::vector<Pixel> row(width);
    Raster result(w, h, Pixel{0, 0, 0, 0});
    for (int y = 0; y < h; y += rowsPerBand) {
        WICRect rect{0, y, w, (std::min)(rowsPerBand, h - y)};
        check(straight->CopyPixels(&rect, stride, stride * rect.Height, band.data()),
              L"이미지 픽셀을 읽을 수 없습니다. 파일이 손상되었을 수 있습니다.");
        for (int i = 0; i < rect.Height; ++i) {
            const BYTE* p = band.data() + size_t(i) * stride;
            for (int x = 0; x < w; ++x, p += 4)
                row[x] = Pixel{p[2], p[1], p[0], p[3]};
            result.writeRow(0, y + i, w, row.data());
        }
    }
    if (frameCount > 1)
        message = L"여러 프레임 중 첫 프레임을 열었습니다. 편집한 이미지는 새 파일에 저장하세요.";
    output = std::move(result);
}

enum class Encoding { Png, Tiff, Bmp, Jpeg, Gif };

Encoding encodingFor(const wchar_t* path)
{
    const wchar_t* ext = PathFindExtensionW(path);
    if (_wcsicmp(ext, L".png") == 0) return Encoding::Png;
    if (_wcsicmp(ext, L".tiff") == 0 || _wcsicmp(ext, L".tif") == 0) return Encoding::Tiff;
    if (_wcsicmp(ext, L".bmp") == 0 || _wcsicmp(ext, L".dib") == 0) return Encoding::Bmp;
    if (_wcsicmp(ext, L".jpeg") == 0 || _wcsicmp(ext, L".jpg") == 0 ||
        _wcsicmp(ext, L".jfif") == 0) return Encoding::Jpeg;
    if (_wcsicmp(ext, L".gif") == 0) return Encoding::Gif;
    throw CodecFailure{WINCODEC_ERR_UNKNOWNIMAGEFORMAT, L"PNG, BMP, JPEG, GIF 또는 TIFF 확장자를 사용하세요."};
}

const GUID& containerFor(Encoding encoding)
{
    switch (encoding) {
    case Encoding::Png: return GUID_ContainerFormatPng;
    case Encoding::Tiff: return GUID_ContainerFormatTiff;
    case Encoding::Bmp: return GUID_ContainerFormatBmp;
    case Encoding::Jpeg: return GUID_ContainerFormatJpeg;
    default: return GUID_ContainerFormatGif;
    }
}

BYTE overWhite(BYTE channel, BYTE alpha)
{
    return static_cast<BYTE>((channel * alpha + 255 * (255 - alpha) + 127) / 255);
}

Pixel opaque(Pixel p)
{
    return {overWhite(p.r, p.a), overWhite(p.g, p.a), overWhite(p.b, p.a), 255};
}

WICColor argb(Pixel p)
{
    return 0xff000000u | (DWORD(p.r) << 16) | (DWORD(p.g) << 8) | p.b;
}

struct GifPalette {
    std::map<WICColor, BYTE> exact;
    std::vector<WICColor> colors;

    void build(const Document& doc, std::vector<Pixel>& row)
    {
        for (int y = 0; y < doc.height(); ++y) {
            doc.compositeRow(0, y, doc.width(), row.data());
            for (Pixel p : row) {
                WICColor color = argb(opaque(p));
                if (exact.find(color) != exact.end()) continue;
                if (colors.size() == 256) {
                    fixedPalette();
                    return;
                }
                exact[color] = static_cast<BYTE>(colors.size());
                colors.push_back(color);
            }
        }
        // GIF color tables contain at least two entries.
        if (colors.size() == 1) colors.push_back(colors.front());
    }

    void fixedPalette()
    {
        exact.clear();
        colors.clear();
        for (unsigned r = 0; r < 6; ++r)
            for (unsigned g = 0; g < 6; ++g)
                for (unsigned b = 0; b < 6; ++b)
                    colors.push_back(0xff000000u | ((r * 51) << 16) | ((g * 51) << 8) | (b * 51));
        for (unsigned i = 0; i < 40; ++i)
            colors.push_back(0xff000000u | ((i * 255 + 19) / 39) * 0x010101u);
    }

    BYTE index(Pixel p) const
    {
        if (!exact.empty()) return exact.at(argb(p));
        if (p.r == p.g && p.g == p.b) return static_cast<BYTE>(216 + (p.r * 39 + 127) / 255);
        return static_cast<BYTE>((p.r + 25) / 51 * 36 + (p.g + 25) / 51 * 6 + (p.b + 25) / 51);
    }
};

// Destruction runs after the file stream has closed, including on exceptions.
struct PendingFile {
    std::wstring path;
    bool created = false;
    ~PendingFile() { if (created) DeleteFileW(path.c_str()); }
};

void encode(IStream* stream, const Document& doc, Encoding format)
{
    auto factory = makeFactory();
    ComPtr<IWICBitmapEncoder> encoder;
    check(factory->CreateEncoder(containerFor(format), &GUID_VendorMicrosoft, &encoder),
          L"이 파일 형식의 인코더를 시작할 수 없습니다.");
    check(encoder->Initialize(stream, WICBitmapEncoderNoCache), L"이미지 기록을 시작할 수 없습니다.");
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame, nullptr), L"새 이미지 프레임을 만들 수 없습니다.");
    check(frame->Initialize(nullptr), L"이미지 프레임을 준비할 수 없습니다.");
    const int w = doc.width(), h = doc.height();
    check(frame->SetSize(w, h), L"이 파일 형식으로 저장할 수 없는 이미지 크기입니다.");
    const bool preserveAlpha = format == Encoding::Png || format == Encoding::Tiff;
    const bool indexed = format == Encoding::Gif;
    const GUID expected = indexed ? GUID_WICPixelFormat8bppIndexed :
                          preserveAlpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
    GUID actual = expected;
    check(frame->SetPixelFormat(&actual), L"출력 픽셀 형식을 설정할 수 없습니다.");
    if (!IsEqualGUID(expected, actual))
        throw CodecFailure{WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT, L"인코더에서 필요한 픽셀 형식을 지원하지 않습니다."};

    std::vector<Pixel> row(w);
    GifPalette gif;
    if (indexed) {
        gif.build(doc, row);
        ComPtr<IWICPalette> palette;
        check(factory->CreatePalette(&palette), L"GIF 색상표를 만들 수 없습니다.");
        check(palette->InitializeCustom(gif.colors.data(), static_cast<UINT>(gif.colors.size())),
              L"GIF 색상표를 초기화할 수 없습니다.");
        check(frame->SetPalette(palette.Get()), L"GIF 색상표를 기록할 수 없습니다.");
    }
    const UINT stride = w * (indexed ? 1u : preserveAlpha ? 4u : 3u);
    const int rowsPerBand = (std::min)(bandHeight, h);
    std::vector<BYTE> band(size_t(stride) * rowsPerBand);
    for (int y = 0; y < h; y += rowsPerBand) {
        int count = (std::min)(rowsPerBand, h - y);
        for (int i = 0; i < count; ++i) {
            doc.compositeRow(0, y + i, w, row.data());
            BYTE* dst = band.data() + size_t(i) * stride;
            for (Pixel p : row) {
                if (!preserveAlpha) p = opaque(p);
                if (indexed) *dst++ = gif.index(p);
                else {
                    *dst++ = p.b;
                    *dst++ = p.g;
                    *dst++ = p.r;
                    if (preserveAlpha) *dst++ = p.a;
                }
            }
        }
        check(frame->WritePixels(count, stride, count * stride, band.data()), L"이미지 픽셀을 기록할 수 없습니다.");
    }
    check(frame->Commit(), L"이미지 프레임을 완성할 수 없습니다.");
    check(encoder->Commit(), L"이미지 파일을 완성할 수 없습니다.");
}

void save(const wchar_t* path, const Document& doc)
{
    Encoding format = encodingFor(path);
    if (!Raster::validSize(doc.width(), doc.height()))
        throw CodecFailure{E_INVALIDARG, L"저장할 문서 크기가 올바르지 않습니다."};
    GUID id = {};
    check(CoCreateGuid(&id), L"임시 파일 이름을 만들 수 없습니다.");
    wchar_t guid[40] = {};
    StringFromGUID2(id, guid, _countof(guid));
    DWORD length = GetFullPathNameW(path, 0, nullptr, nullptr);
    if (!length) throw CodecFailure{HRESULT_FROM_WIN32(GetLastError()), L"저장 경로를 확인할 수 없습니다."};
    std::vector<wchar_t> absolute(length);
    DWORD written = GetFullPathNameW(path, length, absolute.data(), nullptr);
    if (!written || written >= length)
        throw CodecFailure{E_INVALIDARG, L"저장 경로를 확인할 수 없습니다."};
    std::wstring destination(absolute.data(), written);
    size_t directory = destination.find_last_of(L"\\/");
    PendingFile pending;
    if (directory != std::wstring::npos) pending.path = destination.substr(0, directory + 1);
    pending.path += L".mypaint-";
    pending.path += guid;
    pending.path += L".tmp";
    {
        ComPtr<IStream> stream;
        check(SHCreateStreamOnFileEx(pending.path.c_str(), STGM_READWRITE | STGM_SHARE_EXCLUSIVE | STGM_FAILIFTHERE,
                                     FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &stream),
              L"저장 폴더에 임시 파일을 만들 수 없습니다.");
        pending.created = true;
        encode(stream.Get(), doc, format);
        check(stream->Commit(STGC_DEFAULT), L"저장 장치에 기록할 수 없습니다.");
    }
    if (!MoveFileExW(pending.path.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw CodecFailure{HRESULT_FROM_WIN32(GetLastError()), L"대상 파일을 교체할 수 없습니다. 쓰기 권한과 파일 사용 상태를 확인하세요."};
    pending.created = false;
}
}

bool LoadImageFile(const wchar_t* path, Raster& output, std::wstring& error)
{
    error.clear();
    try {
        if (!path || !*path) throw CodecFailure{E_INVALIDARG, L"열 파일을 지정하세요."};
        decode(path, output, error);
        return true;
    } catch (const CodecFailure& failure) {
        describe(failure, error);
    } catch (const std::exception&) {
        error = L"이미지를 읽을 메모리가 부족하거나 이미지 크기가 올바르지 않습니다.";
    }
    return false;
}

bool WriteSharePng(IStream* stream,const Document& doc,std::wstring& error)
{
    try {
        encode(stream,doc,Encoding::Png);
        LARGE_INTEGER zero{};
        check(stream->Seek(zero,STREAM_SEEK_SET,nullptr),L"공유할 이미지를 준비할 수 없습니다.");
        return true;
    } catch(const CodecFailure& failure){describe(failure,error);}
    catch(const std::exception&){error=L"공유 이미지를 준비할 메모리가 부족합니다.";}
    return false;
}

bool SaveImageFile(const wchar_t* path, const Document& doc, std::wstring& error)
{
    error.clear();
    try {
        if (!path || !*path) throw CodecFailure{E_INVALIDARG, L"저장할 파일 이름을 지정하세요."};
        save(path, doc);
        return true;
    } catch (const CodecFailure& failure) {
        describe(failure, error);
    } catch (const std::exception&) {
        error = L"이미지를 저장할 메모리가 부족하거나 문서 크기가 올바르지 않습니다.";
    }
    return false;
}
}
