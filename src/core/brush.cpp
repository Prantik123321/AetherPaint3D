#include "brush.h"

#include <cmath>
#include <set>
#include <sstream>

namespace ap {

using glm::vec2;
using glm::vec3;
using glm::vec4;

const char* brushName(BrushKind k) {
    static const char* n[] = {"Basic", "Soft", "Hard", "Airbrush", "Pencil", "Eraser", "Smudge", "Blur", "Sharpen", "Clone",
                              "Spray", "Noise", "Texture", "Stamp", "Edge Wear", "Height", "Normal Detail", "Grunge", "Dirt", "Metallic", "Cloud"};
    return n[int(k)];
}

const char* brushCategory(BrushKind k) {
    switch (k) {
    case BrushKind::Basic: case BrushKind::Soft: case BrushKind::Hard: case BrushKind::Airbrush: case BrushKind::Pencil: return "Painting";
    case BrushKind::Eraser: case BrushKind::Smudge: case BrushKind::Blur: case BrushKind::Sharpen: case BrushKind::Clone: return "Editing";
    case BrushKind::Spray: case BrushKind::Noise: case BrushKind::Texture: case BrushKind::Stamp: case BrushKind::Cloud: return "Effects";
    case BrushKind::Height: case BrushKind::NormalDetail: case BrushKind::Metallic: return "Surface";
    default: return "Weathering";
    }
}

Brush brushPreset(BrushKind k) {
    Brush b;
    b.kind = k;
    b.name = brushName(k);
    for (int c = 0; c < ChannelCount; ++c) b.value[c] = toVec(channelDefault(c));
    b.value[BaseColor] = {0.8f, 0.15f, 0.1f, 1};
    switch (k) {
    case BrushKind::Soft: b.hardness = 0; break;
    case BrushKind::Hard: b.hardness = 1; break;
    case BrushKind::Airbrush: b.hardness = 0; b.flow = 0.12f; break;
    case BrushKind::Pencil: b.radius = 0.03f; b.hardness = 0.8f; b.pressureSize = false; b.pressureOpacity = true; break;
    case BrushKind::Eraser: b.hardness = 0.8f; break;
    case BrushKind::Smudge: b.strength = 0.8f; b.spacing = 0.1f; break;
    case BrushKind::Blur: b.strength = 0.9f; break;
    case BrushKind::Sharpen: b.strength = 0.5f; break;
    case BrushKind::Spray: b.radius = 0.2f; b.spacing = 0.35f; b.jitter = 0.5f; break;
    case BrushKind::Noise: b.texScale = 8; break;
    case BrushKind::Stamp: b.radius = 0.25f; b.pressureSize = false; break;
    case BrushKind::EdgeWear:
        b.radius = 0.35f; b.hardness = 0.7f; b.strength = 0.4f;
        b.channels = (1u << BaseColor) | (1u << Roughness) | (1u << Metallic);
        b.value[BaseColor] = {0.75f, 0.73f, 0.7f, 1}; b.value[Roughness] = vec4(vec3(0.3f), 1); b.value[Metallic] = vec4(1);
        break;
    case BrushKind::Height: b.channels = 1u << Height; b.hardness = 0.3f; break;
    case BrushKind::NormalDetail: b.channels = 1u << Normal; b.spacing = 2.2f; b.pressureSize = false; b.radius = 0.07f; break;
    case BrushKind::Grunge:
        b.radius = 0.3f; b.hardness = 0.2f; b.channels = (1u << BaseColor) | (1u << Roughness);
        b.value[BaseColor] = {0.16f, 0.13f, 0.1f, 1}; b.value[Roughness] = vec4(vec3(0.85f), 1);
        break;
    case BrushKind::Dirt:
        b.radius = 0.3f; b.hardness = 0.1f; b.opacity = 0.85f;
        b.channels = (1u << BaseColor) | (1u << Roughness) | (1u << Metallic);
        b.value[BaseColor] = {0.29f, 0.2f, 0.11f, 1}; b.value[Roughness] = vec4(vec3(0.95f), 1); b.value[Metallic] = vec4(0, 0, 0, 1);
        break;
    case BrushKind::Metallic:
        b.channels = (1u << BaseColor) | (1u << Roughness) | (1u << Metallic);
        b.value[BaseColor] = {0.72f, 0.74f, 0.78f, 1}; b.value[Roughness] = vec4(vec3(0.28f), 1); b.value[Metallic] = vec4(1);
        break;
    case BrushKind::Cloud:
        b.radius = 0.28f; b.hardness = 0.12f; b.flow = 0.32f; b.spacing = 0.22f;
        b.jitter = 0.18f; b.scatter = 0.12f;
        b.channels = 1u << BaseColor;
        b.value[BaseColor] = {0.78f, 0.82f, 0.9f, 1};
        break;
    default: break;
    }
    return b;
}

std::string brushToText(const Brush& b) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << "APBRUSH 1\n" << int(b.kind) << ' ' << b.radius << ' ' << b.opacity << ' ' << b.flow << ' ' << b.hardness << ' '
      << b.spacing << ' ' << b.rotation << ' ' << b.jitter << ' ' << b.scatter << ' ' << b.strength << ' ' << b.texScale << ' '
      << b.pressureSize << ' ' << b.pressureOpacity << ' ' << b.subtract << ' ' << b.channels << '\n';
    for (const auto& v : b.value) o << v.r << ' ' << v.g << ' ' << v.b << ' ' << v.a << '\n';
    o << b.name << '\n';
    return o.str();
}

