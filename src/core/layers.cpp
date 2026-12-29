#include "layers.h"

#include <cmath>
#include <set>

namespace ap {

const char* channelName(int c) {
    static const char* n[] = {"BaseColor", "Roughness", "Metallic", "Normal", "Height", "AO", "Opacity", "Emissive"};
    return n[c];
}

Rgba channelDefault(int c) {
    switch (c) {
    case BaseColor: return {128, 128, 128, 255};
    case Roughness: return {140, 140, 140, 255};
    case Metallic: return {0, 0, 0, 255};
    case Normal: return {128, 128, 255, 255};
    case Height: return {128, 128, 128, 255};
    case Emissive: return {0, 0, 0, 255};
    default: return {255, 255, 255, 255};
    }
}

const char* blendName(Blend b) {
    static const char* n[] = {"Normal", "Multiply", "Screen", "Overlay", "Add", "Subtract", "Soft Light", "Hard Light"};
    return n[int(b)];
}

static float blend1(Blend m, float b, float t) {
    switch (m) {
    case Blend::Multiply: return b * t;
    case Blend::Screen: return 1 - (1 - b) * (1 - t);
    case Blend::Overlay: return b < 0.5f ? 2 * b * t : 1 - 2 * (1 - b) * (1 - t);
    case Blend::Add: return std::min(1.f, b + t);
    case Blend::Subtract: return std::max(0.f, b - t);
    case Blend::SoftLight: { // W3C compositing definition
        if (t <= 0.5f) return b - (1 - 2 * t) * b * (1 - b);
        const float d = b <= 0.25f ? ((16 * b - 12) * b + 4) * b : std::sqrt(b);
        return b + (2 * t - 1) * (d - b);
    }
    case Blend::HardLight: return t < 0.5f ? 2 * b * t : 1 - 2 * (1 - b) * (1 - t);
    default: return t;
    }
}

glm::vec3 blendRgb(Blend m, glm::vec3 b, glm::vec3 t) {
    return {blend1(m, b.r, t.r), blend1(m, b.g, t.g), blend1(m, b.b, t.b)};
}

float Layer::maskAt(int x, int y) const {
    if (!hasMask) return 1.f;
    float v = mask.get(x, y, {maskBase, maskBase, maskBase, 255}).r / 255.f;
    if (maskInvert) v = 1 - v;
    return 1 - maskOpacity * (1 - v); // mask opacity fades the mask's effect
}

Layer TextureSet::makeLayer(LayerType type, const std::string& n) {
    Layer l;
    l.id = nextId++;
    l.name = n;
    l.type = type;
    for (int c = 0; c < ChannelCount; ++c) {
        l.px[c] = TiledImage(size);
        l.fill[c] = channelDefault(c);
    }
    l.mask = TiledImage(size);
    return l;
}

static std::vector<Layer>* findList(std::vector<Layer>& list, uint64_t id, size_t* index) {
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].id == id) { if (index) *index = i; return &list; }
        if (auto* r = findList(list[i].children, id, index)) return r;
    }
    return nullptr;
}

std::vector<Layer>* TextureSet::parentList(uint64_t id, size_t* index) { return findList(layers, id, index); }

Layer* TextureSet::find(uint64_t id) {
    size_t i = 0;
    auto* l = parentList(id, &i);
    return l ? &(*l)[i] : nullptr;
}

Layer& TextureSet::add(LayerType type, const std::string& n, uint64_t parent) {
    Layer l = makeLayer(type, n);
    Layer* p = parent ? find(parent) : nullptr;
    auto& list = p && p->type == LayerType::Group ? p->children : layers;
    list.push_back(std::move(l));
    return list.back();
}

bool TextureSet::remove(uint64_t id) {
    size_t i = 0;
    auto* l = parentList(id, &i);
    if (!l) return false;
    l->erase(l->begin() + i);
    return true;
}

uint64_t TextureSet::duplicate(uint64_t id) {
    size_t i = 0;
    auto* l = parentList(id, &i);
    if (!l) return 0;
    Layer copy = (*l)[i];
    copy.name += " copy";
    auto renumber = [this](auto&& self, Layer& x) -> void {
        x.id = nextId++;
        for (auto& c : x.children) self(self, c);
    };
    renumber(renumber, copy);
    const uint64_t nid = copy.id;
    l->insert(l->begin() + i + 1, std::move(copy));
    return nid;
}

bool TextureSet::move(uint64_t id, int delta) {
    size_t i = 0;
    auto* l = parentList(id, &i);
    if (!l) return false;
    const long j = long(i) + delta;
    if (j < 0 || j >= long(l->size())) return false;
    std::swap((*l)[i], (*l)[size_t(j)]);
    return true;
}

bool TextureSet::intoGroup(uint64_t id) {
    size_t i = 0;
    auto* l = parentList(id, &i);
    if (!l || i == 0 || (*l)[i - 1].type != LayerType::Group) return false;
    Layer x = std::move((*l)[i]);
    l->erase(l->begin() + i);
    (*l)[i - 1].children.push_back(std::move(x));
    return true;
}

bool TextureSet::outOfGroup(uint64_t id) {
    size_t i = 0;
    auto* inner = parentList(id, &i);
    if (!inner || inner == &layers) return false;
    auto findOwner = [&](auto&& self, std::vector<Layer>& list) -> uint64_t {
        for (auto& x : list) {
            if (&x.children == inner) return x.id;
            if (uint64_t r = self(self, x.children)) return r;
        }
        return 0;
    };
    const uint64_t owner = findOwner(findOwner, layers);
    Layer x = std::move((*inner)[i]);
    inner->erase(inner->begin() + i);
    size_t gi = 0;
    auto* gl = parentList(owner, &gi);
    gl->insert(gl->begin() + gi + 1, std::move(x));
    return true;
}

