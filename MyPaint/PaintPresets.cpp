#include "pch.h"
#include "PaintPresets.h"
#include <cmath>
namespace extras {
const wchar_t* PresetName(UINT id)
{
    const wchar_t* names[]={L"자유 다각형",L"직각삼각형",L"오각형",L"육각형",L"왼쪽 화살표",
        L"위쪽 화살표",L"아래쪽 화살표",L"네 꼭짓점 별",L"여섯 꼭짓점 별",L"둥근 사각 말풍선",
        L"타원 말풍선",L"구름 말풍선",L"하트",L"번개"};
    return id>=FirstPreset && id<=LastPreset ? names[id-FirstPreset] : L"";
}

std::vector<CPoint> ShapePoints(UINT id,CRect box)
{
    const double pi=3.141592653589793;
    const int w=(std::max)(0,box.Width()-1), h=(std::max)(0,box.Height()-1);
    std::vector<CPoint> points;
    auto add=[&](double x,double y) { points.emplace_back(box.left+int(std::lround(w*x)),box.top+int(std::lround(h*y))); };
    auto list=[&](std::initializer_list<std::pair<double,double>> p){ for (auto v:p) add(v.first,v.second); };
    switch (id) {
    case RightTriangle: list({{0,0},{1,1},{0,1}}); break;
    case Pentagon: case Hexagon: case FourStar: case SixStar: {
        const int count=id==Pentagon?5:id==Hexagon?6:id==FourStar?8:12;
        const bool star=id==FourStar||id==SixStar;
        for (int i=0;i<count;++i) {
            const double a=2*pi*i/count-(id==Hexagon?0:pi/2);
            const double r=(star && i%2) ? .21 : .5;
            add(.5+r*cos(a),.5+r*sin(a));
        }
        break;
    }
    case LeftArrow: case UpArrow: case DownArrow: {
        const double x[]={0,.52,.52,1,.52,.52,0},y[]={.30,.30,0,.50,1,.70,.70};
        for (int i=0;i<7;++i) {
            if (id==LeftArrow) add(1-x[i],y[i]);
            else if (id==UpArrow) add(y[i],1-x[i]);
            else add(y[i],x[i]);
        }
        break;
    }
    case Lightning: list({{.52,0},{.94,0},{.63,.37},{.88,.37},{.11,1},{.40,.53},{.13,.53}}); break;
    case Heart:
        for (int i=0;i<100;++i) {
            const double a=i*2*pi/100,s=sin(a);
            add(.5+.5*s*s*s,(12-(13*cos(a)-5*cos(2*a)-2*cos(3*a)-cos(4*a)))/29);
        }
        break;
    case RoundCallout:
        list({{.09,0},{.92,0},{.98,.03},{1,.1},{1,.64},{.97,.72},{.9,.76},
              {.48,.76},{.17,1},{.25,.76},{.08,.76},{.02,.72},{0,.62},{0,.12},{.03,.04}}); break;
    case OvalCallout: case CloudCallout:
        for (int i=0;i<=96;++i) {
            const double a=2*pi*i/96;
            if (i==32) add(.16,1);
            const double r=id==CloudCallout?.94+.06*cos(12*a):1;
            add(.5+.5*r*cos(a),.39+.39*r*sin(a));
        }
        break;
    }
    return points;
}
}
