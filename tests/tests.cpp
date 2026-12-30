// Minimal native test runner for the core library. No test is ever skipped.
#include "core/project.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <set>

using namespace ap;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)
#define CHECK_THROWS(x) do { bool t = false; try { x; } catch (const std::exception&) { t = true; } CHECK(t && "expected throw: " #x); } while (0)

static fs::path dir;

static Hit hitFront(const Bvh& bvh, float x = 0, float y = 0) {
    Hit h;
    CHECK(bvh.raycast({x, y, 5}, {0, 0, -1}, h));
    return h;
}

static size_t diffCount(const Image8& a, const Image8& b) {
    size_t n = 0;
    for (size_t i = 0; i < a.px.size(); ++i) n += !(a.px[i] == b.px[i]);
    return n;
}

static void imageFormats() {
    Image8 img(16, 8, {10, 200, 30, 255});
    img.at(3, 2) = {255, 0, 0, 255};
    for (const char* e : {"png", "tga", "bmp"}) {
        const fs::path p = dir / (std::string("img.") + e);
        saveImage(p, img);
        const Image8 r = loadImage(p);
        CHECK(r.w == 16 && r.h == 8 && diffCount(img, r) == 0);
    }
    saveImage(dir / "img.jpg", img);
    CHECK(loadImage(dir / "img.jpg").w == 16);
    ImageF hdr(32, 16);
    for (auto& p : hdr.px) p = {4.f, 1.f, 0.25f};
    saveHdr(dir / "env.hdr", hdr);
    CHECK(std::abs(loadHdr(dir / "env.hdr").px[40].x - 4.f) < 0.1f);
    CHECK_THROWS(saveImage(dir / "img.exr", img));
    writeFileAtomic(dir / "bad.png", "garbage", 7);
    CHECK_THROWS(loadImage(dir / "bad.png"));
    // non-ASCII paths
    const fs::path u = dir / pathFromUtf8("t\xc3\xa9st_\xe6\x9d\x90.png");
    saveImage(u, img);
    CHECK(diffCount(loadImage(u), img) == 0);
}

static void blendModes() {
    const glm::vec3 b(0.25f), t(0.5f);
    auto close = [](float a, float c) { return std::abs(a - c) < 1e-4f; };
    CHECK(close(blendRgb(Blend::Normal, b, t).r, 0.5f));
    CHECK(close(blendRgb(Blend::Multiply, b, t).r, 0.125f));
    CHECK(close(blendRgb(Blend::Screen, b, t).r, 0.625f));
    CHECK(close(blendRgb(Blend::Overlay, b, t).r, 0.25f));
    CHECK(close(blendRgb(Blend::Add, b, t).r, 0.75f));
    CHECK(close(blendRgb(Blend::Subtract, b, t).r, 0.f));
    CHECK(close(blendRgb(Blend::SoftLight, b, t).r, 0.25f));
    CHECK(close(blendRgb(Blend::HardLight, b, t).r, 0.25f));
}

