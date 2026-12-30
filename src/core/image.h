#pragma once
// Pixel storage and image file IO. No Qt dependency.
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace ap {

namespace fs = std::filesystem;

struct Rgba {
    uint8_t r = 0, g = 0, b = 0, a = 0;
    bool operator==(const Rgba&) const = default;
};

inline glm::vec4 toVec(Rgba c) { return glm::vec4(c.r, c.g, c.b, c.a) / 255.f; }
inline Rgba toRgba(glm::vec4 v) {
    v = glm::clamp(v, 0.f, 1.f) * 255.f + 0.5f;
    return {uint8_t(v.r), uint8_t(v.g), uint8_t(v.b), uint8_t(v.a)};
}

constexpr int kTile = 64;
using Tile = std::array<Rgba, kTile * kTile>;

struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // half open
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    int w() const { return x1 - x0; }
    int h() const { return y1 - y0; }
    void add(int x, int y) {
        if (empty()) { x0 = x; y0 = y; x1 = x + 1; y1 = y + 1; return; }
        x0 = std::min(x0, x); y0 = std::min(y0, y);
        x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1);
    }
    void add(const Rect& r) {
        if (r.empty()) return;
        add(r.x0, r.y0);
        add(r.x1 - 1, r.y1 - 1);
    }
};

// Sparse tiled image with copy-on-write tiles. Copying a TiledImage is cheap,
// which is what makes undo snapshots of whole layer stacks affordable.
class TiledImage {
public:
    TiledImage() = default;
    explicit TiledImage(int size) : size_(size), tiles_(size_t(tilesPerRow()) * tilesPerRow()) {}
    int size() const { return size_; }
    int tilesPerRow() const { return (size_ + kTile - 1) / kTile; }
    size_t tileCount() const { return tiles_.size(); }
    const std::shared_ptr<Tile>& tile(size_t i) const { return tiles_[i]; }
    void setTile(size_t i, std::shared_ptr<Tile> t) { tiles_[i] = std::move(t); }

    bool empty() const {
        return std::none_of(tiles_.begin(), tiles_.end(), [](auto& t) { return bool(t); });
    }
    // Returns `missing` where no tile was ever written.
    Rgba get(int x, int y, Rgba missing = {}) const {
        if (tiles_.empty()) return missing;
        const auto& t = tiles_[index(x, y)];
        return t ? (*t)[offset(x, y)] : missing;
    }
    void set(int x, int y, Rgba c, Rgba missing = {}) {
        auto& t = tiles_[index(x, y)];
        if (!t) {
            if (c == missing) return;
            t = std::make_shared<Tile>();
            t->fill(missing);
        } else if (t.use_count() > 1) {
            t = std::make_shared<Tile>(*t);
        }
        (*t)[offset(x, y)] = c;
    }
    void clear() { for (auto& t : tiles_) t.reset(); }

private:
    size_t index(int x, int y) const { return size_t(y / kTile) * tilesPerRow() + x / kTile; }
    static size_t offset(int x, int y) { return size_t(y % kTile) * kTile + x % kTile; }
    int size_ = 0;
    std::vector<std::shared_ptr<Tile>> tiles_;
};

// Flat 8-bit RGBA image, row 0 at the top.
struct Image8 {
    int w = 0, h = 0;
    std::vector<Rgba> px;
    Image8() = default;
    Image8(int w_, int h_, Rgba c = {}) : w(w_), h(h_), px(size_t(w_) * h_, c) {}
    bool empty() const { return px.empty(); }
    Rgba& at(int x, int y) { return px[size_t(y) * w + x]; }
    const Rgba& at(int x, int y) const { return px[size_t(y) * w + x]; }
    // Bilinear, repeating. v = 0 is the bottom of the image (OpenGL/OBJ UVs).
    glm::vec4 sample(float u, float v) const;
};

// Linear float RGB image (HDR environments and renders).
struct ImageF {
    int w = 0, h = 0;
    std::vector<glm::vec3> px;
    ImageF() = default;
    ImageF(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_, glm::vec3(0)) {}
};

std::vector<uint8_t> readFile(const fs::path& p);
// Writes to a temporary file first, so a failed save never destroys the old file.
void writeFileAtomic(const fs::path& p, const void* data, size_t n);
std::string pathUtf8(const fs::path& p);
fs::path pathFromUtf8(const std::string& s);

Image8 loadImage(const fs::path& p);               // png jpg bmp tga (and hdr, tonemapped)
ImageF loadHdr(const fs::path& p);                 // Radiance .hdr, OpenEXR .exr, or any LDR image
ImageF loadHdrMemory(const uint8_t* data, size_t size); // Decode embedded Radiance HDR bytes
void saveImage(const fs::path& p, const Image8& img); // png jpg bmp tga hdr
void saveHdr(const fs::path& p, const ImageF& img);
Image8 resizeImage(const Image8& src, int w, int h);
std::vector<uint8_t> zCompress(const uint8_t* data, size_t n);
bool zDecompress(const uint8_t* data, size_t n, uint8_t* out, size_t outSize);

} // namespace ap
