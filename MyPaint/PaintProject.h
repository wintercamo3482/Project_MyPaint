#pragma once
#include "PaintModel.h"

namespace paint {
bool LoadProject(const wchar_t* path, Document& output, std::wstring& error);
bool SaveProject(const wchar_t* path, const Document& doc, std::wstring& error);
}
