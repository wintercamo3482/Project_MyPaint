#ifndef PAINT_MODEL_STANDALONE
#include "pch.h"
#endif
#include "PaintModel.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace paint {
namespace {
int extent(int first, int last) noexcept
{
    const auto difference = std::int64_t(last) - first;
    return static_cast<int>((std::max)(std::int64_t(0),
        (std::min)(difference, std::int64_t((std::numeric_limits<int>::max)()))));
}

Rect clip(Rect r, int w, int h) noexcept
{
    r.left = (std::max)(0, r.left);
    r.top = (std::max)(0, r.top);
    r.right = (std::min)(w, r.right);
    r.bottom = (std::min)(h, r.bottom);
    return r.empty() ? Rect{} : r;
}

Pixel over(Pixel src, Pixel dst) noexcept
{
    if (src.a == 255) return src;
    if (src.a == 0) return dst;
    if (dst.a == 0) return src;
    const unsigned sourceWeight = src.a * 255u;
    const unsigned destinationWeight = dst.a * (255u - src.a);
    const unsigned total = sourceWeight + destinationWeight;
    const auto blend = [=](unsigned s, unsigned d) {
        return static_cast<std::uint8_t>((s * sourceWeight + d * destinationWeight + total / 2) / total);
    };
    return {blend(src.r, dst.r), blend(src.g, dst.g), blend(src.b, dst.b),
            static_cast<std::uint8_t>((total + 127) / 255)};
}

void checkRow(int x, int y, int count, int w, int h, const void* buffer)
{
    if (x < 0 || y < 0 || y >= h || count < 0 || x > w || count > w - x || (count && !buffer))
        throw std::out_of_range("pixel row");
}
} // namespace

bool operator==(Pixel a, Pixel b) noexcept
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool operator!=(Pixel a, Pixel b) noexcept { return !(a == b); }
int Rect::width() const noexcept { return extent(left, right); }
int Rect::height() const noexcept { return extent(top, bottom); }
bool Rect::empty() const noexcept { return right <= left || bottom <= top; }

Rect inclusiveROI(int x0, int y0, int x1, int y1, int w, int h) noexcept
{
    if (w <= 0 || h <= 0) return {};
    // Clip before adding one so INT_MAX from an extrapolated pointer cannot wrap.
    return clip({(std::min)(x0, x1), (std::min)(y0, y1),
        (std::min)(w - 1, (std::max)(x0, x1)) + 1,
        (std::min)(h - 1, (std::max)(y0, y1)) + 1}, w, h);
}

bool Raster::validSize(int w, int h) noexcept
{
    return w > 0 && h > 0 && w <= 65535 && h <= 65535 &&
           std::uint64_t(w) * std::uint64_t(h) <= 268435456ull;
}

Raster::Raster(int w, int h, Pixel background) : width_(w), height_(h), background_(background)
{
    if (!validSize(w, h)) throw std::length_error("image dimensions");
    columns_ = (w + tileSide - 1) / tileSide;
}

std::size_t Raster::index(int x, int y) const noexcept
{
    return static_cast<std::size_t>(y / tileSide) * columns_ + x / tileSide;
}

Raster::Tile& Raster::writableTile(std::size_t i)
{
    if (!tiles_) {
        const auto rows = (height_ + tileSide - 1) / tileSide;
        tiles_ = std::make_shared<Table>(static_cast<std::size_t>(columns_) * rows);
    }
    else if (!tiles_.unique()) {
        tiles_ = std::make_shared<Table>(*tiles_);
    }
    auto& tile = (*tiles_)[i];
    if (!tile) {
        tile = std::make_shared<Tile>();
        tile->fill(background_);
    }
    else if (!tile.unique()) {
        tile = std::make_shared<Tile>(*tile);
    }
    return *tile;
}

Pixel Raster::get(int x, int y) const noexcept
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return {};
    if (!tiles_) return background_;
    const auto& tile = (*tiles_)[index(x, y)];
    return tile ? (*tile)[(y % tileSide) * tileSide + x % tileSide] : background_;
}

void Raster::set(int x, int y, Pixel value)
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_ || get(x,y) == value) return;
    writableTile(index(x,y))[(y % tileSide) * tileSide + x % tileSide] = value;
}

void Raster::fill(Pixel value)
{
    tiles_.reset();
    background_ = value;
}

void Raster::readRow(int x, int y, int count, Pixel* output) const
{
    checkRow(x,y,count,width_,height_,output);
    if (!count) return;
    if (!tiles_) {
        std::fill_n(output,count,background_);
        return;
    }
    while (count) {
        const int n = (std::min)(count, tileSide - x % tileSide);
        const auto& tile = (*tiles_)[index(x,y)];
        if (tile) std::copy_n(tile->data() + (y % tileSide) * tileSide + x % tileSide, n, output);
        else std::fill_n(output,n,background_);
        x += n;
        count -= n;
        output += n;
    }
}

void Raster::writeRow(int x, int y, int count, const Pixel* input)
{
    checkRow(x,y,count,width_,height_,input);
    while (count) {
        const int n = (std::min)(count, tileSide - x % tileSide);
        const auto i = index(x,y);
        const int offset = (y % tileSide) * tileSide + x % tileSide;
        const auto tile = tiles_ ? (*tiles_)[i].get() : nullptr;
        const bool differs = tile ? std::memcmp(tile->data() + offset, input, n * sizeof(Pixel)) != 0 :
            std::any_of(input,input+n,[this](Pixel p){ return p != background_; });
        if (differs) std::copy_n(input,n,writableTile(i).data()+offset);
        x += n;
        count -= n;
        input += n;
    }
}

