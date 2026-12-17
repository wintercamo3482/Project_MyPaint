#pragma once

#include <string>
struct IStream;

namespace paint {
class Raster;
class Document;

// The calling thread initializes COM. Output is replaced only after a full decode.
// A successful multi-frame import returns an informational message for the UI.
bool LoadImageFile(const wchar_t* path, Raster& output, std::wstring& error);

// Encodes visible layers at document resolution. The filename extension selects
// the format. BMP, JPEG and GIF export the image onto an opaque white background.
bool SaveImageFile(const wchar_t* path, const Document& doc, std::wstring& error);
bool WriteSharePng(IStream* stream,const Document& doc,std::wstring& error);
}
