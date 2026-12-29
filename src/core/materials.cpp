#include "materials.h"

#include <cmath>
#include <functional>
#include <sstream>

namespace ap {

using glm::vec2;
using glm::vec3;
using glm::vec4;

const std::vector<std::string>& smartMaterialNames() {
    static const std::vector<std::string> n = {"Worn Steel", "Rusty Iron", "Painted Metal", "Dusty Plastic", "Aged Gold", "Rubber"};
    return n;
}

namespace {
struct Surface {
    vec3 color;
    float rough, metal;
};

uint64_t addFill(TextureSet& set, uint64_t group, const std::string& name, Surface s) {
    Layer& l = set.add(LayerType::Fill, name, group);
    l.channels = (1u << BaseColor) | (1u << Roughness) | (1u << Metallic);
    l.fill[BaseColor] = toRgba(vec4(s.color, 1));
    l.fill[Roughness] = toRgba(vec4(vec3(s.rough), 1));
    l.fill[Metallic] = toRgba(vec4(vec3(s.metal), 1));
    return l.id;
}

using MaskFn = std::function<float(const TexelGeom&)>;
void generateMask(TextureSet& set, const Mesh& mesh, const TexelMap& map, uint64_t id, const MaskFn& fn) {
    set.addMask(id, false);
    Layer* l = set.find(id);
    for (int y = 0; y < set.size; ++y)
        for (int x = 0; x < set.size; ++x) {
            const int tri = map.owner[size_t(y) * set.size + x];
            if (tri < 0) continue;
            const float v = glm::clamp(fn(texelGeom(mesh, uint32_t(tri), x, y, set.size)), 0.f, 1.f);
            l->mask.set(x, y, toRgba(vec4(v, v, v, 1)), {0, 0, 0, 255});
        }
}
} // namespace

void applySmartMaterial(TextureSet& set, const Mesh& mesh, uint32_t material, const std::string& name, uint32_t seed) {
    TexelMap map;
    map.build(mesh, material, set.size);
    vec3 lo, hi;
    mesh.bounds(lo, hi);
    const float scale = 2.f / std::max(glm::length(hi - lo), 1e-6f) * 3.5f; // model-size independent
    EdgeField edges;
    edges.build(mesh, glm::length(hi - lo) * 0.035f);
    const vec3 off(float(seed % 97) * 1.7f);

    const uint64_t group = set.add(LayerType::Group, name).id;
    auto variation = [&](Surface s, float amount, float freq) {
        const uint64_t id = addFill(set, group, "Surface variation", s);
        generateMask(set, mesh, map, id, [&](const TexelGeom& g) {
            return glm::smoothstep(0.4f, 0.65f, fbm(g.pos * scale * freq + off)) * amount;
        });
    };
    auto wear = [&](Surface s, const std::string& label) {
        const uint64_t id = addFill(set, group, label, s);
        generateMask(set, mesh, map, id, [&](const TexelGeom& g) {
            return glm::smoothstep(0.05f, 0.35f, edges.at(g.pos) - 0.75f * fbm(g.pos * scale * 6.f + off, 5));
        });
    };
    auto patches = [&](Surface s, const std::string& label, float threshold, float freq, float down) {
        const uint64_t id = addFill(set, group, label, s);
        generateMask(set, mesh, map, id, [&, threshold, freq, down](const TexelGeom& g) {
            const float v = fbm(g.pos * scale * freq - off, 5) + down * std::max(0.f, -g.n.y);
            return glm::smoothstep(threshold, threshold + 0.14f, v);
        });
    };

    if (name == "Worn Steel") {
        addFill(set, group, "Steel base", {{0.56f, 0.57f, 0.58f}, 0.35f, 1});
        variation({{0.42f, 0.43f, 0.45f}, 0.55f, 1}, 0.8f, 1.3f);
        wear({{0.8f, 0.8f, 0.82f}, 0.18f, 1}, "Edge polish");
        patches({{0.14f, 0.11f, 0.08f}, 0.85f, 0}, "Dirt", 0.58f, 1.8f, 0.15f);
    } else if (name == "Rusty Iron") {
        addFill(set, group, "Iron base", {{0.33f, 0.32f, 0.32f}, 0.45f, 1});
        patches({{0.43f, 0.19f, 0.06f}, 0.9f, 0.05f}, "Rust", 0.47f, 1.4f, 0.1f);
        patches({{0.2f, 0.07f, 0.03f}, 0.95f, 0}, "Deep rust", 0.58f, 3.2f, 0);
        wear({{0.62f, 0.6f, 0.58f}, 0.3f, 1}, "Bare edges");
    } else if (name == "Painted Metal") {
        addFill(set, group, "Paint", {{0.09f, 0.28f, 0.5f}, 0.42f, 0});
        variation({{0.07f, 0.22f, 0.4f}, 0.55f, 0}, 0.7f, 1.1f);
        wear({{0.66f, 0.65f, 0.62f}, 0.3f, 1}, "Chipped edges");
        patches({{0.18f, 0.13f, 0.08f}, 0.9f, 0}, "Grime", 0.6f, 2.f, 0.2f);
    } else if (name == "Dusty Plastic") {
        addFill(set, group, "Plastic", {{0.75f, 0.12f, 0.1f}, 0.25f, 0});
        variation({{0.75f, 0.12f, 0.1f}, 0.45f, 0}, 1, 2.2f);
        patches({{0.55f, 0.48f, 0.38f}, 0.95f, 0}, "Dust", 0.55f, 2.5f, 0.25f);
    } else if (name == "Aged Gold") {
        addFill(set, group, "Gold", {{1.f, 0.77f, 0.34f}, 0.22f, 1});
        variation({{0.85f, 0.6f, 0.25f}, 0.45f, 1}, 0.9f, 1.5f);
        patches({{0.25f, 0.18f, 0.07f}, 0.7f, 0.4f}, "Tarnish", 0.57f, 2.4f, 0.1f);
    } else if (name == "Rubber") {
        addFill(set, group, "Rubber", {{0.045f, 0.045f, 0.05f}, 0.82f, 0});
        variation({{0.08f, 0.08f, 0.085f}, 0.7f, 0}, 1, 5.f);
    } else {
        set.remove(group);
        throw std::runtime_error("Unknown smart material: " + name);
    }
}

// ---------------------------------------------------------------- node graph

const char* nodeName(NodeType t) {
    static const char* n[] = {"Base Color", "Roughness", "Metallic", "Normal", "Height", "Noise",
                              "Image Texture", "Color Correction", "Multiply", "Add", "Mix", "Output"};
    return n[int(t)];
}

std::vector<std::string> nodeInputs(NodeType t) {
    switch (t) {
    case NodeType::ColorCorrect: return {"Color"};
    case NodeType::Multiply: case NodeType::Add: return {"A", "B"};
    case NodeType::Mix: return {"A", "B", "Factor"};
    case NodeType::Normal: return {"Height"};
    case NodeType::Output: return {"Base Color", "Roughness", "Metallic", "Normal", "Height"};
    default: return {};
    }
}

std::vector<std::string> nodeParams(NodeType t) {
    switch (t) {
    case NodeType::Color: return {"Red", "Green", "Blue"};
    case NodeType::Roughness: case NodeType::Metallic: case NodeType::Height: return {"Value"};
    case NodeType::Normal: return {"Strength"};
    case NodeType::Noise: return {"Scale", "Contrast"};
    case NodeType::Image: return {"Tiling"};
    case NodeType::ColorCorrect: return {"Brightness", "Contrast", "Saturation", "Gamma"};
    case NodeType::Mix: return {"Factor"};
    default: return {};
    }
}

Node& NodeGraph::add(NodeType t, float x, float y) {
    Node n;
    n.id = nextId++;
    n.type = t;
    n.x = x;
    n.y = y;
    switch (t) {
    case NodeType::Color: n.p = {0.6f, 0.6f, 0.6f, 0}; break;
    case NodeType::Roughness: case NodeType::Height: n.p.x = 0.5f; break;
    case NodeType::Normal: n.p.x = 1; break;
    case NodeType::Noise: n.p = {4, 1, 0, 0}; break;
    case NodeType::Image: n.p.x = 1; break;
    case NodeType::ColorCorrect: n.p = {0, 1, 1, 1}; break;
    case NodeType::Mix: n.p.x = 0.5f; break;
    default: break;
    }
    nodes.push_back(n);
    return nodes.back();
}

Node* NodeGraph::find(int id) {
    for (auto& n : nodes)
        if (n.id == id) return &n;
    return nullptr;
}

void NodeGraph::remove(int id) {
    std::erase_if(nodes, [&](const Node& n) { return n.id == id && n.type != NodeType::Output; });
    for (auto& n : nodes)
        for (auto& i : n.in)
            if (i && !find(i)) i = 0;
}

bool NodeGraph::connect(int from, int to, int slot) {
    Node* dst = find(to);
    if (!dst || slot < 0 || slot >= int(nodeInputs(dst->type).size()) || (from && !find(from))) return false;
    std::function<bool(int)> reaches = [&](int id) {
        if (id == to) return true;
        if (const Node* n = find(id))
            for (int i : n->in)
                if (i && reaches(i)) return true;
        return false;
    };
    if (from && reaches(from)) return false;
    dst->in[size_t(slot)] = from;
    return true;
}

void NodeGraph::ensureOutput() {
    for (const auto& n : nodes)
        if (n.type == NodeType::Output) return;
    add(NodeType::Output, 170, 0);
}

vec4 NodeGraph::eval(int id, vec2 uv, vec3 pos) const {
    const Node* n = nullptr;
    for (const auto& x : nodes)
        if (x.id == id) n = &x;
    if (!n) return vec4(0);
    auto in = [&](int slot, vec4 fallback) { return n->in[size_t(slot)] ? eval(n->in[size_t(slot)], uv, pos) : fallback; };
    switch (n->type) {
    case NodeType::Color: return vec4(vec3(n->p), 1);
    case NodeType::Roughness: case NodeType::Metallic: case NodeType::Height: return vec4(vec3(n->p.x), 1);
    case NodeType::Normal: { // height input -> tangent-space normal
        if (!n->in[0]) return vec4(0.5f, 0.5f, 1, 1);
        const float e = 1.f / 512;
        const float h0 = eval(n->in[0], uv, pos).r;
        const float hx = eval(n->in[0], uv + vec2(e, 0), pos + vec3(e * 2, 0, 0)).r;
        const float hy = eval(n->in[0], uv + vec2(0, e), pos + vec3(0, e * 2, 0)).r;
        const vec3 v = glm::normalize(vec3((h0 - hx) * n->p.x * 16, (h0 - hy) * n->p.x * 16, 1));
        return vec4(v * 0.5f + 0.5f, 1);
    }
    case NodeType::Noise: {
        const float v = glm::clamp((fbm(pos * n->p.x) - 0.5f) * n->p.y * 2 + 0.5f, 0.f, 1.f);
        return vec4(vec3(v), 1);
    }
    case NodeType::Image: {
        const auto it = images.find(n->image);
        return it != images.end() && it->second ? it->second->sample(uv.x * n->p.x, uv.y * n->p.x) : vec4(1, 0, 1, 1);
    }
    case NodeType::ColorCorrect: {
        vec3 c = vec3(in(0, vec4(0.5f)));
        c = (c - 0.5f) * n->p.y + 0.5f + n->p.x;
        c = glm::mix(vec3(glm::dot(c, vec3(0.2126f, 0.7152f, 0.0722f))), c, n->p.z);
        c = glm::pow(glm::clamp(c, 0.f, 1.f), vec3(1.f / std::max(n->p.w, 0.01f)));
        return vec4(c, 1);
    }
    case NodeType::Multiply: return in(0, vec4(1)) * in(1, vec4(1));
    case NodeType::Add: return glm::clamp(vec4(vec3(in(0, vec4(0)) + in(1, vec4(0))), 1), 0.f, 1.f);
    case NodeType::Mix: return glm::mix(in(0, vec4(0, 0, 0, 1)), in(1, vec4(1)), glm::clamp(in(2, vec4(n->p.x)).r, 0.f, 1.f));
    default: return vec4(0);
    }
}

void NodeGraph::bake(TextureSet& set, const Mesh& mesh, uint32_t material, const std::string& name) {
    const Node* out = nullptr;
    for (const auto& n : nodes)
        if (n.type == NodeType::Output) out = &n;
    if (!out) throw std::runtime_error("The graph has no Output node");
    const std::array<int, 5> in = out->in;
    if (in == std::array<int, 5>{}) throw std::runtime_error("Nothing is connected to the Output node");
    for (const auto& n : nodes)
        if (n.type == NodeType::Image && !n.image.empty() && !images.count(n.image))
            images[n.image] = std::make_shared<Image8>(loadImage(pathFromUtf8(n.image)));
    TexelMap map;
    map.build(mesh, material, set.size);
    Layer& l = set.add(LayerType::Paint, name);
    l.channels = 0;
    const int chans[5] = {BaseColor, Roughness, Metallic, Normal, Height};
    for (int i = 0; i < 5; ++i)
        if (in[size_t(i)]) l.channels |= 1u << chans[i];
    for (int y = 0; y < set.size; ++y)
        for (int x = 0; x < set.size; ++x) {
            const int tri = map.owner[size_t(y) * set.size + x];
            if (tri < 0) continue;
            const vec2 uv((x + 0.5f) / set.size, 1 - (y + 0.5f) / set.size);
            const vec3 pos = texelGeom(mesh, uint32_t(tri), x, y, set.size).pos;
            for (int i = 0; i < 5; ++i)
                if (in[size_t(i)]) l.px[chans[i]].set(x, y, toRgba(vec4(vec3(eval(in[size_t(i)], uv, pos)), 1)));
        }
}

std::string NodeGraph::toText() const {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << "APGRAPH 1\n" << nextId << ' ' << nodes.size() << '\n';
    for (const auto& n : nodes) {
        o << n.id << ' ' << int(n.type) << ' ' << n.x << ' ' << n.y << ' ' << n.p.x << ' ' << n.p.y << ' ' << n.p.z << ' ' << n.p.w;
        for (int i : n.in) o << ' ' << i;
        o << '\n' << n.image << '\n';
    }
    return o.str();
}

NodeGraph NodeGraph::fromText(const std::string& s) {
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    std::string magic;
    int version = 0;
    size_t count = 0;
    NodeGraph g;
    in >> magic >> version >> g.nextId >> count;
    if (!in || magic != "APGRAPH" || version != 1 || count > 1000) throw std::runtime_error("Not a node graph file");
    std::vector<std::array<int, 5>> links;
    for (size_t k = 0; k < count; ++k) {
        Node n;
        int type = -1;
        std::array<int, 5> l{};
        in >> n.id >> type >> n.x >> n.y >> n.p.x >> n.p.y >> n.p.z >> n.p.w;
        for (int& i : l) in >> i;
        if (!in || type < 0 || type >= int(NodeType::Count)) throw std::runtime_error("Damaged node graph");
        in.ignore(1 << 20, '\n');
        std::getline(in, n.image);
        n.type = NodeType(type);
        g.nodes.push_back(n);
        links.push_back(l);
    }
    // Re-link through connect() so a crafted file cannot introduce cycles.
    for (size_t k = 0; k < g.nodes.size(); ++k)
        for (int i = 0; i < 5; ++i)
            if (links[k][size_t(i)]) g.connect(links[k][size_t(i)], g.nodes[k].id, i);
    return g;
}

} // namespace ap