Document::Document(int w, int h, Pixel background)
{
    layers.push_back({Raster(w,h,background), L"배경", true});
}
int Document::width() const noexcept { return layers.empty() ? 0 : layers.front().raster.width(); }
int Document::height() const noexcept { return layers.empty() ? 0 : layers.front().raster.height(); }

Pixel Document::composite(int x, int y) const noexcept
{
    Pixel result{};
    int visible = 0;
    for (const auto& layer : layers) {
        if (!layer.visible) continue;
        const auto p = layer.raster.get(x,y);
        result = visible++ == 0 ? p : over(p,result);
    }
    return visible > 1 && !result.a ? Pixel{} : result;
}

void Document::compositeRow(int x, int y, int count, Pixel* output) const
{
    checkRow(x,y,count,width(),height(),output);
    if (!count) return;
    const Raster* first = nullptr;
    std::array<Pixel,256> span;
    int visible = 0;
    for (const auto& layer : layers) {
        if (!layer.visible) continue;
        ++visible;
        if (!first) {
            first = &layer.raster;
            first->readRow(x,y,count,output);
            continue;
        }
        for (int base = 0; base < count;) {
            const int n = (std::min)(count - base, static_cast<int>(span.size()));
            layer.raster.readRow(x+base,y,n,span.data());
            for (int j = 0; j < n; ++j) output[base+j] = over(span[j],output[base+j]);
            base += n;
        }
    }
    if (!visible) std::fill_n(output,count,Pixel{});
    if (visible > 1) {
        for (int j = 0; j < count; ++j) if (!output[j].a) output[j] = {};
    }
}

bool analyze(const Document& doc, Rect region, Histogram& result, const std::function<bool()>& cancelled)
{
    region = clip(region,doc.width(),doc.height());
    Histogram totals;
    if (!region.empty()) {
        std::vector<Pixel> row(static_cast<std::size_t>(region.width()));
        for (int y = region.top; y < region.bottom; ++y) {
            if (cancelled && cancelled()) return false;
            doc.compositeRow(region.left,y,region.width(),row.data());
            for (const auto p : row) {
                ++totals.bins[0][p.r];
                ++totals.bins[1][p.g];
                ++totals.bins[2][p.b];
                ++totals.bins[3][p.a];
            }
        }
        totals.pixelCount = std::uint64_t(region.width()) * region.height();
        totals.hasTransparency = totals.bins[3][255] < totals.pixelCount;
    }
    result = totals;
    return true;
}

std::size_t Raster::retainedBytes(const Raster* other) const noexcept
{
    if (!tiles_ || (other && other->tiles_ == tiles_)) return 0;
    const auto* table = other ? other->tiles_.get() : nullptr;
    std::size_t bytes = sizeof(Table) + tiles_->capacity() * sizeof(Table::value_type) + 32;
    for (std::size_t i = 0; i < tiles_->size(); ++i) {
        const auto& tile = (*tiles_)[i];
        if (tile && (!table || i >= table->size() || (*table)[i] != tile)) bytes += sizeof(Tile) + 32;
    }
    return bytes;
}

std::size_t History::retainedBytes(const Document& doc, const Document& other) noexcept
{
    std::size_t bytes = sizeof(Document) + doc.layers.capacity() * sizeof(Layer);
    for (std::size_t i=0; i<doc.layers.size(); ++i) {
        const auto& layer = doc.layers[i];
        bytes += (layer.name.capacity() + 1) * sizeof(wchar_t);
        bytes += layer.raster.retainedBytes(i < other.layers.size() ? &other.layers[i].raster : nullptr);
    }
    return bytes;
}

History::History(std::size_t byteLimit) : limit_(byteLimit) {}
void History::reset() noexcept
{
    entries_.clear();
    cursor_ = bytes_ = 0;
    current_ = saved_ = 0;
    next_ = 1;
}

void History::commit(const Document& before, const Document& after)
{
    const auto cost = sizeof(Entry) + retainedBytes(before,after) + retainedBytes(after,before);
    const auto id = next_++;
    if (cost > limit_) {
        entries_.clear();
        cursor_ = bytes_ = 0;
        current_ = id;
        return;
    }
    // Build the new entry before removing redo so a failed snapshot leaves the old branch intact.
    Entry replacement{before,after,cost,current_,id};
    if (canRedo()) {
        auto& tail = entries_[cursor_];
        bytes_ -= tail.bytes;
        tail = std::move(replacement);
        while (entries_.size() > cursor_ + 1) {
            bytes_ -= entries_.back().bytes;
            entries_.pop_back();
        }
    }
    else entries_.push_back(std::move(replacement));
    bytes_ += cost;
    ++cursor_;
    current_ = id;
    while (bytes_ > limit_) {
        bytes_ -= entries_.front().bytes;
        entries_.pop_front();
        --cursor_;
    }
}

bool History::undo(Document& document)
{
    if (!canUndo()) return false;
    const auto& entry = entries_[cursor_-1];
    Document replacement = entry.before;
    document = std::move(replacement);
    current_ = entry.oldId;
    --cursor_;
    return true;
}

bool History::redo(Document& document)
{
    if (!canRedo()) return false;
    const auto& entry = entries_[cursor_];
    Document replacement = entry.after;
    document = std::move(replacement);
    current_ = entry.newId;
    ++cursor_;
    return true;
}

} // namespace paint
