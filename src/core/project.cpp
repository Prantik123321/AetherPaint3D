#include "project.h"

#include <cstring>

namespace ap {

Project Project::create(Mesh mesh, int textureSize) {
    Project p;
    p.mesh = std::move(mesh);
    for (const auto& name : p.mesh.materials) {
        TextureSet s;
        s.name = name;
        s.size = textureSize;
        s.add(LayerType::Paint, "Layer 1");
        p.sets.push_back(std::move(s));
    }
    p.camera.frame(p.mesh);
    p.lights = {Light{}};
    p.env.load();
    p.graph.ensureOutput();
    return p;
}

namespace {
// Little-endian only (x64), which is the sole supported target.
struct Writer {
    std::vector<uint8_t> d;
    void bytes(const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        d.insert(d.end(), b, b + n);
    }
    template <class T> void pod(const T& v) { static_assert(std::is_trivially_copyable_v<T>); bytes(&v, sizeof v); }
    void str(const std::string& s) { pod(uint32_t(s.size())); bytes(s.data(), s.size()); }
    template <class T> void vec(const std::vector<T>& v) { pod(uint32_t(v.size())); bytes(v.data(), v.size() * sizeof(T)); }
};

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    void bytes(void* out, size_t n) {
        if (size_t(end - p) < n) throw std::runtime_error("File is truncated or damaged");
        if (n) std::memcpy(out, p, n);
        p += n;
    }
    template <class T> T pod() { T v; bytes(&v, sizeof v); return v; }
    uint32_t count(uint32_t max) {
        const auto n = pod<uint32_t>();
        if (n > max) throw std::runtime_error("File contains an implausible count");
        return n;
    }
    std::string str() {
        std::string s(count(1u << 24), 0);
        bytes(s.data(), s.size());
        return s;
    }
    template <class T> std::vector<T> vec(uint32_t max) {
        const uint32_t n = count(max);
        if (size_t(end - p) < size_t(n) * sizeof(T)) throw std::runtime_error("File is truncated or damaged");
        std::vector<T> v(n);
        bytes(v.data(), size_t(n) * sizeof(T));
        return v;
    }
};

uint32_t crc32(const uint8_t* d, size_t n) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 255] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

void writeImage(Writer& w, const TiledImage& img) {
    uint32_t n = 0;
    for (size_t i = 0; i < img.tileCount(); ++i) n += bool(img.tile(i));
    w.pod(n);
    for (size_t i = 0; i < img.tileCount(); ++i) {
        if (!img.tile(i)) continue;
        const auto z = zCompress(reinterpret_cast<const uint8_t*>(img.tile(i)->data()), sizeof(Tile));
        w.pod(uint32_t(i));
        w.vec(z);
    }
}

void readImage(Reader& r, TiledImage& img) {
    const uint32_t n = r.count(uint32_t(img.tileCount()));
    for (uint32_t k = 0; k < n; ++k) {
        const auto i = r.pod<uint32_t>();
        const auto z = r.vec<uint8_t>(sizeof(Tile) * 2);
        auto t = std::make_shared<Tile>();
        if (i >= img.tileCount() || !zDecompress(z.data(), z.size(), reinterpret_cast<uint8_t*>(t->data()), sizeof(Tile)))
            throw std::runtime_error("Damaged texture data");
        img.setTile(i, std::move(t));
    }
}

void writeLayers(Writer& w, const std::vector<Layer>& layers) {
    w.pod(uint32_t(layers.size()));
    for (const Layer& l : layers) {
        w.pod(l.id);
        w.str(l.name);
        w.pod(uint8_t(l.type));
        w.pod(uint8_t((l.visible ? 1 : 0) | (l.locked ? 2 : 0) | (l.hasMask ? 4 : 0) | (l.maskInvert ? 8 : 0)));
        w.pod(l.opacity);
        w.pod(uint8_t(l.blend));
        w.pod(l.channels);
        w.pod(l.fill);
        w.pod(l.maskBase);
        w.pod(l.maskOpacity);
        for (const auto& img : l.px) writeImage(w, img);
        writeImage(w, l.mask);
        writeLayers(w, l.children);
    }
}