Brush brushFromText(const std::string& s) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    std::string magic;
    int version = 0, kind = -1;
    in >> magic >> version >> kind;
    if (magic != "APBRUSH" || version != 1 || kind < 0 || kind >= int(BrushKind::Count))
        throw std::runtime_error("Not a brush preset file");
    Brush b = brushPreset(BrushKind(kind));
    in >> b.radius >> b.opacity >> b.flow >> b.hardness >> b.spacing >> b.rotation >> b.jitter >> b.scatter >> b.strength >>
        b.texScale >> b.pressureSize >> b.pressureOpacity >> b.subtract >> b.channels;
    for (auto& v : b.value) in >> v.r >> v.g >> v.b >> v.a;
    if (!in) throw std::runtime_error("Damaged brush preset file");
    std::getline(in >> std::ws, b.name);
    b.radius = glm::clamp(b.radius, 0.001f, 10.f);
    b.spacing = glm::clamp(b.spacing, 0.02f, 5.f);
    return b;
}

// ---------------------------------------------------------------- edges

static uint64_t cellKey(glm::ivec3 c) {
    return (uint64_t(c.x & 0x1fffff) << 42) | (uint64_t(c.y & 0x1fffff) << 21) | uint64_t(c.z & 0x1fffff);
}

void EdgeField::build(const Mesh& m, float width) {
    width_ = width;
    grid_.clear();
    glm::vec3 lo, hi;
    m.bounds(lo, hi);
    const float q = std::max(glm::length(hi - lo), 1e-6f) * 1e-5f;
    auto key = [&](vec3 p) {
        const glm::ivec3 i = glm::ivec3(glm::round((p - lo) / q));
        return std::array<int, 3>{i.x, i.y, i.z};
    };
    struct E { vec3 a, b, n, opp; };
    std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, E> open;
    for (size_t t = 0; t < m.triCount(); ++t) {
        const vec3 n = m.faceNormal(t);
        for (int k = 0; k < 3; ++k) {
            const vec3 a = m.vert(t, k).p, b = m.vert(t, (k + 1) % 3).p, o = m.vert(t, (k + 2) % 3).p;
            auto ka = key(a), kb = key(b);
            if (kb < ka) std::swap(ka, kb);
            auto [it, added] = open.try_emplace({ka, kb}, E{a, b, n, o});
            if (added) continue;
            const E& e = it->second;
            if (glm::dot(e.n, n) < 0.85f && glm::dot(e.n, o - a) < 0) { // sharp and convex
                std::set<uint64_t> cells;
                const int steps = std::min(4096, int(glm::length(b - a) / (width * 0.5f)) + 1);
                for (int s = 0; s <= steps; ++s) {
                    const glm::ivec3 c = glm::ivec3(glm::floor(glm::mix(a, b, float(s) / steps) / width));
                    for (int x = -1; x <= 1; ++x)
                        for (int y = -1; y <= 1; ++y)
                            for (int z = -1; z <= 1; ++z) cells.insert(cellKey(c + glm::ivec3(x, y, z)));
                }
                for (auto c : cells) grid_[c].push_back({a, b});
            }
        }
    }
}