bool TextureSet::isLocked(uint64_t id) const {
    auto walk = [&](auto&& self, const std::vector<Layer>& list, bool locked) -> int {
        for (const auto& x : list) {
            if (x.id == id) return locked || x.locked;
            const int r = self(self, x.children, locked || x.locked);
            if (r >= 0) return r;
        }
        return -1;
    };
    return walk(walk, layers, false) == 1;
}

void TextureSet::addMask(uint64_t id, bool white) {
    if (Layer* l = find(id)) {
        l->hasMask = true;
        l->maskInvert = false;
        l->maskBase = white ? 255 : 0;
        l->mask.clear();
    }
}

static void over(glm::vec4& dst, glm::vec4 src, float a, Blend mode, bool isNormal) {
    a *= src.a;
    if (a <= 0) return;
    glm::vec3 c = blendRgb(mode, glm::vec3(dst), glm::vec3(src));
    // Blend with the destination only as far as the destination has coverage.
    c = glm::mix(glm::vec3(src), c, dst.a);
    const float outA = a + dst.a * (1 - a);
    glm::vec3 rgb = (c * a + glm::vec3(dst) * dst.a * (1 - a)) / outA;
    if (isNormal) {
        const glm::vec3 n = rgb * 2.f - 1.f;
        if (glm::length(n) > 1e-4f) rgb = glm::normalize(n) * 0.5f + 0.5f;
    }
    dst = glm::vec4(rgb, outA);
}

static void compositeList(const std::vector<Layer>& list, int ch, const Rect& r, std::vector<glm::vec4>& out) {
    for (const Layer& l : list) {
        if (!l.visible || l.opacity <= 0) continue;
        if (l.type == LayerType::Group) {
            std::vector<glm::vec4> g(out.size(), glm::vec4(0));
            compositeList(l.children, ch, r, g);
            size_t i = 0;
            for (int y = r.y0; y < r.y1; ++y)
                for (int x = r.x0; x < r.x1; ++x, ++i)
                    over(out[i], g[i], l.opacity * l.maskAt(x, y), l.blend, ch == Normal);
            continue;
        }
        if (!(l.channels & (1u << ch))) continue;
        const bool isFill = l.type == LayerType::Fill;
        if (!isFill && l.px[ch].empty()) continue;
        const glm::vec4 fc = toVec(l.fill[ch]);
        size_t i = 0;
        for (int y = r.y0; y < r.y1; ++y)
            for (int x = r.x0; x < r.x1; ++x, ++i) {
                const glm::vec4 s = isFill ? fc : toVec(l.px[ch].get(x, y));
                if (s.a > 0) over(out[i], s, l.opacity * l.maskAt(x, y), l.blend, ch == Normal);
            }
    }
}

void TextureSet::composite(int ch, const Rect& r, Rgba* out) const {
    std::vector<glm::vec4> buf(size_t(r.w()) * r.h(), toVec(channelDefault(ch)));
    compositeList(layers, ch, r, buf);
    for (size_t i = 0; i < buf.size(); ++i) out[i] = toRgba(buf[i]);
}

Image8 TextureSet::composite(int ch) const {
    Image8 img(size, size);
    composite(ch, {0, 0, size, size}, img.px.data());
    return img;
}

Image8 TextureSet::finalNormal(float strength) const {
    const Image8 h = composite(Height);
    Image8 n = composite(Normal);
    const float k = strength * size / 1024.f;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const float dx = (h.at(std::min(x + 1, size - 1), y).r - h.at(std::max(x - 1, 0), y).r) / 255.f;
            const float dy = (h.at(x, std::max(y - 1, 0)).r - h.at(x, std::min(y + 1, size - 1)).r) / 255.f;
            if (dx == 0 && dy == 0) continue;
            const glm::vec3 base = glm::vec3(toVec(n.at(x, y))) * 2.f - 1.f;
            const glm::vec3 v = glm::normalize(glm::vec3(base.x - dx * k, base.y - dy * k, std::max(base.z, 0.05f)));
            n.at(x, y) = toRgba(glm::vec4(v * 0.5f + 0.5f, 1));
        }
    return n;
}

void TextureSet::resize(int newSize) {
    if (newSize == size) return;
    auto scale = [&](const TiledImage& src, Rgba missing) {
        TiledImage out(newSize);
        if (src.empty()) return out;
        const double s = double(size) / newSize;
        for (int y = 0; y < newSize; ++y)
            for (int x = 0; x < newSize; ++x)
                out.set(x, y, src.get(std::min(size - 1, int((x + 0.5) * s)), std::min(size - 1, int((y + 0.5) * s)), missing), missing);
        return out;
    };
    auto walk = [&](auto&& self, std::vector<Layer>& list) -> void {
        for (auto& l : list) {
            for (auto& p : l.px) p = scale(p, {});
            l.mask = scale(l.mask, {l.maskBase, l.maskBase, l.maskBase, 255});
            self(self, l.children);
        }
    };
    walk(walk, layers);
    size = newSize;
}

size_t TextureSet::memoryBytes() const {
    std::set<const Tile*> seen;
    auto add = [&](const TiledImage& t) {
        for (size_t i = 0; i < t.tileCount(); ++i)
            if (t.tile(i)) seen.insert(t.tile(i).get());
    };
    auto walk = [&](auto&& self, const std::vector<Layer>& list) -> void {
        for (const auto& l : list) {
            for (const auto& p : l.px) add(p);
            add(l.mask);
            self(self, l.children);
        }
    };
    walk(walk, layers);
    return seen.size() * sizeof(Tile);
}

} // namespace ap