static void layerOperations() {
    TextureSet s;
    s.size = 128;
    const uint64_t a = s.add(LayerType::Fill, "red").id;
    s.find(a)->fill[BaseColor] = {200, 0, 0, 255};
    auto px = [&] { return s.composite(BaseColor).at(5, 5); };
    CHECK(px().r == 200);
    s.find(a)->opacity = 0.5f;
    CHECK(px().r > 160 && px().r < 168);
    s.find(a)->visible = false;
    CHECK(px().r == 128);
    s.find(a)->visible = true;
    s.find(a)->opacity = 1;
    s.addMask(a, false);
    CHECK(px().r == 128);
    s.find(a)->maskInvert = true;
    CHECK(px().r == 200);
    s.find(a)->maskOpacity = 0;
    s.find(a)->maskInvert = false;
    CHECK(px().r == 200);
    s.find(a)->hasMask = false;

    const uint64_t g = s.add(LayerType::Group, "group").id;
    const uint64_t b = s.add(LayerType::Fill, "blue", g).id;
    s.find(b)->fill[BaseColor] = {0, 0, 200, 255};
    CHECK(px().b == 200);
    s.find(g)->opacity = 0;
    CHECK(px().r == 200);
    s.find(g)->opacity = 1;
    s.find(g)->locked = true;
    CHECK(s.isLocked(b) && !s.isLocked(a));

    const uint64_t d = s.duplicate(a);
    CHECK(d && s.find(d)->id != a && s.layers.size() == 3);
    CHECK(s.move(d, 1) && s.layers.back().id == d);
    CHECK(s.intoGroup(d) && s.find(g)->children.size() == 2);
    CHECK(s.outOfGroup(d) && s.find(g)->children.size() == 1 && s.layers.back().id == d);
    CHECK(s.remove(d) && !s.find(d));

    TextureSet snapshot = s; // undo relies on value semantics
    s.find(b)->px[BaseColor].set(1, 1, {1, 2, 3, 4});
    CHECK(snapshot.find(b)->px[BaseColor].get(1, 1) == Rgba{});
    s.resize(256);
    CHECK(s.composite(BaseColor).w == 256);
}

static void uvAndTexelMap() {
    const Mesh cube = makeCube();
    Bvh bvh;
    bvh.build(cube);
    const Hit h = hitFront(bvh);
    CHECK(std::abs(h.pos.z - 1) < 1e-4f);
    CHECK(std::abs(h.uv.x - 1.f / 6) < 1e-3f && std::abs(h.uv.y - 0.25f) < 1e-3f);
    TexelMap map;
    map.build(cube, 0, 256);
    const int x = int(h.uv.x * 256), y = int((1 - h.uv.y) * 256);
    CHECK(map.owner[size_t(y) * 256 + x] >= 0 && map.inside[size_t(y) * 256 + x]);
    CHECK(glm::length(texelGeom(cube, uint32_t(map.owner[size_t(y) * 256 + x]), x, y, 256).pos - h.pos) < 0.05f);
}

static void everyBrush() {
    const Mesh cube = makeCube();
    Bvh bvh;
    bvh.build(cube);
    Painter painter;
    painter.setMesh(&cube, &bvh);
    TextureSet base;
    base.size = 256;
    const uint64_t layer = base.add(LayerType::Paint, "p").id;
    // A patterned starting point, so smudge/blur/sharpen/eraser have content.
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
            base.find(layer)->px[BaseColor].set(x, y, ((x / 4 + y / 4) & 1) ? Rgba{220, 220, 40, 255} : Rgba{30, 60, 180, 255});

    std::vector<std::vector<Image8>> results;
    for (int k = 0; k < int(BrushKind::Count); ++k) {
        TextureSet s = base;
        Brush b = brushPreset(BrushKind(k));
        b.radius = 0.35f;
        const bool edge = b.kind == BrushKind::EdgeWear;
        if (b.kind == BrushKind::Clone) painter.setCloneSource(hitFront(bvh, 0.5f, 0.52f));
        painter.begin(s, 0, layer, b, false);
        CHECK(painter.active());
        Rect dirty;
        for (int i = 0; i < 8; ++i)
            dirty.add(painter.stroke(hitFront(bvh, (edge ? 0.6f : -0.5f) + i * 0.05f, edge ? 0.9f : 0.013f), 1));
        painter.end();
        std::vector<Image8> out;
        size_t changed = 0;
        for (int c = 0; c < ChannelCount; ++c) {
            out.push_back(s.composite(c));
            changed += diffCount(out.back(), base.composite(c));
        }
        if (changed <= 20 || dirty.empty()) std::printf("  brush '%s' changed %zu texels\n", brushName(b.kind), changed);
        CHECK(changed > 20 && !dirty.empty());
        results.push_back(std::move(out));
        const Brush rt = brushFromText(brushToText(b));
        CHECK(rt.kind == b.kind && rt.channels == b.channels && std::abs(rt.radius - b.radius) < 1e-4f);
    }
    // No two brushes may produce the same result.
    for (size_t i = 0; i < results.size(); ++i)
        for (size_t j = i + 1; j < results.size(); ++j) {
            size_t n = 0;
            for (int c = 0; c < ChannelCount; ++c) n += diffCount(results[i][size_t(c)], results[j][size_t(c)]);
            if (!n) std::printf("  brushes %zu and %zu are identical\n", i, j);
            CHECK(n > 0);
        }
    CHECK_THROWS(brushFromText("nonsense"));
}

