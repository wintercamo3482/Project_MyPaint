#pragma once
#include "PaintModel.h"
#include "PaintPresets.h"
#include <afxwin.h>
#include <algorithm>
#include <cmath>

enum class Tool { Pencil, Brush, Eraser, Fill, Pick, Zoom, Text, Line, Curve, Rectangle, Ellipse, RoundRect, Triangle, Diamond, Arrow, Star, Select, Lasso, Analysis, Preset };
enum PaintCommand {
    CmdNew=4000, CmdOpen, CmdSave, CmdSaveAs, CmdPrint, CmdPreview, CmdExit,
    CmdUndo, CmdRedo, CmdCut, CmdCopy, CmdPaste, CmdDelete, CmdSelectAll, CmdTransparentSelect,
    CmdCrop, CmdResize, CmdSkew, CmdRotateRight, CmdRotateLeft, CmdRotate180, CmdFlipH, CmdFlipV, CmdProperties,
    CmdPencil, CmdBrush, CmdEraser, CmdFill, CmdPick, CmdMagnify, CmdText, CmdLine, CmdCurve,
    CmdRect, CmdEllipse, CmdRoundRect, CmdTriangle, CmdDiamond, CmdArrow, CmdStar, CmdSelect, CmdLasso, CmdAnalysis,
    CmdColor1, CmdColor2, CmdSwap, CmdOutline, CmdShapeFill, CmdFont,
    CmdLayerAdd, CmdLayerDelete, CmdLayerDuplicate, CmdLayerUp, CmdLayerDown, CmdLayerToggle, CmdLayerMerge, CmdLayerRename,
    CmdZoomIn, CmdZoomOut, CmdZoom100, CmdGrid, CmdRuler, CmdLayers, CmdChecker, CmdDark,
    CmdSize1, CmdSize3, CmdSize5, CmdSize9, CmdSize16, CmdSize32,
    CmdRoundBrush, CmdSquareBrush, CmdAirbrush, CmdCalligraphy, CmdOilBrush, CmdCrayon, CmdMarker, CmdNaturalPencil, CmdWatercolor,
    CmdOpacity, CmdFit, CmdPalette, CmdPaletteEnd=CmdPalette+19,
    CmdAnalysisClear, CmdPageSetup, CmdRemoveBackground, CmdLast
};
constexpr int CanvasId=1100, PanelId=1101, LayerListId=1102, AnalysisButtonId=1110;
constexpr UINT AnalysisReady=WM_APP+21;
constexpr UINT UpdateView=WM_APP+22;
inline double ClampZoom(double z) { return (std::max)(0.0625,(std::min)(32.0,z)); }
inline int Bounded(int v,int lo,int hi) { return (std::max)(lo,(std::min)(v,hi)); }
inline COLORREF PixelColor(paint::Pixel p) { return RGB(p.r,p.g,p.b); }
inline bool SamePixel(paint::Pixel a,paint::Pixel b) {return a.r==b.r&&a.g==b.g&&a.b==b.b&&a.a==b.a;}
struct PaletteEntry { const wchar_t* name; paint::Pixel color; };
inline const PaletteEntry* Palette(){
    static const PaletteEntry values[]={
        {L"검정",{25,30,31,255}},{L"회색",{118,126,128,255}},{L"갈색",{128,65,40,255}},{L"빨강",{214,53,53,255}},
        {L"주황",{239,131,41,255}},{L"노랑",{242,201,51,255}},{L"초록",{45,135,71,255}},{L"청록",{32,156,160,255}},
        {L"파랑",{53,103,191,255}},{L"보라",{120,83,158,255}},{L"흰색",{255,255,255,255}},{L"연회색",{204,211,207,255}},
        {L"황토",{181,138,89,255}},{L"분홍",{238,159,172,255}},{L"살구",{250,191,145,255}},{L"연노랑",{251,232,150,255}},
        {L"연두",{161,203,114,255}},{L"민트",{142,213,197,255}},{L"하늘색",{144,193,225,255}},{L"연보라",{193,169,218,255}}};
    return values;
}
