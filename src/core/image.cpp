#include "image.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>\n#include <OpenEXR/ImfRgbaFile.h>\n#include <OpenEXR/ImfArray.h>\n#include <Imath/ImathBox.h>

// Static: Assimp may carry its own copy of stb in static builds.
#define STB_IMAGE_STATIC
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

namespace ap {

std::string pathUtf8(const fs::path& p) {
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
fs::path pathFromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

std::vector<uint8_t> readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("Cannot open file: " + pathUtf8(p));
    const std::streamoff n = f.tellg();
    if (n < 0 || n > (std::streamoff(1) << 30)) throw std::runtime_error("File too large: " + pathUtf8(p));
    std::vector<uint8_t> data(static_cast<size_t>(n));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(data.data()), n);
    if (!f) throw std::runtime_error("Read failed: " + pathUtf8(p));
    return data;
}

void writeFileAtomic(const fs::path& p, const void* data, size_t n) {
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("Cannot write: " + pathUtf8(p));
        f.write(static_cast<const char*>(data), std::streamsize(n));
        f.close();
        if (!f) throw std::runtime_error("Write failed (disk full?): " + pathUtf8(p));
    }
    fs::rename(tmp, p);
}

glm::vec4 Image8::sample(float u, float v) const {
    if (empty()) return glm::vec4(0);
    const float x = (u - std::floor(u)) * w - 0.5f;
    const float y = (1.f - (v - std::floor(v))) * h - 0.5f;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - x0, fy = y - y0;
    auto wrap = [](int i, int n) { return ((i % n) + n) % n; };
    auto t = [&](int i, int j) { return toVec(at(wrap(i, w), wrap(j, h))); };
    return glm::mix(glm::mix(t(x0, y0), t(x0 + 1, y0), fx), glm::mix(t(x0, y0 + 1), t(x0 + 1, y0 + 1), fx), fy);
}

static std::string ext(const fs::path& p) {
    std::string e = pathUtf8(p.extension());
    for (auto& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

static void checkDimensions(const std::vector<uint8_t>& data, const fs::path& p) {
    int w = 0, h = 0, n = 0;
    if (!stbi_info_from_memory(data.data(), int(data.size()), &w, &h, &n))
        throw std::runtime_error("Unsupported or corrupt image: " + pathUtf8(p));
    if (w > 8192 || h > 8192) throw std::runtime_error("Image exceeds the 8192 px limit: " + pathUtf8(p));
}

Image8 loadImage(const fs::path& p) {
    const auto data = readFile(p);
    checkDimensions(data, p);
    int w = 0, h = 0, n = 0;
    std::unique_ptr<stbi_uc, void (*)(void*)> d(
        stbi_load_from_memory(data.data(), int(data.size()), &w, &h, &n, 4), stbi_image_free);
    if (!d) throw std::runtime_error("Cannot decode image: " + pathUtf8(p));
    Image8 img(w, h);
    std::memcpy(img.px.data(), d.get(), size_t(w) * h * 4);
    return img;
}

ImageF loadHdr(const fs::path& p) {
    if (ext(p) == ".exr") {
        namespace exr = OPENEXR_IMF_NAMESPACE;
        exr::RgbaInputFile file(pathUtf8(p).c_str());
        const IMATH_NAMESPACE::Box2i window = file.dataWindow();
        const int w = window.max.x - window.min.x + 1;
        const int h = window.max.y - window.min.y + 1;
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192)
            throw std::runtime_error("OpenEXR dimensions must be between 1 and 8192 pixels");
        exr::Array2D<exr::Rgba> pixels;
        pixels.resizeErase(h, w);
        // OpenEXR's frame-buffer origin accounts for non-zero data-window offsets.
        file.setFrameBuffer(&pixels[0][0] - window.min.x - window.min.y * w, 1, w);
        file.readPixels(window.min.y, window.max.y);
        ImageF image(w, h);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const auto& p = pixels[y][x];
            image.px[size_t(y) * w + x] = glm::vec3(float(p.r), float(p.g), float(p.b));
        }
        return image;
    }
    const auto data = readFile(p);
    checkDimensions(data, p);
    int w = 0, h = 0, n = 0;
    std::unique_ptr<float, void (*)(void*)> d(
        stbi_loadf_from_memory(data.data(), int(data.size()), &w, &h, &n, 3), stbi_image_free);
    if (!d) throw std::runtime_error("Cannot decode image: " + pathUtf8(p));
    ImageF img(w, h);
    std::memcpy(img.px.data(), d.get(), size_t(w) * h * sizeof(glm::vec3));
    return img;
}