static void paintingBehaviour() {
    const Mesh cube = makeCube();
    Bvh bvh;
    bvh.build(cube);
    Painter painter;
    painter.setMesh(&cube, &bvh);
    TextureSet s;
    s.size = 256;
    const uint64_t id = s.add(LayerType::Paint, "p").id;
    Brush b = brushPreset(BrushKind::Hard);
    b.opacity = 0.5f;
    b.radius = 0.3f;
    painter.begin(s, 0, id, b, false);
    for (int i = 0; i < 20; ++i) painter.stroke(hitFront(bvh, -0.2f + 0.02f * float(i)), 1);
    painter.end();
    const Hit h = hitFront(bvh);
    const Rgba c = s.find(id)->px[BaseColor].get(int(h.uv.x * 256), int((1 - h.uv.y) * 256));
    CHECK(c.a >= 126 && c.a <= 129); // overlapping dabs stop at the stroke opacity

    // A dab on a cube edge must reach both faces, which are separate UV islands.
    TextureSet e;
    e.size = 256;
    const uint64_t eid = e.add(LayerType::Paint, "p").id;
    painter.begin(e, 0, eid, brushPreset(BrushKind::Hard), false);
    painter.stroke(hitFront(bvh, 0.98f, 0), 1);
    painter.end();
    Hit side;
    CHECK(bvh.raycast({5, 0, 0.97f}, {-1, 0, 0}, side));
    CHECK(e.find(eid)->px[BaseColor].get(int(side.uv.x * 256), int((1 - side.uv.y) * 256)).a > 200);

    // Locked layers stay untouched; fill layers are painted through their mask.
    e.find(eid)->locked = true;
    painter.begin(e, 0, eid, b, false);
    CHECK(!painter.active());
    const uint64_t f = e.add(LayerType::Fill, "f").id;
    e.find(f)->fill[BaseColor] = {255, 0, 255, 255};
    e.addMask(f, false);
    painter.begin(e, 0, f, brushPreset(BrushKind::Hard), true);
    Brush white = brushPreset(BrushKind::Hard);
    white.value[BaseColor] = glm::vec4(1);
    painter.begin(e, 0, f, white, true);
    painter.stroke(hitFront(bvh), 1);
    painter.end();
    const Rgba m = e.composite(BaseColor).at(int(h.uv.x * 256), int((1 - h.uv.y) * 256));
    CHECK(m.r == 255 && m.b == 255 && m.g == 0);
}

