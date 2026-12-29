#include "mesh.h"

#include <cmath>
#include <numeric>

namespace ap {

void Mesh::bounds(glm::vec3& lo, glm::vec3& hi) const {
    lo = glm::vec3(1e30f);
    hi = glm::vec3(-1e30f);
    for (const auto& x : v) { lo = glm::min(lo, x.p); hi = glm::max(hi, x.p); }
    if (v.empty()) lo = hi = glm::vec3(0);
}

glm::vec3 Mesh::faceNormal(size_t t) const {
    const glm::vec3 c = glm::cross(vert(t, 1).p - vert(t, 0).p, vert(t, 2).p - vert(t, 0).p);
    const float l = glm::length(c);
    return l > 0 ? c / l : glm::vec3(0, 1, 0);
}

void Mesh::computeNormals() {
    for (auto& x : v) x.n = glm::vec3(0);
    for (size_t t = 0; t < triCount(); ++t) {
        const glm::vec3 c = glm::cross(vert(t, 1).p - vert(t, 0).p, vert(t, 2).p - vert(t, 0).p);
        for (int k = 0; k < 3; ++k) v[idx[t * 3 + k]].n += c;
    }
    for (auto& x : v) x.n = glm::length(x.n) > 0 ? glm::normalize(x.n) : glm::vec3(0, 1, 0);
}

void Mesh::computeTangents() {
    std::vector<glm::vec3> tan(v.size(), glm::vec3(0)), bit(v.size(), glm::vec3(0));
    for (size_t t = 0; t < triCount(); ++t) {
        const Vertex &a = vert(t, 0), &b = vert(t, 1), &c = vert(t, 2);
        const glm::vec3 e1 = b.p - a.p, e2 = c.p - a.p;
        const glm::vec2 d1 = b.uv - a.uv, d2 = c.uv - a.uv;
        const float det = d1.x * d2.y - d2.x * d1.y;
        if (std::abs(det) < 1e-12f) continue;
        const glm::vec3 T = (e1 * d2.y - e2 * d1.y) / det;
        const glm::vec3 B = (e2 * d1.x - e1 * d2.x) / det;
        for (int k = 0; k < 3; ++k) { tan[idx[t * 3 + k]] += T; bit[idx[t * 3 + k]] += B; }
    }
    for (size_t i = 0; i < v.size(); ++i) {
        const glm::vec3 n = v[i].n;
        glm::vec3 T = tan[i] - n * glm::dot(n, tan[i]);
        if (glm::length(T) < 1e-8f) T = glm::cross(n, std::abs(n.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0));
        T = glm::normalize(T);
        v[i].t = glm::vec4(T, glm::dot(glm::cross(n, T), bit[i]) < 0 ? -1.f : 1.f);
    }
}

static void addQuad(Mesh& m, glm::vec3 o, glm::vec3 du, glm::vec3 dv, glm::vec2 uv0, glm::vec2 uvs) {
    const uint32_t base = uint32_t(m.v.size());
    const glm::vec3 n = glm::normalize(glm::cross(du, dv));
    const glm::vec2 c[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (auto q : c) m.v.push_back({o + du * q.x + dv * q.y, n, uv0 + uvs * q, {}});
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.idx.push_back(base + i);
    m.triMat.insert(m.triMat.end(), 2, 0);
}

static void finishPrimitive(Mesh& m, const char* name) {
    m.materials = {"Material"};
    m.parts = {{name, 0, uint32_t(m.triCount())}};
    m.computeTangents();
}

Mesh makeCube() {
    Mesh m;
    const glm::vec3 X(2, 0, 0), Y(0, 2, 0), Z(0, 0, 2);
    struct F { glm::vec3 o, u, v; };
    const F faces[6] = {
        {{-1, -1, 1}, X, Y}, {{1, -1, -1}, -X, Y}, {{1, -1, 1}, -Z, Y},
        {{-1, -1, -1}, Z, Y}, {{-1, 1, 1}, X, -Z}, {{-1, -1, -1}, X, Z}};
    for (int i = 0; i < 6; ++i) { // 3 x 2 atlas with a margin, no overlaps
        const glm::vec2 cell(float(i % 3) / 3.f, float(i / 3) / 2.f);
        addQuad(m, faces[i].o, faces[i].u, faces[i].v, cell + glm::vec2(0.01f), {1.f / 3 - 0.02f, 0.5f - 0.02f});
    }
    finishPrimitive(m, "Cube");
    return m;
}

Mesh makePlane() {
    Mesh m;
    addQuad(m, {-1.5f, 0, 1.5f}, {3, 0, 0}, {0, 0, -3}, {0, 0}, {1, 1});
    finishPrimitive(m, "Plane");
    return m;
}

Mesh makeSphere(int rings, int sectors) {
    Mesh m;
    const float pi = 3.14159265358979f;
    for (int r = 0; r <= rings; ++r)
        for (int s = 0; s <= sectors; ++s) {
            const float v = float(r) / rings, u = float(s) / sectors;
            const float th = (1 - v) * pi, ph = u * 2 * pi;
            const glm::vec3 p(std::sin(th) * std::sin(ph), std::cos(th), std::sin(th) * std::cos(ph));
            m.v.push_back({p * 1.3f, p, {u, v}, {}});
        }
    for (int r = 0; r < rings; ++r)
        for (int s = 0; s < sectors; ++s) {
            const uint32_t a = r * (sectors + 1) + s, b = a + 1, c = a + sectors + 1, d = c + 1;
            if (r != 0) { m.idx.insert(m.idx.end(), {a, b, d}); m.triMat.push_back(0); }
            if (r != rings - 1) { m.idx.insert(m.idx.end(), {a, d, c}); m.triMat.push_back(0); }
        }
    finishPrimitive(m, "Sphere");
    return m;
}

void Bvh::build(const Mesh& m) {
    mesh_ = &m;
    nodes_.clear();
    order_.resize(m.triCount());
    std::iota(order_.begin(), order_.end(), 0u);
    centers_.resize(m.triCount());
    for (size_t t = 0; t < m.triCount(); ++t) centers_[t] = (m.vert(t, 0).p + m.vert(t, 1).p + m.vert(t, 2).p) / 3.f;
    if (!order_.empty()) buildNode(0, uint32_t(order_.size()), 0);
}

uint32_t Bvh::buildNode(uint32_t first, uint32_t count, int depth) {
    const uint32_t id = uint32_t(nodes_.size());
    nodes_.push_back({glm::vec3(1e30f), glm::vec3(-1e30f), first, count, 0});
    glm::vec3 clo(1e30f), chi(-1e30f);
    for (uint32_t i = first; i < first + count; ++i) {
        for (int k = 0; k < 3; ++k) {
            nodes_[id].lo = glm::min(nodes_[id].lo, mesh_->vert(order_[i], k).p);
            nodes_[id].hi = glm::max(nodes_[id].hi, mesh_->vert(order_[i], k).p);
        }
        clo = glm::min(clo, centers_[order_[i]]);
        chi = glm::max(chi, centers_[order_[i]]);
    }
    if (count <= 4 || depth > 48) return id;
    const glm::vec3 e = chi - clo;
    const int axis = e.x > e.y && e.x > e.z ? 0 : (e.y > e.z ? 1 : 2);
    const uint32_t half = count / 2;
    std::nth_element(order_.begin() + first, order_.begin() + first + half, order_.begin() + first + count,
                     [&](uint32_t a, uint32_t b) { return centers_[a][axis] < centers_[b][axis]; });
    buildNode(first, half, depth + 1); // left child is always id + 1
    const uint32_t right = buildNode(first + half, count - half, depth + 1);
    nodes_[id].right = right;
    nodes_[id].count = 0;
    return id;
}

bool Bvh::raycast(glm::vec3 o, glm::vec3 d, Hit& out, float tMax) const {
    if (nodes_.empty()) return false;
    const glm::vec3 inv = 1.f / d;
    uint32_t stack[128];
    int sp = 0;
    stack[sp++] = 0;
    bool found = false;
    float best = tMax;
    while (sp) {
        const uint32_t id = stack[--sp];
        const Node& n = nodes_[id];
        const glm::vec3 a = (n.lo - o) * inv, b = (n.hi - o) * inv;
        const glm::vec3 mn = glm::min(a, b), mx = glm::max(a, b);
        const float t0 = std::max({mn.x, mn.y, mn.z, 0.f}), t1 = std::min({mx.x, mx.y, mx.z, best});
        if (t0 > t1 * 1.00001f) continue;
        if (!n.count) { stack[sp++] = id + 1; stack[sp++] = n.right; continue; }
        for (uint32_t i = n.first; i < n.first + n.count; ++i) {
            const uint32_t tri = order_[i];
            const glm::vec3 p0 = mesh_->vert(tri, 0).p;
            const glm::vec3 e1 = mesh_->vert(tri, 1).p - p0, e2 = mesh_->vert(tri, 2).p - p0;
            const glm::vec3 pv = glm::cross(d, e2);
            const float det = glm::dot(e1, pv);
            if (std::abs(det) < 1e-12f) continue;
            const float id_ = 1.f / det;
            const glm::vec3 tv = o - p0;
            const float u = glm::dot(tv, pv) * id_;
            if (u < -1e-5f || u > 1.00001f) continue;
            const glm::vec3 q = glm::cross(tv, e1);
            const float v = glm::dot(d, q) * id_;
            if (v < -1e-5f || u + v > 1.00001f) continue;
            const float t = glm::dot(e2, q) * id_;
            if (t <= 1e-5f || t >= best) continue;
            best = t;
            found = true;
            out.tri = tri;
            out.t = t;
            out.bary = {1 - u - v, u, v};
        }
    }
    if (!found) return false;
    const Vertex &a = mesh_->vert(out.tri, 0), &b = mesh_->vert(out.tri, 1), &c = mesh_->vert(out.tri, 2);
    out.pos = o + d * out.t;
    out.n = glm::normalize(a.n * out.bary.x + b.n * out.bary.y + c.n * out.bary.z);
    out.uv = a.uv * out.bary.x + b.uv * out.bary.y + c.uv * out.bary.z;
    return true;
}

void Bvh::querySphere(glm::vec3 c, float r, std::vector<uint32_t>& out) const {
    out.clear();
    if (nodes_.empty()) return;
    uint32_t stack[128];
    int sp = 0;
    stack[sp++] = 0;
    while (sp) {
        const uint32_t id = stack[--sp];
        const Node& n = nodes_[id];
        const glm::vec3 q = glm::clamp(c, n.lo, n.hi) - c;
        if (glm::dot(q, q) > r * r) continue;
        if (!n.count) { stack[sp++] = id + 1; stack[sp++] = n.right; continue; }
        for (uint32_t i = n.first; i < n.first + n.count; ++i) out.push_back(order_[i]);
    }
}

} // namespace ap