std::vector<Layer> readLayers(Reader& r, TextureSet& set, int depth) {
    if (depth > 16) throw std::runtime_error("Layer groups are nested too deeply");
    std::vector<Layer> layers(r.count(1000));
    for (Layer& l : layers) {
        const auto id = r.pod<uint64_t>();
        const auto name = r.str();
        const auto type = r.pod<uint8_t>();
        if (type >= uint8_t(LayerType::Count)) throw std::runtime_error("Unknown layer type");
        l = set.makeLayer(LayerType(type), name);
        l.id = id;
        const auto flags = r.pod<uint8_t>();
        l.visible = flags & 1;
        l.locked = flags & 2;
        l.hasMask = flags & 4;
        l.maskInvert = flags & 8;
        l.opacity = r.pod<float>();
        const auto blend = r.pod<uint8_t>();
        if (blend >= uint8_t(Blend::Count)) throw std::runtime_error("Unknown blend mode");
        l.blend = Blend(blend);
        l.channels = r.pod<uint32_t>();
        l.fill = r.pod<decltype(l.fill)>();
        l.maskBase = r.pod<uint8_t>();
        l.maskOpacity = r.pod<float>();
        for (auto& img : l.px) readImage(r, img);
        readImage(r, l.mask);
        l.children = readLayers(r, set, depth + 1);
    }
    return layers;
}

void writeSet(Writer& w, const TextureSet& s) {
    w.str(s.name);
    w.pod(s.size);
    w.pod(s.nextId);
    writeLayers(w, s.layers);
}

TextureSet readSet(Reader& r) {
    TextureSet s;
    s.name = r.str();
    s.size = r.pod<int>();
    if (s.size < 16 || s.size > 4096) throw std::runtime_error("Unsupported texture size in file");
    const auto next = r.pod<uint64_t>();
    s.layers = readLayers(r, s, 0);
    s.nextId = next;
    return s;
}

std::vector<uint8_t> wrap(const char* magic, const Writer& body) {
    Writer w;
    w.bytes(magic, 4);
    w.pod(kProjectVersion);
    w.pod(uint64_t(body.d.size()));
    w.pod(crc32(body.d.data(), body.d.size()));
    w.bytes(body.d.data(), body.d.size());
    return std::move(w.d);
}

Reader unwrap(const char* magic, const std::vector<uint8_t>& data) {
    Reader r{data.data(), data.data() + data.size()};
    char m[4];
    r.bytes(m, 4);
    if (std::memcmp(m, magic, 4) != 0) throw std::runtime_error("Not an AetherPaint3D file of the expected type");
    if (r.pod<uint32_t>() != kProjectVersion) throw std::runtime_error("File was written by an incompatible version");
    const auto size = r.pod<uint64_t>();
    const auto crc = r.pod<uint32_t>();
    if (size != uint64_t(r.end - r.p) || crc32(r.p, size_t(size)) != crc)
        throw std::runtime_error("File is damaged (checksum mismatch)");
    return r;
}
} // namespace

std::vector<uint8_t> serializeProject(const Project& p) {
    Writer w;
    w.str(p.author);
    w.str(p.notes);
    w.vec(p.mesh.v);
    w.vec(p.mesh.idx);
    w.vec(p.mesh.triMat);
    w.pod(uint8_t(p.mesh.hasUV));
    w.pod(uint32_t(p.mesh.materials.size()));
    for (const auto& m : p.mesh.materials) w.str(m);
    w.pod(uint32_t(p.mesh.parts.size()));
    for (const auto& m : p.mesh.parts) { w.str(m.name); w.pod(m.firstTri); w.pod(m.triCount); }
    w.pod(uint32_t(p.sets.size()));
    for (const auto& s : p.sets) writeSet(w, s);
    w.pod(p.camera);
    w.vec(p.lights);
    w.pod(p.env.preset);
    w.str(p.env.hdrPath);
    w.pod(p.env.rotation);
    w.pod(p.env.intensity);
    w.pod(uint8_t(p.env.visible));
    w.str(p.graph.toText());
    return wrap("APX3", w);
}

