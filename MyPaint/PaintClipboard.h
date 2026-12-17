#pragma once
#include "PaintModel.h"
class CWnd;

namespace paint {
bool CopyPixels(CWnd& owner, const Raster& raster);
bool PastePixels(CWnd& owner, Raster& raster);
}