float EdgeField::at(vec3 p) const {
    const auto it = grid_.find(cellKey(glm::ivec3(glm::floor(p / width_))));
    if (it == grid_.end()) return 0;
    float best = width_;
    for (const auto& s : it->second) {
        const vec3 ab = s.b - s.a;
        const float t = glm::clamp(glm::dot(p - s.a, ab) / std::max(glm::dot(ab, ab), 1e-12f), 0.f, 1.f);
        best = std::min(best, glm::length(p - s.a - ab * t));
    }
    return 1 - best / width_;
}

// ---------------------------------------------------------------- texel maps

static vec2 texelPos(const Mesh& m, uint32_t tri, int k, int size) {
    const vec2 uv = m.vert(tri, k).uv;
    return {uv.x * size - 0.5f, (1 - uv.y) * size - 0.5f};
}

static bool barycentric(const Mesh& m, uint32_t tri, float x, float y, int size, vec3& b) {
    const vec2 a = texelPos(m, tri, 0, size), e1 = texelPos(m, tri, 1, size) - a, e2 = texelPos(m, tri, 2, size) - a;
    const float det = e1.x * e2.y - e2.x * e1.y;
    if (std::abs(det) < 1e-8f) return false;
    const vec2 p = vec2(x, y) - a;
    b.y = (p.x * e2.y - e2.x * p.y) / det;
    b.z = (e1.x * p.y - p.x * e1.y) / det;
    b.x = 1 - b.y - b.z;
    return true;
}

