#pragma once
#include <afxwin.h>
#include <vector>
namespace extras {
enum Command : UINT {
    SaveProject=5800, ImportLayer, CopyVisible, StatusBar, Toolbar, FullScreen, Share, Wallpaper,
    ImagePreview, ThemeSystem, ThemeLight, ThemeDark, AutoToolbar, BrushSettings,
    FirstPreset=5850, Polygon=FirstPreset, RightTriangle, Pentagon, Hexagon, LeftArrow,
    UpArrow, DownArrow, FourStar, SixStar, RoundCallout, OvalCallout, CloudCallout, Heart, Lightning,
    LastPreset=Lightning, FirstRecent=5900, LastRecent=5907
};
const wchar_t* PresetName(UINT command);
std::vector<CPoint> ShapePoints(UINT command, CRect bounds);
}
