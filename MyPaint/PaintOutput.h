#pragma once
#include "PaintModel.h"
class CWnd;

namespace paint {
void SetupPage(CWnd& owner);
void PrintImage(CWnd& owner, const Document& doc);
void PreviewImage(CWnd& owner, const Document& doc);
bool RemoveBackground(Document& doc);
}