void TexelMap::build(const Mesh& m, uint32_t material, int sz) {
    size = sz;
    owner.assign(size_t(sz) * sz, -1);
    inside.assign(size_t(sz) * sz, 0);
    for (uint32_t t = 0; t < m.triCount(); ++t) {
        if (m.triMat[t] != material) continue;
        const vec2 a = texelPos(m, t, 0, sz), b = texelPos(m, t, 1, sz), c = texelPos(m, t, 2, sz);
        const vec2 lo = glm::min(a, glm::min(b, c)), hi = glm::max(a, glm::max(b, c));
        const int x0 = std::max(0, int(std::floor(lo.x))), x1 = std::min(sz - 1, int(std::ceil(hi.x)));
        const int y0 = std::max(0, int(std::floor(lo.y))), y1 = std::min(sz - 1, int(std::ceil(hi.y)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                vec3 w;
                if (barycentric(m, t, float(x), float(y), sz, w) && w.x >= -1e-4f && w.y >= -1e-4f && w.z >= -1e-4f) {
                    owner[size_t(y) * sz + x] = int32_t(t);
                    inside[size_t(y) * sz + x] = 1;
                }
            }
    }
    for (int pass = 0; pass < 4; ++pass) {
        const std::vector<int32_t> prev = owner;
        for (int y = 0; y < sz; ++y)
            for (int x = 0; x < sz; ++x) {
                const size_t i = size_t(y) * sz + x;
                if (prev[i] >= 0) continue;
                if (x > 0 && prev[i - 1] >= 0) owner[i] = prev[i - 1];
                else if (x + 1 < sz && prev[i + 1] >= 0) owner[i] = prev[i + 1];
                else if (y > 0 && prev[i - sz] >= 0) owner[i] = prev[i - sz];
                else if (y + 1 < sz && prev[i + sz] >= 0) owner[i] = prev[i + sz];
            }
    }
}

TexelGeom texelGeom(const Mesh& m, uint32_t tri, int x, int y, int size, float* inside) {
    vec3 w(1.f / 3);
    barycentric(m, tri, float(x), float(y), size, w);
    if (inside) *inside = std::min({w.x, w.y, w.z});
    w = glm::max(w, vec3(0));
    w /= w.x + w.y + w.z;
    const Vertex &a = m.vert(tri, 0), &b = m.vert(tri, 1), &c = m.vert(tri, 2);
    TexelGeom g;
    g.pos = a.p * w.x + b.p * w.y + c.p * w.z;
    g.n = glm::normalize(a.n * w.x + b.n * w.y + c.n * w.z);
    const vec3 t = vec3(a.t) * w.x + vec3(b.t) * w.y + vec3(c.t) * w.z;
    g.t = glm::normalize(t - g.n * glm::dot(g.n, t) + vec3(1e-9f));
    g.b = glm::cross(g.n, g.t) * a.t.w;
    return g;
}

// ---------------------------------------------------------------- painter

void Painter::setMesh(const Mesh* m, const Bvh* b) {
    end();
    mesh_ = m;
    bvh_ = b;
    maps_.clear();
    edgeWidth_ = 0;
    hasSource_ = false;
}

const TexelMap& Painter::texelMap(uint32_t material, int size) {
    auto& map = maps_[{material, size}];
    if (!map.size) map.build(*mesh_, material, size);
    return map;
}

void Painter::begin(TextureSet& set, uint32_t material, uint64_t layer, const Brush& brush, bool paintMask) {
    end();
    Layer* l = set.find(layer);
    if (!mesh_ || !l || set.isLocked(layer)) return;
    if (l->type == LayerType::Fill || l->type == LayerType::Group) paintMask = true;
    if (paintMask && !l->hasMask) return;
    set_ = &set;
    map_ = &texelMap(material, set.size);
    material_ = material;
    layer_ = layer;
    brush_ = brush;
    mask_ = paintMask;
    before_ = *l;
    coverage_.clear();
    const size_t n = size_t(set.size) * set.size;
    if (stamp_.size() != n) { stamp_.assign(n, 0); slot_.assign(n, 0); dabId_ = 0; }
    hasLast_ = false;
    travelled_ = 0;
    dabs_ = 0;
    smudgeDelta_ = vec3(0);
    if (brush.kind == BrushKind::EdgeWear) {
        const float width = 0.03f + brush.strength * 0.15f;
        if (width != edgeWidth_) { edges_.build(*mesh_, width); edgeWidth_ = width; }
    }
}

void Painter::end() {
    set_ = nullptr;
    before_ = Layer();
    coverage_.clear();
}

Rect Painter::stroke(const Hit& h, float pressure) {
    Rect r;
    if (!set_) return r;
    if (!hasLast_) {
        hasLast_ = true;
        last_ = h;
        lastDab_ = h.pos;
        if (brush_.kind == BrushKind::Clone && hasSource_ && !cloneOffsetSet_) {
            cloneOffset_ = cloneSource_ - h.pos;
            cloneOffsetSet_ = true;
        }
        return dab(h, pressure);
    }
    if (brush_.kind == BrushKind::Stamp) return r; // one print per click
    const float dist = glm::length(h.pos - last_.pos);
    const float step = std::max(brush_.spacing, 0.02f) * brush_.radius * (brush_.pressureSize ? std::max(pressure, 0.2f) : 1.f);
    if (dist > brush_.radius * 8) { // jumped to another part of the model
        travelled_ = 0;
        lastDab_ = h.pos;
        r.add(dab(h, pressure));
    } else {
        float along = step - travelled_;
        for (; along <= dist; along += step) {
            const float f = along / dist;
            Hit p = h;
            p.pos = glm::mix(last_.pos, h.pos, f);
            p.n = glm::normalize(glm::mix(last_.n, h.n, f) + vec3(1e-9f));
            smudgeDelta_ = p.pos - lastDab_;
            lastDab_ = p.pos;
            r.add(dab(p, pressure));
        }
        travelled_ = dist - (along - step);
    }
    last_ = h;
    return r;
}

Rect Painter::dwell(const Hit& h, float pressure) {
    if (!set_ || brush_.kind != BrushKind::Airbrush) return {};
    return dab(h, pressure);
}

// Finds the texel closest to surface point p (searching along the normal).
bool Painter::sampleAt(vec3 p, vec3 n, float r, int& x, int& y) const {
    Hit h;
    if (!bvh_->raycast(p + n * r, -n, h, 2 * r) || mesh_->triMat[h.tri] != material_) return false;
    x = glm::clamp(int(h.uv.x * set_->size), 0, set_->size - 1);
    y = glm::clamp(int((1 - h.uv.y) * set_->size), 0, set_->size - 1);
    return true;
}

static float starAlpha(vec2 p) {
    const float a = std::atan2(p.y, p.x), r = glm::length(p);
    const float edge = 0.62f + 0.33f * std::cos(5 * a - 1.5707963f * 5);
    return glm::clamp((edge - r) * 20.f, 0.f, 1.f);
}

Rect Painter::dab(const Hit& hit, float pressure) {
    Rect dirty;
    Layer* layer = set_->find(layer_);
    if (!layer) return dirty;
    const BrushKind kind = brush_.kind;
    float radius = brush_.radius * (brush_.pressureSize ? std::max(pressure, 0.05f) : 1.f);
    radius *= 1 - brush_.jitter * rng_.next() * 0.7f;

    const vec3 n = hit.n;
    vec3 up = std::abs(n.y) < 0.95f ? vec3(0, 1, 0) : vec3(0, 0, -1);
    const vec3 e1 = glm::normalize(glm::cross(up, n)), e2 = glm::cross(n, e1);
    const float ang = glm::radians(brush_.rotation) + brush_.jitter * rng_.next() * 6.2831853f;
    const vec3 ax = e1 * std::cos(ang) + e2 * std::sin(ang);
    const vec3 ay = e2 * std::cos(ang) - e1 * std::sin(ang);
    vec3 c = hit.pos;
    c += (e1 * (rng_.next() * 2 - 1) + e2 * (rng_.next() * 2 - 1)) * (brush_.scatter * radius);

    std::array<vec2, 28> drops;
    if (kind == BrushKind::Spray)
        for (auto& d : drops) {
            const float a = rng_.next() * 6.2831853f, q = std::sqrt(rng_.next());
            d = vec2(std::cos(a), std::sin(a)) * q * 0.92f;
        }

    // 1. Collect the texels under the brush.
    std::vector<Texel> texels;
    ++dabId_;
    const int size = set_->size;
    bvh_->querySphere(c, radius, tris_);
    for (uint32_t tri : tris_) {
        if (mesh_->triMat[tri] != material_ || glm::dot(mesh_->faceNormal(tri), n) < -0.2f) continue;
        const vec2 a = texelPos(*mesh_, tri, 0, size), b = texelPos(*mesh_, tri, 1, size), cc = texelPos(*mesh_, tri, 2, size);
        vec2 lo = glm::min(a, glm::min(b, cc)) - 5.f, hi = glm::max(a, glm::max(b, cc)) + 5.f;
        // Narrow the box to the part of the triangle's UVs the brush can reach.
        const vec3 p0 = mesh_->vert(tri, 0).p, v1 = mesh_->vert(tri, 1).p - p0, v2 = mesh_->vert(tri, 2).p - p0;
        const float g11 = glm::dot(v1, v1), g12 = glm::dot(v1, v2), g22 = glm::dot(v2, v2), det = g11 * g22 - g12 * g12;
        if (det > 1e-14f) {
            const float r1 = glm::dot(c - p0, v1), r2 = glm::dot(c - p0, v2);
            const vec2 centre = a + (b - a) * ((g22 * r1 - g12 * r2) / det) + (cc - a) * ((g11 * r2 - g12 * r1) / det);
            const vec3 gu = (v1 * (g22 * (b.x - a.x) - g12 * (cc.x - a.x)) + v2 * (g11 * (cc.x - a.x) - g12 * (b.x - a.x))) / det;
            const vec3 gv = (v1 * (g22 * (b.y - a.y) - g12 * (cc.y - a.y)) + v2 * (g11 * (cc.y - a.y) - g12 * (b.y - a.y))) / det;
            const vec2 ext(glm::length(gu) * radius + 2, glm::length(gv) * radius + 2);
            lo = glm::max(lo, centre - ext);
            hi = glm::min(hi, centre + ext);
        }
        const int x0 = std::max(0, int(std::floor(lo.x))), x1 = std::min(size - 1, int(std::ceil(hi.x)));
        const int y0 = std::max(0, int(std::floor(lo.y))), y1 = std::min(size - 1, int(std::ceil(hi.y)));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const size_t i = size_t(y) * size + x;
                const bool own = map_->owner[i] == int32_t(tri);
                float in = -1;
                vec3 bw;
                if (!own) { // overlapping UVs: accept strictly covered texels too
                    if (!barycentric(*mesh_, tri, float(x), float(y), size, bw) || std::min({bw.x, bw.y, bw.z}) < 0) continue;
                }
                const TexelGeom g = texelGeom(*mesh_, tri, x, y, size, &in);
                const vec3 d = g.pos - c;
                const float dist = glm::length(d) / radius;
                if (dist >= 1) continue;
                const vec2 local(glm::dot(d, ax) / radius, glm::dot(d, ay) / radius);

                float w;
                const float hard = glm::clamp(brush_.hardness, 0.f, 0.995f);
                if (kind == BrushKind::Hard) w = glm::clamp((1 - dist) * radius * size * 0.5f, 0.f, 1.f);
                else if (kind == BrushKind::Airbrush) w = std::exp(-4.f * dist * dist) * (1 - dist * dist);
                else w = 1 - glm::smoothstep(hard, 1.f, dist);

                switch (kind) {
                case BrushKind::Pencil: w *= 0.35f + 0.65f * noise3(g.pos * 220.f); break;
                case BrushKind::Spray: {
                    float s = 0;
                    for (const auto& q : drops) s = std::max(s, 1 - glm::smoothstep(0.04f, 0.08f, glm::length(local - q)));
                    w = s;
                    break;
                }
                case BrushKind::Noise: w *= glm::smoothstep(0.35f, 0.65f, noise3(g.pos * brush_.texScale * 6.f)); break;
                case BrushKind::Cloud: {
                    const float broad = fbm(g.pos * brush_.texScale * 1.15f, 5);
                    const float wisps = fbm(g.pos * brush_.texScale * 3.8f + vec3(17.3f, 4.1f, 9.7f), 3);
                    w *= glm::smoothstep(0.34f, 0.72f, broad * 0.72f + wisps * 0.28f);
                    break;
                }
                case BrushKind::Stamp:
                    if (brush_.alpha) {
                        const bool in2 = std::abs(local.x) < 1 && std::abs(local.y) < 1;
                        w = in2 ? brush_.alpha->sample(local.x * 0.4999f + 0.5f, local.y * 0.4999f + 0.5f).r : 0;
                    } else w = starAlpha(local);
                    break;
                case BrushKind::EdgeWear: w *= glm::smoothstep(0.f, 0.5f, edges_.at(g.pos) - 0.6f * fbm(g.pos * brush_.texScale * 5.f)); break;
                case BrushKind::Grunge: w *= glm::smoothstep(0.45f, 0.62f, fbm(g.pos * brush_.texScale * 1.7f, 5)); break;
                case BrushKind::Dirt:
                    w *= glm::smoothstep(0.35f, 0.75f, fbm(g.pos * brush_.texScale * 3.f, 5) + 0.18f * std::max(0.f, -g.n.y));
                    break;
                default: break;
                }
                if (brush_.alpha && kind != BrushKind::Stamp)
                    w *= brush_.alpha->sample(local.x * 0.4999f + 0.5f, local.y * 0.4999f + 0.5f).r;
                if (w <= 0.001f) continue;

                if (stamp_[i] == dabId_) {
                    Texel& t = texels[slot_[i]];
                    t.w = std::max(t.w, w);
                } else {
                    stamp_[i] = dabId_;
                    slot_[i] = uint32_t(texels.size());
                    texels.push_back({x, y, w, g, local});
                }
            }
    }
    if (texels.empty()) return dirty;
    ++dabs_;
    for (const auto& t : texels) dirty.add(t.x, t.y);

    const float flow = brush_.flow * (brush_.pressureOpacity ? pressure : 1.f);
    const Layer pre = *layer; // cheap copy-on-write snapshot for neighbour reads
    const uint8_t mb = layer->maskBase;
    const Rgba maskDefault{mb, mb, mb, 255};

    auto targets = [&](int ch) {
        const bool modifies = kind == BrushKind::Eraser || kind == BrushKind::Smudge || kind == BrushKind::Blur ||
                              kind == BrushKind::Sharpen || kind == BrushKind::Clone;
        if (modifies) return !pre.px[ch].empty() || (kind == BrushKind::Clone && !before_.px[ch].empty());
        return (brush_.channels & (1u << ch)) != 0;
    };

    // 2. Apply to the mask, or to every targeted channel.
    for (int ch = 0; ch < (mask_ ? 1 : int(ChannelCount)); ++ch) {
        if (!mask_ && !targets(ch)) continue;
        TiledImage& img = mask_ ? layer->mask : layer->px[ch];
        const TiledImage& src = mask_ ? pre.mask : pre.px[ch];
        const TiledImage& orig = mask_ ? before_.mask : before_.px[ch];
        const Rgba miss = mask_ ? maskDefault : Rgba{};
        for (const Texel& t : texels) {
            const uint32_t key = uint32_t(t.y * size + t.x);
            const float amount = glm::clamp(t.w * brush_.strength, 0.f, 1.f);
            auto read = [&](const TiledImage& im, int x, int y) { return toVec(im.get(x, y, miss)); };
            auto premul = [](vec4 v) { return vec4(vec3(v) * v.a, v.a); };
            auto unpremul = [](vec4 v) { return v.a > 1e-4f ? vec4(vec3(v) / v.a, v.a) : vec4(0); };

            if (kind == BrushKind::Smudge || kind == BrushKind::Blur || kind == BrushKind::Sharpen) {
                const vec4 cur = read(src, t.x, t.y);
                vec4 out = cur;
                if (kind == BrushKind::Smudge) {
                    int sx, sy;
                    if (!sampleAt(t.g.pos - smudgeDelta_, t.g.n, radius, sx, sy)) continue;
                    out = unpremul(glm::mix(premul(cur), premul(read(src, sx, sy)), amount));
                } else {
                    const int step = std::max(1, size / 512);
                    vec4 sum(0);
                    for (int j = -2; j <= 2; ++j)
                        for (int i = -2; i <= 2; ++i)
                            sum += premul(read(src, glm::clamp(t.x + i * step, 0, size - 1), glm::clamp(t.y + j * step, 0, size - 1)));
                    sum /= 25.f;
                    const vec4 p = premul(cur);
                    const vec4 v = kind == BrushKind::Blur ? glm::mix(p, sum, amount) : glm::clamp(p + (p - sum) * amount, 0.f, 1.f);
                    out = unpremul(v);
                }
                img.set(t.x, t.y, toRgba(out), miss);
                continue;
            }

            float& cov = coverage_[key];
            // Coverage accumulates with flow and never exceeds opacity; it is shared by all channels.
            float alpha = cov;
            const float goal = brush_.opacity;
            if (alpha < goal) alpha += (goal - alpha) * glm::clamp(t.w * flow, 0.f, 1.f);
            const vec4 base = read(orig, t.x, t.y);

            if (kind == BrushKind::Eraser) {
                if (mask_) img.set(t.x, t.y, toRgba(vec4(vec3(base) * (1 - alpha), 1)), miss);
                else img.set(t.x, t.y, toRgba(vec4(vec3(base), base.a * (1 - alpha))));
                continue;
            }

            vec4 paint = brush_.value[mask_ ? int(BaseColor) : ch];
            if (kind == BrushKind::Clone) {
                int sx, sy;
                if (!hasSource_ || !sampleAt(t.g.pos + cloneOffset_, t.g.n, radius, sx, sy)) continue;
                paint = read(orig, sx, sy);
                if (paint.a <= 0) continue;
            } else if (mask_) {
                paint = vec4(vec3(glm::dot(vec3(paint), vec3(0.2126f, 0.7152f, 0.0722f))), 1);
            } else if (kind == BrushKind::Texture && ch == BaseColor) {
                if (brush_.texture) paint = brush_.texture->sample(t.local.x * brush_.texScale * 0.25f, t.local.y * brush_.texScale * 0.25f);
                else { // built-in checker, fixed to the model
                    const glm::ivec3 q = glm::ivec3(glm::floor(t.g.pos * brush_.texScale * 2.f));
                    if ((q.x + q.y + q.z) & 1) paint = vec4(vec3(paint) * 0.35f, 1);
                }
            } else if (kind == BrushKind::Noise && (ch == BaseColor || ch == Emissive)) {
                paint = vec4(vec3(paint) * (0.6f + 0.8f * noise3(t.g.pos * brush_.texScale * 13.f)), 1);
            } else if (kind == BrushKind::Height && ch == Height) {
                paint = vec4(vec3(0.5f + (brush_.subtract ? -0.5f : 0.5f) * brush_.strength), 1);
            } else if (kind == BrushKind::NormalDetail && ch == Normal) {
                // A rivet-like dome, rotated from the brush frame into the mesh tangent frame.
                const float len = glm::length(t.local);
                const vec2 slope = len < 0.85f ? t.local / std::sqrt(std::max(1 - len * len, 0.05f)) : vec2(0);
                const vec3 d = (ax * slope.x + ay * slope.y) * (brush_.strength * 1.6f);
                const vec3 ts = glm::normalize(vec3(glm::dot(d, t.g.t), glm::dot(d, t.g.b), 1));
                paint = vec4(ts * 0.5f + 0.5f, 1);
            } else if (kind == BrushKind::Metallic && ch != Metallic) {
                const float streak = noise3(vec3(t.g.pos.x * 6, t.g.pos.y * 140, t.g.pos.z * 6)) - 0.5f;
                paint = vec4(glm::clamp(vec3(paint) + streak * (ch == Roughness ? 0.3f : 0.12f), 0.f, 1.f), 1);
            }

            if (mask_) {
                img.set(t.x, t.y, toRgba(vec4(glm::mix(vec3(base), vec3(paint), alpha), 1)), miss);
            } else {
                const float a = alpha * paint.a;
                const float outA = a + base.a * (1 - a);
                const vec3 rgb = outA > 0 ? (vec3(paint) * a + vec3(base) * base.a * (1 - a)) / outA : vec3(0);
                img.set(t.x, t.y, toRgba(vec4(rgb, outA)));
            }
        }
    }
    // 3. Advance stroke coverage once per dab (not once per channel).
    if (kind != BrushKind::Smudge && kind != BrushKind::Blur && kind != BrushKind::Sharpen)
        for (const Texel& t : texels) {
            float& cov = coverage_[uint32_t(t.y * size + t.x)];
            if (cov < brush_.opacity) cov += (brush_.opacity - cov) * glm::clamp(t.w * flow, 0.f, 1.f);
        }
    return dirty;
}

} // namespace ap
