#include "pch.h"
#include "PaintProject.h"
#include <algorithm>
#include <stdexcept>

namespace paint {
namespace {
const char signature[8]={'M','Y','P','A','I','N','T',1};
constexpr std::uint64_t maxProjectPixels=536870912ull;
bool budget(unsigned width,unsigned height,unsigned layers)
{
    return width<=INT_MAX && height<=INT_MAX && Raster::validSize(int(width),int(height)) &&
           layers>=1 && layers<=1024 && std::uint64_t(width)*height*layers <= maxProjectPixels;
}
struct File {
    HANDLE handle=INVALID_HANDLE_VALUE;
    ~File() { close(); }
    void close() { if (handle!=INVALID_HANDLE_VALUE) { CloseHandle(handle); handle=INVALID_HANDLE_VALUE; } }
    void write(const void* data,size_t size) {
        DWORD done=0;
        if (!WriteFile(handle,data,static_cast<DWORD>(size),&done,nullptr) || done!=size)
            throw std::runtime_error("write");
    }
    void read(void* data,size_t size) {
        DWORD done=0;
        if (!ReadFile(handle,data,static_cast<DWORD>(size),&done,nullptr) || done!=size)
            throw std::runtime_error("read");
    }
    void put(std::uint32_t value) { write(&value,sizeof(value)); }
    std::uint32_t take() { std::uint32_t value; read(&value,sizeof(value)); return value; }
};
struct Temporary {
    std::wstring path;
    bool owned=false;
    ~Temporary() { if (owned) DeleteFileW(path.c_str()); }
};
}

bool SaveProject(const wchar_t* path,const Document& doc,std::wstring& error)
{
    if (doc.layers.size()>1024 || !budget(doc.width(),doc.height(),unsigned(doc.layers.size()))) {
        error=L"프로젝트 크기 한도를 초과했습니다."; return false;
    }
    try {
        Temporary tmp;
        File file;
        GUID id{}; wchar_t tag[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,tag,40)) throw std::runtime_error("name");
        const std::wstring target(path);
        auto split=target.find_last_of(L"\\/");
        tmp.path=target.substr(0,split==std::wstring::npos?0:split+1)+L".mypaint-"+tag+L".tmp";
        file.handle=CreateFileW(tmp.path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (file.handle==INVALID_HANDLE_VALUE) throw std::runtime_error("create");
        tmp.owned=true;
        file.write(signature,sizeof(signature));
        file.put(doc.width()); file.put(doc.height()); file.put(unsigned(doc.layers.size())); file.put(doc.active);
        std::vector<Pixel> row(doc.width());
        for (const auto& layer : doc.layers) {
            if (layer.name.size()>4096) throw std::runtime_error("name length");
            file.put(layer.visible?1:0); file.put(unsigned(layer.name.size()));
            if (!layer.name.empty()) file.write(layer.name.data(),layer.name.size()*sizeof(wchar_t));
            Pixel background=layer.raster.get(0,0);
            file.write(&background,sizeof(background));
            for (int y=0;y<doc.height();++y) {
                layer.raster.readRow(0,y,doc.width(),row.data());
                const bool flat=std::all_of(row.begin()+1,row.end(),[&](Pixel p){return p==row.front();});
                const BYTE mode=flat?0:1;
                file.write(&mode,1); file.write(row.data(),(flat?1:row.size())*sizeof(Pixel));
            }
        }
        if (!FlushFileBuffers(file.handle)) throw std::runtime_error("flush");
        file.close();
        if (!MoveFileExW(tmp.path.c_str(),path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("replace");
        tmp.owned=false;
        return true;
    } catch(const std::exception&) { error=L"레이어 프로젝트를 저장할 수 없습니다. 대상 파일과 디스크 여유 공간을 확인하세요."; return false; }
}

bool LoadProject(const wchar_t* path,Document& output,std::wstring& error)
{
    try {
        File file;
        file.handle=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if (file.handle==INVALID_HANDLE_VALUE) throw std::runtime_error("open");
        char tag[sizeof(signature)]; file.read(tag,sizeof(tag));
        if (memcmp(tag,signature,sizeof(tag))) throw std::runtime_error("signature");
        const unsigned w=file.take(),h=file.take(),count=file.take(),active=file.take();
        if (!budget(w,h,count) || active>=count) throw std::runtime_error("dimensions");
        Document doc; doc.layers.clear(); doc.layers.reserve(count);
        std::vector<Pixel> row(w);
        for (unsigned i=0;i<count;++i) {
            const unsigned visible=file.take(),length=file.take();
            if (visible>1 || length>4096) throw std::runtime_error("layer");
            std::wstring name(length,0);
            if (length) file.read(&name[0],length*sizeof(wchar_t));
            Pixel background; file.read(&background,sizeof(background));
            Raster raster(w,h,background);
            for (unsigned y=0;y<h;++y) {
                BYTE mode; file.read(&mode,1);
                if (mode>1) throw std::runtime_error("row");
                file.read(row.data(),(mode?w:1)*sizeof(Pixel));
                if (!mode) {
                    if (row.front()==background) continue;
                    std::fill(row.begin()+1,row.end(),row.front());
                }
                raster.writeRow(0,y,w,row.data());
            }
            doc.layers.push_back({std::move(raster),std::move(name),visible!=0});
        }
        BYTE extra; DWORD bytes=0;
        if (!ReadFile(file.handle,&extra,1,&bytes,nullptr) || bytes) throw std::runtime_error("trailing data");
        doc.active=int(active); output=std::move(doc); return true;
    } catch(const std::exception&) { error=L"프로젝트를 열 수 없습니다. 파일 버전, 손상 여부 또는 메모리 한도를 확인하세요."; return false; }
}
}