Project deserializeProject(const std::vector<uint8_t>& data) {
    Reader r = unwrap("APX3", data);
    Project p;
    p.author = r.str();
    p.notes = r.str();
    Mesh& m = p.mesh;
    m.v = r.vec<Vertex>(8000000);
    m.idx = r.vec<uint32_t>(6000000);
    m.triMat = r.vec<uint32_t>(2000000);
    m.hasUV = r.pod<uint8_t>() != 0;
    m.materials.resize(r.count(256));
    for (auto& s : m.materials) s = r.str();
    m.parts.resize(r.count(100000));
    for (auto& s : m.parts) { s.name = r.str(); s.firstTri = r.pod<uint32_t>(); s.triCount = r.pod<uint32_t>(); }
    if (m.idx.size() % 3 || m.triMat.size() != m.triCount() || m.materials.empty()) throw std::runtime_error("Invalid mesh data");
    for (const auto& s : m.parts)
        if (uint64_t(s.firstTri) + s.triCount > m.triCount()) throw std::runtime_error("Invalid mesh part");
    for (auto i : m.idx)
        if (i >= m.v.size()) throw std::runtime_error("Invalid mesh index");
    for (auto i : m.triMat)
        if (i >= m.materials.size()) throw std::runtime_error("Invalid material index");
    const uint32_t ns = r.count(256);
    if (ns != m.materials.size()) throw std::runtime_error("Texture set count does not match materials");
    for (uint32_t i = 0; i < ns; ++i) p.sets.push_back(readSet(r));
    p.camera = r.pod<Camera>();
    p.lights = r.vec<Light>(16);
    p.env.preset = r.pod<int>();
    p.env.hdrPath = r.str();
    p.env.rotation = r.pod<float>();
    p.env.intensity = r.pod<float>();
    p.env.visible = r.pod<uint8_t>() != 0;
    if (p.env.preset < 0 || p.env.preset >= int(environmentPresetNames().size())) throw std::runtime_error("Invalid environment");
    for (const auto& l : p.lights)
        if (int(l.type) < 0 || int(l.type) > int(LightType::Spot)) throw std::runtime_error("Invalid light");
    p.graph = NodeGraph::fromText(r.str());
    try {
        p.env.load();
    } catch (const std::exception&) { // the external HDRI moved: fall back to the preset
        const std::string missing = p.env.hdrPath;
        p.env.hdrPath.clear();
        p.env.load();
        p.env.hdrPath = missing;
    }
    return p;
}

void saveProject(const Project& p, const fs::path& file) {
    const auto d = serializeProject(p);
    writeFileAtomic(file, d.data(), d.size());
}

Project loadProject(const fs::path& file) { return deserializeProject(readFile(file)); }

void saveMaterial(const TextureSet& set, const fs::path& file) {
    Writer w;
    writeSet(w, set);
    const auto d = wrap("APM3", w);
    writeFileAtomic(file, d.data(), d.size());
}

void loadMaterial(TextureSet& set, const fs::path& file) {
    const auto data = readFile(file);
    Reader r = unwrap("APM3", data);
    TextureSet m = readSet(r);
    // Masks and paint are UV-specific; they are resampled but not re-projected.
    m.resize(set.size);
    auto renumber = [&](auto&& self, Layer& l) -> void {
        l.id = set.nextId++;
        for (auto& c : l.children) self(self, c);
    };
    for (auto& l : m.layers) {
        renumber(renumber, l);
        set.layers.push_back(std::move(l));
    }
}

std::vector<fs::path> exportTextures(const std::vector<TextureSet>& sets, const ExportOptions& o) {
    if (o.pattern.find("{channel}") == std::string::npos) throw std::runtime_error("The naming pattern must contain {channel}");
    if (sets.size() > 1 && o.pattern.find("{set}") == std::string::npos)
        throw std::runtime_error("With several texture sets the pattern must contain {set}");
    fs::create_directories(o.directory);
    std::vector<fs::path> written;
    for (const auto& set : sets) {
        auto name = [&](const std::string& ch) {
            std::string safe = set.name;
            for (auto& c : safe)
                if (std::string("<>:\"/\\|?*").find(c) != std::string::npos || (c >= 0 && c < 32)) c = '_';
            std::string n = o.pattern;
            for (auto [key, val] : {std::pair<std::string, std::string>{"{set}", safe}, {"{channel}", ch}})
                for (size_t at = 0; (at = n.find(key, at)) != std::string::npos; at += val.size()) n.replace(at, key.size(), val);
            if (n.find('/') != std::string::npos || n.find('\\') != std::string::npos || n.find("..") != std::string::npos)
                throw std::runtime_error("The naming pattern must not contain paths");
            return o.directory / pathFromUtf8(n + "." + o.format);
        };
        const int size = o.size > 0 ? o.size : set.size;
        auto write = [&](const std::string& ch, const Image8& img) {
            const fs::path p = name(ch);
            saveImage(p, resizeImage(img, size, size));
            written.push_back(p);
        };
        for (int c = 0; c < ChannelCount; ++c)
            if (o.channels & (1u << c)) write(channelName(c), c == Normal ? set.finalNormal() : set.composite(c));
        if (o.packOrm) {
            Image8 ao = set.composite(AmbientOcclusion);
            const Image8 ro = set.composite(Roughness), me = set.composite(Metallic);
            for (size_t i = 0; i < ao.px.size(); ++i) ao.px[i] = {ao.px[i].r, ro.px[i].r, me.px[i].r, 255};
            write("ORM", ao);
        }
    }
    return written;
}

} // namespace ap
