#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace paint {

// Straight RGBA. Row zero is the top row. Image I/O converts WIC BGRA explicitly.
struct Pixel {
    std::uint8_t r = 0, g = 0, b = 0, a = 0;
};
static_assert(sizeof(Pixel) == 4, "RGBA pixels must be packed");
bool operator==(Pixel a, Pixel b) noexcept;
bool operator!=(Pixel a, Pixel b) noexcept;

struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
    int width() const noexcept;
    int height() const noexcept;
    bool empty() const noexcept;
};

Rect inclusiveROI(int x0, int y0, int x1, int y1, int width, int height) noexcept;

class Raster {
public:
    Raster() = default;
    Raster(int width, int height, Pixel background = {});
    static bool validSize(int width, int height) noexcept;
    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }
    Pixel get(int x, int y) const noexcept;
    void set(int x, int y, Pixel value);
    void fill(Pixel value);
    // Row calls require a span entirely inside this raster.
    void readRow(int x, int y, int count, Pixel* output) const;
    void writeRow(int x, int y, int count, const Pixel* input);

private:
    static constexpr int tileSide = 64;
    using Tile = std::array<Pixel, tileSide * tileSide>;
    using Table = std::vector<std::shared_ptr<Tile>>;
    int width_ = 0, height_ = 0, columns_ = 0;
    Pixel background_{};
    std::shared_ptr<Table> tiles_;
    std::size_t index(int x, int y) const noexcept;
    Tile& writableTile(std::size_t i);
    std::size_t retainedBytes(const Raster* other) const noexcept;
    friend class History;
};

struct Layer {
    Raster raster;
    std::wstring name;
    bool visible = true;
};

class Document {
public:
    explicit Document(int width = 800, int height = 600, Pixel background = {255,255,255,255});
    std::vector<Layer> layers; // bottom to top, identical raster dimensions
    int active = 0;
    int width() const noexcept;
    int height() const noexcept;
    Pixel composite(int x, int y) const noexcept;
    void compositeRow(int x, int y, int count, Pixel* output) const;
};

struct Histogram {
    std::array<std::array<std::uint64_t,256>,4> bins{};
    std::uint64_t pixelCount = 0;
    bool hasTransparency = false;
};

bool analyze(const Document& doc, Rect region, Histogram& result,
             const std::function<bool()>& cancelled = {});

class History {
public:
    explicit History(std::size_t byteLimit = 128u * 1024 * 1024);
    void reset() noexcept;
    void commit(const Document& before, const Document& after);
    bool undo(Document& document);
    bool redo(Document& document);
    bool canUndo() const noexcept { return cursor_ != 0; }
    bool canRedo() const noexcept { return cursor_ < entries_.size(); }
    bool dirty() const noexcept { return current_ != saved_; }
    void markSaved() noexcept { saved_ = current_; }

private:
    struct Entry {
        Document before, after;
        std::size_t bytes;
        std::uint64_t oldId, newId;
    };
    std::deque<Entry> entries_;
    std::size_t cursor_ = 0, bytes_ = 0, limit_;
    std::uint64_t current_ = 0, saved_ = 0, next_ = 1;
    static std::size_t retainedBytes(const Document& doc, const Document& other) noexcept;
};

} // namespace paint
