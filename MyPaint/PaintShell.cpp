#include "pch.h"
#include "PaintShell.h"
#include "PaintIO.h"
#include <afxdlgs.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <shcore.h>
#include <roapi.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.applicationmodel.datatransfer.h>
#include <windows.storage.streams.h>
#pragma comment(lib,"runtimeobject.lib")
#pragma comment(lib,"shcore.lib")

namespace {
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace transfer=ABI::Windows::ApplicationModel::DataTransfer;
namespace streams=ABI::Windows::Storage::Streams;

void require(HRESULT hr){if(FAILED(hr))throw hr;}
struct Apartment {
    HRESULT hr=RoInitialize(RO_INIT_SINGLETHREADED);
    bool held=SUCCEEDED(hr);
    ~Apartment(){if(held)RoUninitialize();}
};
}

void PaintShare::Close()
{
    if(release){release();release=nullptr;}
}

void PaintShare::Show(CWnd& owner,const paint::Document& doc)
{
    Close();
    Apartment apartment;
    try{
        require(apartment.hr);
        ComPtr<IDataTransferManagerInterop> interop;
        require(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_ApplicationModel_DataTransfer_DataTransferManager).Get(),IID_PPV_ARGS(&interop)));
        ComPtr<transfer::IDataTransferManager> manager;
        require(interop->GetForWindow(owner.GetSafeHwnd(),IID_PPV_ARGS(&manager)));
        ComPtr<IStream> png;require(CreateStreamOnHGlobal(nullptr,TRUE,&png));
        std::wstring message;
        if(!paint::WriteSharePng(png.Get(),doc,message)){owner.MessageBox(message.c_str(),L"공유",MB_ICONWARNING);return;}
        ComPtr<streams::IRandomAccessStream> memory;
        require(CreateRandomAccessStreamOverStream(png.Get(),BSOS_DEFAULT,IID_PPV_ARGS(&memory)));
        ComPtr<streams::IRandomAccessStreamReferenceStatics> factory;
        require(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Storage_Streams_RandomAccessStreamReference).Get(),IID_PPV_ARGS(&factory)));
        ComPtr<streams::IRandomAccessStreamReference> bitmap;require(factory->CreateFromStream(memory.Get(),&bitmap));
        using Handler=ABI::Windows::Foundation::ITypedEventHandler<transfer::DataTransferManager*,transfer::DataRequestedEventArgs*>;
        auto handler=Microsoft::WRL::Callback<Handler>([bitmap](transfer::IDataTransferManager*,transfer::IDataRequestedEventArgs* args)->HRESULT{
            ComPtr<transfer::IDataRequest> request;HRESULT hr=args->get_Request(&request);
            ComPtr<transfer::IDataPackage> data;if(SUCCEEDED(hr))hr=request->get_Data(&data);
            ComPtr<transfer::IDataPackagePropertySet> props;if(SUCCEEDED(hr))hr=data->get_Properties(&props);
            if(SUCCEEDED(hr))hr=props->put_Title(HStringReference(L"MyPaint 그림").Get());
            if(SUCCEEDED(hr))hr=data->SetBitmap(bitmap.Get());
            return hr;
        });
        if(!handler)throw E_OUTOFMEMORY;
        EventRegistrationToken token{};
        require(manager->add_DataRequested(handler.Get(),&token));
        try { release=[manager,token]() mutable {manager->remove_DataRequested(token);manager.Reset();RoUninitialize();}; }
        catch(...){manager->remove_DataRequested(token);throw;}
        apartment.held=false;
        require(interop->ShowShareUIForWindow(owner.GetSafeHwnd()));
    }catch(HRESULT){Close();owner.MessageBox(L"이 환경에서 Windows 공유 창을 열 수 없습니다.",L"공유",MB_ICONINFORMATION);}
}

void ChooseWallpaper(CWnd& owner,const paint::Document& doc)
{
    CFileDialog dlg(FALSE,L"png",L"MyPaint 배경.png",OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR,
                    L"PNG 이미지|*.png||",&owner,0,FALSE);
    dlg.m_ofn.lpstrTitle=L"바탕 화면 배경으로 사용할 그림 저장";
    if(dlg.DoModal()!=IDOK)return;
    std::wstring error;
    if(!paint::SaveImageFile(dlg.GetPathName(),doc,error)){owner.MessageBox(error.c_str(),L"바탕 화면 배경",MB_ICONERROR);return;}
    ComPtr<IDesktopWallpaper> desktop;
    HRESULT hr=CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop));
    if(SUCCEEDED(hr))hr=desktop->SetWallpaper(nullptr,dlg.GetPathName());
    if(FAILED(hr))owner.MessageBox(L"그림은 저장했지만 바탕 화면 배경에 적용할 수 없습니다.",L"바탕 화면 배경",MB_ICONINFORMATION);
}
