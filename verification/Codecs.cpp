#include "../MyPaint/pch.h"
#include "../MyPaint/PaintModel.h"
#include "../MyPaint/PaintIO.h"
#include <cstdio>
#include <fstream>
#include <vector>

using namespace paint;
std::vector<char> bytes(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<char>{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int failed=0;
    auto verify = [&](const char* key, bool ok) {
        printf("%s: %s\n", key, ok ? "PASS" : "FAIL");
        failed += !ok;
    };
    Document d(2,2);
    Pixel px[] = {{255,0,0,255},{0,255,0,128},{0,0,255,0},{255,255,255,255}};
    for (int i=0;i<4;++i) d.layers[0].raster.set(i%2,i/2,px[i]);
    std::wstring error;
    for(const wchar_t* ext : {L"png", L"tiff", L"bmp", L"gif", L"jpg"}) {
        auto filename=std::wstring(L"known.")+ext;
        bool saved=SaveImageFile(filename.c_str(),d,error);
        Raster r;
        bool loaded=saved && LoadImageFile(filename.c_str(),r,error);
        bool exact=loaded && r.width()==2 && r.height()==2;
        bool alpha= wcscmp(ext,L"png")==0 || wcscmp(ext,L"tiff")==0;
        bool jpeg= wcscmp(ext,L"jpg")==0;
        const Pixel flat[]={{255,0,0,255},{127,255,127,255},{255,255,255,255},{255,255,255,255}};
        for (int i=0;exact && i<4;++i) {
            const auto p=r.get(i%2,i/2);
            exact = alpha ? p==px[i] : jpeg ? p.a==255 : p==flat[i];
        }
        if (!exact) wprintf(L"%ls error %ls\n", ext,error.c_str());
        char name[16] = {};
        snprintf(name,sizeof(name),"%ls",ext);
        verify(name,exact);
    }
    Document colors(512,1);
    for (int x=0;x<512;++x) colors.layers[0].raster.set(x,0,{(BYTE)x,(BYTE)(x>>1),(BYTE)(x>>8),255});
    Raster restored;
    verify("GIF palette 257+",SaveImageFile(L"many.gif",colors,error) && LoadImageFile(L"many.gif",restored,error) &&
            restored.width()==512 && restored.get(510,0).a==255);
    auto prior=bytes("known.png");
    SetFileAttributesW(L"known.png",FILE_ATTRIBUTE_READONLY);
    bool refused=!SaveImageFile(L"known.png",colors,error);
    SetFileAttributesW(L"known.png",FILE_ATTRIBUTE_NORMAL);
    verify("read only rollback",refused && !prior.empty() && bytes("known.png")==prior);
    std::ofstream invalid("damaged.png", std::ios::binary);
    invalid.write(prior.data(), static_cast<std::streamsize>(prior.size()/3)); invalid.close();
    Raster sentinel(1,1,{23,61,127,211});
    verify("corrupt load rollback",!LoadImageFile(L"damaged.png",sentinel,error) &&
            sentinel.width()==1 && sentinel.get(0,0)==Pixel{23,61,127,211});
    WIN32_FIND_DATAW found={}; HANDLE handle=FindFirstFileW(L".mypaint-*.tmp",&found);
    verify("temp cleanup",handle==INVALID_HANDLE_VALUE);
    if(handle!=INVALID_HANDLE_VALUE) FindClose(handle);
    CoUninitialize();
    return failed ? 2 : 0;
}
