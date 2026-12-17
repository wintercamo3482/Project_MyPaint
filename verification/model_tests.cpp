#include "../MyPaint/PaintModel.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>

using namespace paint;

namespace {
unsigned checks = 0;
void check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void verify(const Document& doc, Rect rect, const Histogram& expected)
{
    Histogram actual;
    check(analyze(doc,rect,actual), "analysis was cancelled");
    check(actual.pixelCount == expected.pixelCount, "pixel count");
    check(actual.hasTransparency == expected.hasTransparency, "transparency flag");
    for (unsigned channel=0; channel<4; ++channel) {
        check(actual.bins[channel] == expected.bins[channel], "histogram channel differs");
        check(std::accumulate(actual.bins[channel].begin(),actual.bins[channel].end(),std::uint64_t(0))
              == actual.pixelCount, "channel total");
    }
}

Histogram single(Pixel p)
{
    Histogram h;
    h.pixelCount = 1;
    h.hasTransparency = p.a != 255;
    ++h.bins[0][p.r];
    ++h.bins[1][p.g];
    ++h.bins[2][p.b];
    ++h.bins[3][p.a];
    return h;
}

void fixtures()
{
    Document doc(2,2);
    const Pixel values[] = {{255,0,0,255},{0,255,0,128},{0,0,255,0},{255,255,255,255}};
    auto& raster = doc.layers.front().raster;
    raster.writeRow(0,0,2,values);
    raster.writeRow(0,1,2,values+2);
    const Document saved = doc;
    History history;
    Histogram full;
    full.pixelCount = 4;
    full.hasTransparency = true;
    for (unsigned c=0; c<3; ++c) full.bins[c][0] = full.bins[c][255] = 2;
    full.bins[3][0] = full.bins[3][128] = 1;
    full.bins[3][255] = 2;
    verify(doc,inclusiveROI(0,0,1,1,2,2),full);
    verify(doc,inclusiveROI(1,1,0,0,2,2),full);
    verify(doc,inclusiveROI(-400,-250,123456,65200,2,2),full);
    for (int i=0; i<4; ++i) {
        verify(doc,inclusiveROI(i%2,i/2,i%2,i/2,2,2),single(values[i]));
        check(doc.composite(i%2,i/2) == saved.composite(i%2,i/2), "analysis changed pixel");
    }
    check(!history.dirty() && !history.canUndo() && !history.canRedo(), "analysis changed history");
    verify(doc,inclusiveROI(-5,-2,-1,-1,2,2),{});
    verify(doc,inclusiveROI(2,1,900,1,2,2),{});
    verify(doc,inclusiveROI((std::numeric_limits<int>::min)(),0,(std::numeric_limits<int>::max)(),1,2,2),full);
    const Pixel mid = {19,87,213,117};
    raster.set(0,0,mid);
    verify(doc,{0,0,1,1},single(mid));
    verify(saved,{0,0,1,1},single(values[0]));
    Histogram untouched = full;
    check(!analyze(doc,{0,0,2,2},untouched,[]{return true;}), "cancelled result published");
    check(untouched.bins == full.bins && untouched.pixelCount == 4, "cancel changed output");
}

void layers()
{
    Document doc(2,1,{87,23,201,0});
    doc.layers.push_back({Raster(2,1,{21,36,110,0}),L"top",true});
    verify(doc,{0,0,1,1},single({0,0,0,0}));
    doc.layers[1].visible = false;
    verify(doc,{0,0,1,1},single({87,23,201,0}));
    doc.layers[0].visible = false;
    verify(doc,{0,0,1,1},single({0,0,0,0}));
    doc.layers[0].visible = doc.layers[1].visible = true;
    doc.layers[0].raster.fill({30,70,120,255});
    doc.layers[1].raster.fill({230,30,20,128});
    verify(doc,{0,0,1,1},single({130,50,70,255}));
    Pixel output[2];
    doc.compositeRow(0,0,2,output);
    check(output[0] == doc.composite(0,0) && output[1] == doc.composite(1,0), "row/scalar mismatch");
}

void editing()
{
    Document doc(8192,8192);
    auto baseline = doc;
    History history;
    const Pixel ink = {41,71,101,221};
    Pixel stroke[70];
    for (auto& p:stroke) p = ink;
    doc.layers[0].raster.writeRow(60,130,70,stroke);
    history.commit(baseline,doc);
    check(doc.composite(129,130) == ink && baseline.composite(129,130) != ink, "tile copy isolation");
    history.markSaved();
    const Document saved = doc;
    doc.layers[0].raster.set(64,130,{1,2,3,255});
    history.commit(saved,doc);
    check(history.dirty() && history.undo(doc) && !history.dirty(), "saved state undo");
    check(doc.composite(64,130) == ink, "undo pixel");
    check(history.redo(doc) && history.dirty() && doc.composite(64,130).r == 1, "redo");
    check(history.undo(doc), "undo before branch");
    doc.layers[0].raster.fill({7,10,90,19});
    history.commit(saved,doc);
    check(!history.canRedo() && history.dirty(), "branched history");
    History limited(1);
    limited.commit(saved,doc);
    check(!limited.canUndo() && limited.dirty(), "history budget");
    limited.reset();
    check(!limited.dirty() && !limited.canRedo(), "history reset");
    check(!Raster::validSize(65535,65535) && !Raster::validSize(-1,32) &&
          Raster::validSize(8192,8192), "allocation size bounds");
    bool rejected = false;
    try { Raster invalid(65535,65535); } catch (const std::length_error&) { rejected = true; }
    check(rejected, "oversized image accepted");
}
}

int main()
{
    try {
        fixtures();
        layers();
        editing();
        std::cout << "PASS " << checks << " model assertions (all 256 bins per channel compared)\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " assertions: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