static void smartMaterialsAndNodes() {
    const Mesh cube = makeCube();
    for (const auto& name : smartMaterialNames()) {
        TextureSet s;
        s.size = 128;
        applySmartMaterial(s, cube, 0, name);
        CHECK(s.layers.size() == 1 && s.layers[0].type == LayerType::Group && !s.layers[0].children.empty());
        const Image8 c = s.composite(BaseColor);
        std::set<int> levels;
        for (const auto& p : c.px) levels.insert(p.r);
        CHECK(levels.size() > 2);
    }
    NodeGraph g;
    g.ensureOutput();
    const int out = g.nodes[0].id;
    const int col = g.add(NodeType::Color).id;
    g.find(col)->p = {1, 0.5f, 0, 0};
    const int noise = g.add(NodeType::Noise).id;
    const int mul = g.add(NodeType::Multiply).id;
    CHECK(g.connect(col, mul, 0) && g.connect(noise, mul, 1) && g.connect(mul, out, 0) && g.connect(noise, out, 1));
    CHECK(!g.connect(mul, mul, 0));
    const glm::vec4 v = g.eval(mul, {0.3f, 0.3f}, {0.4f, 0.1f, 0.2f});
    CHECK(std::abs(v.g - v.r * 0.5f) < 1e-4f && v.b == 0);
    TextureSet s;
    s.size = 64;
    g.bake(s, cube, 0, "graph");
    CHECK(diffCount(s.composite(BaseColor), Image8(64, 64, channelDefault(BaseColor))) > 100);
    const NodeGraph r = NodeGraph::fromText(g.toText());
    CHECK(r.nodes.size() == g.nodes.size() && r.toText() == g.toText());
    g.remove(noise);
    CHECK(g.find(mul)->in[1] == 0);
    CHECK_THROWS(NodeGraph::fromText("junk"));
}

static void projectRoundTrip() {
    Project p = Project::create(makeCube(), 256);
    applySmartMaterial(p.sets[0], p.mesh, 0, "Painted Metal");
    Layer& paint = p.sets[0].add(LayerType::Paint, "strokes \xc3\xbc");
    paint.px[BaseColor].set(10, 20, {1, 2, 3, 255});
    paint.opacity = 0.7f;
    paint.blend = Blend::Screen;
    p.lights.push_back({LightType::Spot, {1, 2, 3}, {1, 0, 0}, 4, 20});
    p.env.preset = 2;
    saveProject(p, dir / "a.apx");
    Project q = loadProject(dir / "a.apx");
    CHECK(q.mesh.triCount() == 12 && q.sets.size() == 1 && q.lights.size() == 2 && q.env.preset == 2);
    CHECK(q.sets[0].layers.size() == p.sets[0].layers.size());
    CHECK(q.sets[0].layers.back().name == "strokes \xc3\xbc" && q.sets[0].layers.back().blend == Blend::Screen);
    for (int c = 0; c < ChannelCount; ++c) CHECK(diffCount(p.sets[0].composite(c), q.sets[0].composite(c)) == 0);
    CHECK(q.graph.toText() == p.graph.toText());

    auto data = serializeProject(p);
    data[data.size() / 2] ^= 0x55;
    CHECK_THROWS(deserializeProject(data));
    data.resize(data.size() / 3);
    CHECK_THROWS(deserializeProject(data));
    CHECK_THROWS(deserializeProject({1, 2, 3}));

    Project bad = p; // valid checksum, invalid content
    bad.mesh.parts[0].triCount = 1000;
    CHECK_THROWS(deserializeProject(serializeProject(bad)));
    bad = p;
    bad.env.preset = 99;
    CHECK_THROWS(deserializeProject(serializeProject(bad)));

    saveMaterial(p.sets[0], dir / "m.apmat");
    TextureSet other;
    other.size = 128;
    loadMaterial(other, dir / "m.apmat");
    CHECK(other.layers.size() == p.sets[0].layers.size() && other.composite(BaseColor).w == 128);
    CHECK_THROWS(loadProject(dir / "m.apmat"));

    ExportOptions o;
    o.directory = dir / "export";
    o.packOrm = true;
    o.size = 128;
    const auto files = exportTextures(p.sets, o);
    CHECK(files.size() == ChannelCount + 1);
    for (const auto& f : files) CHECK(loadImage(f).w == 128);
    CHECK(diffCount(loadImage(o.directory / "Material_BaseColor.png"), resizeImage(p.sets[0].composite(BaseColor), 128, 128)) == 0);
    o.pattern = "../{channel}";
    CHECK_THROWS(exportTextures(p.sets, o));
}