ImageF loadHdrMemory(const uint8_t* data, size_t size) {
    if (!data || size == 0 || size > size_t(std::numeric_limits<int>::max()))
        throw std::runtime_error("Invalid embedded HDR image data");
    int w = 0, h = 0, n = 0;
    std::unique_ptr<float, void (*)(void*)> decoded(
        stbi_loadf_from_memory(data, int(size), &w, &h, &n, 3), stbi_image_free);
    if (!decoded || w <= 0 || h <= 0 || w > 8192 || h > 8192)
        throw std::runtime_error("Cannot decode embedded Sunflowers HDR environment");
    ImageF img(w, h);
    std::memcpy(img.px.data(), decoded.get(), size_t(w) * size_t(h) * sizeof(glm::vec3));
    return img;
}

static void append(void* ctx, void* data, int n) {
    auto* out = static_cast<std::vector<uint8_t>*>(ctx);
    const auto* b = static_cast<const uint8_t*>(data);
    out->insert(out->end(), b, b + n);
}

void saveHdr(const fs::path& p, const ImageF& img) {
    std::vector<uint8_t> out;
    if (!stbi_write_hdr_to_func(append, &out, img.w, img.h, 3, &img.px[0].x))
        throw std::runtime_error("HDR encoding failed");
    writeFileAtomic(p, out.data(), out.size());
}

void saveImage(const fs::path& p, const Image8& img) {
    if (img.empty()) throw std::runtime_error("Nothing to save");
    const std::string e = ext(p);
    std::vector<uint8_t> out;
    int ok = 0;
    if (e == ".png") ok = stbi_write_png_to_func(append, &out, img.w, img.h, 4, img.px.data(), img.w * 4);
    else if (e == ".jpg" || e == ".jpeg") ok = stbi_write_jpg_to_func(append, &out, img.w, img.h, 4, img.px.data(), 95);
    else if (e == ".bmp") ok = stbi_write_bmp_to_func(append, &out, img.w, img.h, 4, img.px.data());
    else if (e == ".tga") ok = stbi_write_tga_to_func(append, &out, img.w, img.h, 4, img.px.data());
    else if (e == ".hdr") {
        ImageF f(img.w, img.h);
        for (size_t i = 0; i < f.px.size(); ++i) f.px[i] = glm::vec3(toVec(img.px[i]));
        saveHdr(p, f);
        return;
    } else throw std::runtime_error("Unsupported image format '" + e + "' (use png, jpg, bmp, tga or hdr)");
    if (!ok) throw std::runtime_error("Image encoding failed");
    writeFileAtomic(p, out.data(), out.size());
}

Image8 resizeImage(const Image8& src, int w, int h) {
    if (src.w == w && src.h == h) return src;
    Image8 out(w, h);
    // Box filter when shrinking, bilinear when enlarging.
    const int sx = std::max(1, src.w / w), sy = std::max(1, src.h / h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            glm::vec4 sum(0);
            for (int j = 0; j < sy; ++j)
                for (int i = 0; i < sx; ++i)
                    sum += src.sample((x + (i + 0.5f) / sx) / w, 1.f - (y + (j + 0.5f) / sy) / h);
            out.at(x, y) = toRgba(sum / float(sx * sy));
        }
    return out;
}

std::vector<uint8_t> zCompress(const uint8_t* data, size_t n) {
    int len = 0;
    std::unique_ptr<unsigned char, void (*)(void*)> d(
        stbi_zlib_compress(const_cast<unsigned char*>(data), int(n), &len, 5), std::free);
    if (!d) throw std::runtime_error("Compression failed");
    return std::vector<uint8_t>(d.get(), d.get() + len);
}

bool zDecompress(const uint8_t* data, size_t n, uint8_t* out, size_t outSize) {
    return stbi_zlib_decode_buffer(reinterpret_cast<char*>(out), int(outSize),
                                   reinterpret_cast<const char*>(data), int(n)) == int(outSize);
}

} // namespace ap
