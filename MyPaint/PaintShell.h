#pragma once
#include "PaintModel.h"
#include <functional>
class CWnd;

class PaintShare {
public:
    PaintShare()=default;
    PaintShare(const PaintShare&)=delete;
    PaintShare& operator=(const PaintShare&)=delete;
    ~PaintShare(){Close();}
    void Show(CWnd& owner,const paint::Document& doc);
    void Close();
private:
    std::function<void()> release;
};
void ChooseWallpaper(CWnd& owner,const paint::Document& doc);