static void modelRoundTrip() {
    const Mesh cube = makeCube();
    for (const char* e : {"obj", "gltf", "glb", "stl", "ply"}) {
        const fs::path p = dir / (std::string("cube.") + e);
        try {
            std::printf("  model: exporting %s\\n", e); std::fflush(stdout);
            exportModel(cube, p);
            std::printf("  model: importing %s\\n", e); std::fflush(stdout);
            const ImportResult r = importModel(p);
            std::printf("  model: imported %s\\n", e); std::fflush(stdout);
            CHECK(r.mesh.triCount() == 12);
            if (std::string(e) != "stl" && std::string(e) != "ply") {
                CHECK(r.mesh.hasUV);
                Bvh bvh;
                bvh.build(r.mesh);
                const Hit h = hitFront(bvh);
                CHECK(std::abs(h.uv.x - 1.f / 6) < 1e-3f && std::abs(h.uv.y - 0.25f) < 1e-3f);
            }
        } catch (const std::exception& ex) {
            std::printf("  %s: %s\n", e, ex.what());
            CHECK(false);
        }
    }
    // Node transforms are applied and each object stays a separate part.
    const std::string gltf = "v -1 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\n"
                             "o first\nf 1/1 2/2 3/3\no second\nf 3/3 2/2 1/1\n";
    writeFileAtomic(dir / "two.obj", gltf.data(), gltf.size());
    const ImportResult two = importModel(dir / "two.obj");
    CHECK(two.mesh.parts.size() == 2 && two.mesh.parts[0].name == "first" && two.mesh.parts[1].name == "second");
    CHECK_THROWS(importModel(dir / "missing.obj"));
    writeFileAtomic(dir / "junk.fbx", "junk", 4);
    CHECK_THROWS(importModel(dir / "junk.fbx"));
}

static void rendering() {
    Project p = Project::create(makeSphere(16, 24), 64);
    RenderScene sc{p.mesh, {flattenMaterial(p.sets[0])}, p.camera, p.lights, p.env};
    RenderSettings s;
    s.width = s.height = 48;
    s.samples = 8;
    s.transparent = true;
    std::atomic<bool> cancel{false};
    int passes = 0;
    const RenderResult r = renderScene(sc, s, cancel, [&](const RenderResult&, int) { ++passes; });
    CHECK(r.samples == 8 && passes == 8);
    const Image8 img = tonemap(r, s);
    CHECK(img.at(0, 0).a == 0 && img.at(24, 24).a == 255 && img.at(24, 24).r > 30);
    s.bloom = 0.5f;
    s.aperture = 0.1f;
    sc.camera.ortho = true;
    CHECK(!tonemap(renderScene(sc, s, cancel), s).empty());
    cancel = true;
    CHECK(renderScene(sc, s, cancel).samples == 0);
    s.width = 100000;
    CHECK_THROWS(renderScene(sc, s, cancel));
}

int main() {
    dir = fs::temp_directory_path() / "aetherpaint_tests";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::pair<const char*, std::function<void()>> tests[] = {
        {"image formats", imageFormats}, {"blend modes", blendModes}, {"layer operations", layerOperations},
        {"uv and texel map", uvAndTexelMap}, {"every brush", everyBrush}, {"painting behaviour", paintingBehaviour},
        {"smart materials and nodes", smartMaterialsAndNodes}, {"project, material, export", projectRoundTrip},
        {"model import/export", modelRoundTrip}, {"path tracer", rendering}};
    for (const auto& [name, fn] : tests) {
        const int before = failures;
        try {
            fn();
        } catch (const std::exception& e) {
            std::printf("  EXCEPTION %s\n", e.what());
            ++failures;
        }
        std::printf("%s  %s\n", failures == before ? "PASS" : "FAIL", name);
        std::fflush(stdout);
    }
    fs::remove_all(dir);
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
