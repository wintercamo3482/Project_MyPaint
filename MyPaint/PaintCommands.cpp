#include "pch.h"
#include "MyPaintDlg.h"
#include "PaintIO.h"
#include "PaintOutput.h"
#include "PaintClipboard.h"
#include "PaintProject.h"
#include <afxdlgs.h>
#include <cerrno>

namespace {
const wchar_t filter[]=L"PNG 이미지 (*.png)|*.png|JPEG 이미지 (*.jpg;*.jpeg)|*.jpg;*.jpeg|비트맵 (*.bmp)|*.bmp|GIF 이미지 (*.gif)|*.gif|TIFF 이미지 (*.tif;*.tiff)|*.tif;*.tiff||";
const wchar_t* const extensions[]={L"png",L"jpg",L"bmp",L"gif",L"tif"};
class ImageSaveDialog : public CFileDialog {
public:
    ImageSaveDialog(const wchar_t* name,CWnd* parent):CFileDialog(FALSE,L"png",name,
        OFN_OVERWRITEPROMPT|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST,filter,parent,0,FALSE){}
    void OnTypeChange() override{
        CFileDialog::OnTypeChange();
        int i=Bounded(static_cast<int>(m_ofn.nFilterIndex)-1,0,4);
        m_ofn.lpstrDefExt=extensions[i];
        if(auto parent=GetParent())parent->SendMessage(CDM_SETDEFEXT,0,reinterpret_cast<LPARAM>(extensions[i]));
    }
};
class InputDialog : public CDialogEx {
public:
    InputDialog(CWnd* owner):CDialogEx(121,owner){}
    CString caption,label1,label2,value1,value2;
    BOOL OnInitDialog() override{
        CDialogEx::OnInitDialog();
        SetWindowText(caption);SetDlgItemText(1211,label1);SetDlgItemText(1212,value1);
        SetDlgItemText(1213,label2);SetDlgItemText(1214,value2);
        SetDlgItemText(IDOK,L"확인");SetDlgItemText(IDCANCEL,L"취소");
        if(label2.IsEmpty()){GetDlgItem(1213)->ShowWindow(SW_HIDE);GetDlgItem(1214)->ShowWindow(SW_HIDE);}
        auto edit=static_cast<CEdit*>(GetDlgItem(1212));edit->SetLimitText(4096);edit->SetSel(0,-1);edit->SetFocus();
        return FALSE;
    }
    void OnOK() override{GetDlgItemText(1212,value1);GetDlgItemText(1214,value2);CDialogEx::OnOK();}
};
bool Number(const CString& text,int lo,int hi,int& n){
    wchar_t* last=nullptr;errno=0;
    long value=wcstol(text,&last,10);
    if(errno||last==text.GetString()||*last!=0||value<lo||value>hi)return false;
    n=static_cast<int>(value);return true;
}
bool HasTransparency(const paint::Document& doc){
    std::vector<paint::Pixel> row(doc.width());
    for(int y=0;y<doc.height();++y){
        doc.compositeRow(0,y,doc.width(),row.data());
        for(const auto& p:row)if(p.a!=255)return true;
    }
    return false;
}
paint::Pixel Over(paint::Pixel src,paint::Pixel dst,unsigned coverage){
    unsigned a=(src.a*coverage+127)/255,den=a*255+dst.a*(255-a);
    if(!den)return {};
    auto channel=[&](unsigned s,unsigned d){return static_cast<std::uint8_t>((s*a*255+d*dst.a*(255-a)+den/2)/den);};
    return {channel(src.r,dst.r),channel(src.g,dst.g),channel(src.b,dst.b),static_cast<std::uint8_t>((den+127)/255)};
}
}
bool CMyPaintDlg::Prompt(const CString& caption,const CString& label,CString& value,const CString& label2,CString* value2){
    InputDialog dialog(this);dialog.caption=caption;dialog.label1=label;dialog.value1=value;
    dialog.label2=label2;if(value2)dialog.value2=*value2;
    if(dialog.DoModal()!=IDOK)return false;
    value=dialog.value1;if(value2)*value2=dialog.value2;return true;
}
bool CMyPaintDlg::CanReplace(){
    canvas.FinishText(true);
    if(canvas.ActiveGesture())canvas.Cancel(false);
    if(!history.dirty())return true;
    int result=MessageBox(L"현재 그림의 변경 내용을 저장하시겠습니까?",L"MyPaint",MB_YESNOCANCEL|MB_ICONQUESTION);
    return result==IDNO||(result==IDYES&&Save(false));
}
void CMyPaintDlg::NewDocument(paint::Document replacement,const CString& path){
    canvas.Cancel();doc=std::move(replacement);filename=path;
    if(!path.IsEmpty())RememberFile(path);
    ++key.document;key.edit=0;history.reset();canvas.Reset();Refresh();
}
void CMyPaintDlg::Open(const CString& path){
    paint::Raster image;std::wstring message;
    if(path.Right(8).CompareNoCase(L".mypaint")==0){
        paint::Document project;
        if(!paint::LoadProject(path,project,message)){MessageBox(message.c_str(),L"열기",MB_ICONERROR);return;}
        NewDocument(std::move(project),path);return;
    }
    if(!paint::LoadImageFile(path,image,message)){MessageBox(message.c_str(),L"열기",MB_ICONERROR);return;}
    paint::Document loaded(image.width(),image.height());
    loaded.layers[0].raster=std::move(image);
    if(!message.empty())MessageBox(message.c_str(),L"열기",MB_OK|MB_ICONINFORMATION);
    NewDocument(std::move(loaded),message.empty()?path:CString());
}
bool CMyPaintDlg::Save(bool choose){
    CString path=filename;
    if(!choose&&path.Right(8).CompareNoCase(L".mypaint")==0)return SaveLayerProject(path);
    if(choose&&path.Right(8).CompareNoCase(L".mypaint")==0)path=path.Left(path.GetLength()-8)+L".png";
    if(choose||path.IsEmpty()){
        ImageSaveDialog dlg(path.IsEmpty()?L"그림":path.GetString(),this);
        CString ext=path.Mid(path.ReverseFind(L'.')+1);ext.MakeLower();
        for(int i=0;i<5;++i)if(ext==extensions[i])dlg.m_ofn.nFilterIndex=i+1;
        if(dlg.DoModal()!=IDOK)return false;
        path=dlg.GetPathName();
        if(dlg.GetFileExt().IsEmpty())path+=CString(L".")+extensions[Bounded(static_cast<int>(dlg.m_ofn.nFilterIndex)-1,0,4)];
    }
    CString ext=path.Mid(path.ReverseFind(L'.')+1);ext.MakeLower();
    bool flat=ext==L"jpg"||ext==L"jpeg"||ext==L"jfif"||ext==L"bmp"||ext==L"dib"||ext==L"gif";
    if(flat&&HasTransparency(doc)&&MessageBox(L"이 형식은 투명도를 보존하지 않습니다. 흰 배경에 합성해 저장하시겠습니까?",L"저장",MB_YESNO|MB_ICONQUESTION)!=IDYES)return false;
    if(doc.layers.size()>1&&MessageBox(L"표시된 레이어를 한 장으로 합쳐 저장합니다. 계속하시겠습니까?",L"레이어 저장",MB_YESNO|MB_ICONQUESTION)!=IDYES)return false;
    std::wstring message;
    if(!paint::SaveImageFile(path,doc,message)){MessageBox(message.c_str(),L"저장",MB_ICONERROR);return false;}
    filename=path;RememberFile(path);history.markSaved();UpdateTitle();SetStatus(L"그림을 저장했습니다.");return true;
}
void CMyPaintDlg::ClearSelected(){
    if(canvas.selection.empty())return;
    auto& r=doc.layers[doc.active].raster;
    auto box=canvas.selection;
    for(int y=box.top;y<box.bottom;++y)for(int x=box.left;x<box.right;++x){
        if(canvas.Selected(x,y)&&!SamePixel(r.get(x,y),{})){r.set(x,y,{});Changed();}
    }
}
void CMyPaintDlg::ClipboardCopy(bool cut){
    auto box=canvas.selection;
    if(box.empty())return;
    paint::Raster data(box.width(),box.height());
    for(int y=box.top;y<box.bottom;++y)for(int x=box.left;x<box.right;++x){
        if(canvas.Selected(x,y)){
            auto p=doc.layers[doc.active].raster.get(x,y);
            if(!transparentSelect||!SamePixel(p,secondary))data.set(x-box.left,y-box.top,p);
        }
    }
    if(!paint::CopyPixels(*this,data)){MessageBox(L"선택 영역을 클립보드에 복사할 수 없습니다.",L"복사",MB_ICONWARNING);return;}
    if(cut){BeginEdit();ClearSelected();EndEdit();}
}
void CMyPaintDlg::ClipboardPaste(){
    paint::Raster input;
    if(!paint::PastePixels(*this,input)){MessageBox(L"클립보드에서 지원되는 비트맵을 읽을 수 없습니다.",L"붙여넣기",MB_ICONINFORMATION);return;}
    InsertRaster(std::move(input),L"붙여넣은 그림");
}
void CMyPaintDlg::InsertRaster(paint::Raster input,const CString& name){
    int w=(std::max)(doc.width(),input.width()),h=(std::max)(doc.height(),input.height());
    if(!paint::Raster::validSize(w,h)){ReportFailure();return;}
    SelectTool(Tool::Select);BeginEdit();
    if(w!=doc.width()||h!=doc.height()){
        for(auto& l:doc.layers){
            paint::Raster larger(w,h);
            std::vector<paint::Pixel> line(l.raster.width());
            for(int y=0;y<l.raster.height();++y){l.raster.readRow(0,y,l.raster.width(),line.data());larger.writeRow(0,y,l.raster.width(),line.data());}
            l.raster=std::move(larger);
        }
    }
    paint::Raster layer(w,h);
    std::vector<paint::Pixel> row(input.width());
    for(int y=0;y<input.height();++y){input.readRow(0,y,input.width(),row.data());layer.writeRow(0,y,input.width(),row.data());}
    ++doc.active;doc.layers.insert(doc.layers.begin()+doc.active,{std::move(layer),name.GetString(),true});
    canvas.selection={0,0,input.width(),input.height()};canvas.polygon.clear();
    Changed();EndEdit();canvas.Reflow();
}
void CMyPaintDlg::Transform(UINT cmd){
    int w=doc.width(),h=doc.height(),nw=w,nh=h;
    auto selection=canvas.selection;
    if(cmd==CmdCrop){if(selection.empty())return;nw=selection.width();nh=selection.height();}
    if(cmd==CmdRotateRight||cmd==CmdRotateLeft)std::swap(nw,nh);
    BeginEdit();
    for(auto& layer:doc.layers){
        paint::Raster rotated(nw,nh);std::vector<paint::Pixel> row(nw);
        for(int y=0;y<nh;++y){
            for(int x=0;x<nw;++x){
                int sx=x,sy=y;
                switch(cmd){
                case CmdCrop:sx+=selection.left;sy+=selection.top;break;
                case CmdRotateRight:sx=y;sy=h-1-x;break;
                case CmdRotateLeft:sx=w-1-y;sy=x;break;
                case CmdRotate180:sx=w-1-x;sy=h-1-y;break;
                case CmdFlipH:sx=w-1-x;break;
                case CmdFlipV:sy=h-1-y;break;
                }
                row[x]=layer.raster.get(sx,sy);
            }
            rotated.writeRow(0,y,nw,row.data());
        }
        layer.raster=std::move(rotated);
    }
    Changed();EndEdit();canvas.Reset(false);
}
void CMyPaintDlg::ResizeOrSkew(bool skew){
    int w=doc.width(),h=doc.height();
    CString a,b;a.Format(L"%d",skew?0:w);b.Format(L"%d",skew?0:h);
    if(!Prompt(skew?L"기울이기":L"크기 조정",skew?L"수평 각도 (°)":L"너비 (px)",a,skew?L"수직 각도 (°)":L"높이 (px)",&b))return;
    int p=0,q=0,min=skew?-80:1,max=skew?80:65535;
    if(!Number(a,min,max,p)||!Number(b,min,max,q)){MessageBox(L"허용 범위 내의 정수를 입력하세요.",L"이미지",MB_ICONWARNING);return;}
    double tx=skew?std::tan(p*3.141592653589793/180):0,ty=skew?std::tan(q*3.141592653589793/180):0;
    // Apply a horizontal shear followed by a vertical shear. The inverse exists at every accepted angle.
    int nw=skew?w+static_cast<int>(std::ceil(std::abs(tx)*(h-1))):p;
    int nh=skew?h+static_cast<int>(std::ceil(std::abs(ty)*(nw-1))):q;
    if(!paint::Raster::validSize(nw,nh)){ReportFailure();return;}
    if(nw==w&&nh==h)return;
    BeginEdit();
    for(auto& layer:doc.layers){
        paint::Raster result(nw,nh);
        std::vector<paint::Pixel> row(nw);
        for(int y=0;y<nh;++y){
            for(int x=0;x<nw;++x){
                double sy=skew?y-(ty<0?-ty*(nw-1):0)-ty*x:static_cast<double>(y)*h/nh;
                double sx=skew?x-(tx<0?-tx*(h-1):0)-tx*sy:static_cast<double>(x)*w/nw;
                row[x]=layer.raster.get(static_cast<int>(std::floor(sx+(skew?0.5:0))),static_cast<int>(std::floor(sy+(skew?0.5:0))));
            }
            result.writeRow(0,y,nw,row.data());
        }
        layer.raster=std::move(result);
    }
    Changed();EndEdit();canvas.Reset(false);
}
void CMyPaintDlg::LayerCommand(UINT cmd){
    int i=doc.active;
    auto& layers=doc.layers;
    if((cmd==CmdLayerDelete&&layers.size()<2)||((cmd==CmdLayerDown||cmd==CmdLayerMerge)&&i==0)||(cmd==CmdLayerUp&&i+1==static_cast<int>(layers.size())))return;
    CString name=layers[i].name.c_str();
    if(cmd==CmdLayerRename&&(!Prompt(L"레이어 이름",L"이름",name)||name.IsEmpty()||name==layers[i].name.c_str()))return;
    BeginEdit();
    switch(cmd){
    case CmdLayerAdd:{
        name.Format(L"레이어 %zu",layers.size()+1);
        layers.insert(layers.begin()+i+1,{paint::Raster(doc.width(),doc.height()),name.GetString(),true});++doc.active;break;}
    case CmdLayerDuplicate:{
        auto copy=layers[i];copy.name+=L" 복사본";layers.insert(layers.begin()+i+1,std::move(copy));++doc.active;break;}
    case CmdLayerRename:layers[i].name=name.GetString();break;
    case CmdLayerToggle:layers[i].visible=!layers[i].visible;break;
    case CmdLayerDelete:layers.erase(layers.begin()+i);doc.active=(std::min)(i,static_cast<int>(layers.size())-1);break;
    case CmdLayerUp:std::swap(layers[i],layers[i+1]);++doc.active;break;
    case CmdLayerDown:std::swap(layers[i],layers[i-1]);--doc.active;break;
    case CmdLayerMerge:{
        int w=doc.width(),h=doc.height();
        paint::Document pair(w,h,{});pair.layers={layers[i-1],layers[i]};
        const bool mergedVisible=layers[i-1].visible||layers[i].visible;
        // A hidden merged layer must still contain an image when it is shown again.
        if(!mergedVisible){pair.layers[0].visible=true;pair.layers[1].visible=true;}
        paint::Raster merged(w,h);std::vector<paint::Pixel> row(w);
        for(int y=0;y<h;++y){pair.compositeRow(0,y,w,row.data());merged.writeRow(0,y,w,row.data());}
        layers[i-1].raster=std::move(merged);layers[i-1].visible=mergedVisible;
        layers.erase(layers.begin()+i);--doc.active;break;}
    }
    canvas.ClearSelection();Changed();EndEdit();
}
void CMyPaintDlg::PutText(CPoint point,paint::Pixel ink,const CString& input,int width){
    if(input.IsEmpty())return;
    CDC dc;dc.CreateCompatibleDC(nullptr);CFont font;if(!font.CreateFontIndirect(&textFont))return;
    auto oldFont=dc.SelectObject(&font);
    int w=(std::min)(doc.width()-static_cast<int>(point.x),width);
    CRect textBox(0,0,w,0);
    dc.DrawText(input,&textBox,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL|DT_EXPANDTABS);
    int h=(std::min)(doc.height()-static_cast<int>(point.y),textBox.Height()+2);
    if(w<=0||h<=0){dc.SelectObject(oldFont);return;}
    BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    DWORD* mask=nullptr;CBitmap dib;
    HBITMAP raw=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,reinterpret_cast<void**>(&mask),nullptr,0);
    if(!raw){dc.SelectObject(oldFont);ReportFailure();return;}
    dib.Attach(raw);auto oldBitmap=dc.SelectObject(&dib);dc.FillSolidRect(0,0,w,h,RGB(0,0,0));
    dc.SetBkMode(TRANSPARENT);dc.SetTextColor(RGB(255,255,255));textBox.SetRect(0,0,w,h);
    dc.DrawText(input,&textBox,DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL|DT_EXPANDTABS);GdiFlush();dc.SelectObject(oldBitmap);dc.SelectObject(oldFont);
    BeginEdit();auto& r=doc.layers[doc.active].raster;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        unsigned coverage=mask[static_cast<size_t>(y)*w+x]&255;
        if(coverage){auto prior=r.get(point.x+x,point.y+y);auto next=Over(ink,prior,coverage);if(prior!=next){r.set(point.x+x,point.y+y,next);Changed();}}
    }
    EndEdit();
}
void CMyPaintDlg::RunCommand(UINT id){
    canvas.FinishText(true);
    if(canvas.ActiveGesture())canvas.Cancel(false);
    if(id>=CmdPencil&&id<=CmdAnalysis){SelectTool(static_cast<Tool>(id-CmdPencil));return;}
    if(id>=CmdSize1&&id<=CmdSize32){const int sizes[]={1,3,5,9,16,32};brushSize=sizes[id-CmdSize1];return;}
    if(id>=CmdRoundBrush&&id<=CmdWatercolor){brushType=int(id-CmdRoundBrush);SelectTool(Tool::Brush);return;}
    if(id>=CmdPalette&&id<=CmdPaletteEnd){primary=Palette()[id-CmdPalette].color;Refresh(false);return;}
    if(id>=CmdLayerAdd&&id<=CmdLayerRename){LayerCommand(id);return;}
    if(id>=CmdRotateRight&&id<=CmdFlipV){Transform(id);return;}
    switch(id){
    case CmdNew:if(CanReplace())NewDocument(paint::Document(),L"");break;
    case CmdOpen:{
        CFileDialog dlg(TRUE,nullptr,nullptr,OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR,L"그림과 프로젝트|*.mypaint;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff|모든 파일|*.*||",this,0,FALSE);
        if(dlg.DoModal()==IDOK&&CanReplace())Open(dlg.GetPathName());
        break;}
    case CmdSave:case CmdSaveAs:Save(id==CmdSaveAs);break;
    case CmdExit:OnClose();break;
    case CmdPrint:paint::PrintImage(*this,doc);break;case CmdPreview:paint::PreviewImage(*this,doc);break;case CmdPageSetup:paint::SetupPage(*this);break;
    case CmdUndo:case CmdRedo:{
        bool success=id==CmdUndo?history.undo(doc):history.redo(doc);
        if(success){++key.edit;canvas.ClearSelection();canvas.roi=paint::inclusiveROI(canvas.roi.left,canvas.roi.top,canvas.roi.right-1,canvas.roi.bottom-1,doc.width(),doc.height());if(panel.roi.empty())canvas.roi={};canvas.Reflow();Refresh();}break;}
    case CmdCut:case CmdCopy:ClipboardCopy(id==CmdCut);break;
    case CmdPaste:ClipboardPaste();break;
    case CmdDelete:BeginEdit();ClearSelected();EndEdit();break;
    case CmdSelectAll:SelectTool(Tool::Select);canvas.SelectAll();break;
    case CmdTransparentSelect:transparentSelect=!transparentSelect;break;
    case CmdCrop:Transform(id);break;case CmdResize:case CmdSkew:ResizeOrSkew(id==CmdSkew);break;
    case CmdProperties:EditImageProperties();break;
    case CmdRemoveBackground:BeginEdit();if(paint::RemoveBackground(doc))Changed();EndEdit();break;
    case CmdColor1:case CmdColor2:{
        auto& color=id==CmdColor1?primary:secondary;CColorDialog dlg(PixelColor(color),CC_FULLOPEN,this);
        if(dlg.DoModal()==IDOK){auto c=dlg.GetColor();color={GetRValue(c),GetGValue(c),GetBValue(c),color.a};Refresh(false);}break;}
    case CmdSwap:std::swap(primary,secondary);Refresh(false);break;
    case CmdOpacity:{
        CString value;value.Format(L"%d",opacity);int next=0;
        if(Prompt(L"브러시 불투명도",L"불투명도 (%)",value)){
            if(Number(value,0,100,next))opacity=next;
            else MessageBox(L"0부터 100 사이의 정수를 입력하세요.",L"불투명도",MB_ICONWARNING);
        }break;}
    case CmdOutline:outline=!outline;if(!outline)shapeFill=true;break;
    case CmdShapeFill:shapeFill=!shapeFill;if(!shapeFill)outline=true;break;
    case CmdFont:{LOGFONT choice=textFont;CFontDialog dlg(&choice,CF_SCREENFONTS|CF_INITTOLOGFONTSTRUCT,nullptr,this);if(dlg.DoModal()==IDOK)textFont=choice;break;}
    case CmdLayers:if(tool==Tool::Analysis)SelectTool(Tool::Pencil);layersVisible=!layersVisible;Layout();Refresh(false);break;
    case CmdZoomIn:case CmdZoomOut:case CmdZoom100:{canvas.ZoomAt(id==CmdZoom100?1:canvas.zoom*(id==CmdZoomIn?1.25:0.8),canvas.Viewport().CenterPoint());break;}
    case CmdFit:{
        CRect client;canvas.GetClientRect(client);
        const int trim=2*Px(12)+(ruler?Px(21):0);
        double scale=(std::min)((client.Width()-trim)/double(doc.width()),(client.Height()-trim)/double(doc.height()));
        canvas.ZoomAt(scale*96/dpi,canvas.Viewport().CenterPoint());break;
    }
    case CmdGrid:grid=!grid;canvas.Invalidate(FALSE);break;case CmdRuler:ruler=!ruler;canvas.Reflow();break;
    case CmdChecker:checker=!checker;canvas.Invalidate(FALSE);break;case CmdDark:SetAppTheme(dark?AppTheme::Light:AppTheme::Dark);break;
    case CmdAnalysisClear:canvas.Cancel();break;
    }
}
void CMyPaintDlg::ResizeCanvas(int w,int h){
    if(!paint::Raster::validSize(w,h)){ReportFailure();return;}
    if(w==doc.width()&&h==doc.height())return;
    if((w<doc.width()||h<doc.height())&&MessageBox(L"캔버스 밖의 픽셀을 잘라냅니다. 계속하시겠습니까?",L"캔버스 크기",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
    BeginEdit();
    int copyW=(std::min)(w,doc.width()),copyH=(std::min)(h,doc.height());std::vector<paint::Pixel> row(copyW);
    for(auto& layer:doc.layers){
        paint::Raster resized(w,h);
        for(int y=0;y<copyH;++y){layer.raster.readRow(0,y,copyW,row.data());resized.writeRow(0,y,copyW,row.data());}
        layer.raster=std::move(resized);
    }
    Changed();EndEdit();canvas.Reset(false);
}
