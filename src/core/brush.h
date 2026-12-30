#pragma once
// UV-aware 3D painting. A dab is a sphere on the model surface; every texel
// whose 3D position lies inside it is affected, so strokes cross UV seams.
#include "layers.h"
#include "mesh.h"
#include "noise.h"
#include <unordered_map>

namespace ap {

enum class BrushKind {
    Basic, Soft, Hard, Airbrush, Pencil, Eraser, Smudge, Blur, Sharpen, Clone,
    Spray, Noise, Texture, Stamp, EdgeWear, Height, NormalDetail, Grunge, Dirt, Metallic, Cloud, Count
};
const char* brushName(BrushKind k);
const char* brushCategory(BrushKind k);

struct Brush {
    BrushKind kind = BrushKind::Basic;
    std::string name;
    float radius = 0.12f; // model space units
    float opacity = 1.f, flow = 1.f, hardness = 0.6f;
    float spacing = 0.15f;  // fraction of radius
    float rotation = 0.f;   // degrees
    float jitter = 0.f;     // random rotation and size variation 0..1
    float scatter = 0.f;    // random offset, fraction of radius
    float strength = 0.5f;  // height/normal/blur/smudge amount
    float texScale = 4.f;
    bool pressureSize = true, pressureOpacity = false;
    bool subtract = false;  // Height brush: lower instead of raise
    uint32_t channels = 1u << BaseColor;
    std::array<glm::vec4, ChannelCount> value{};
    std::shared_ptr<Image8> alpha;   // tip shape (grey level)
    std::shared_ptr<Image8> texture; // colour source for the Texture brush
};

Brush brushPreset(BrushKind k);
std::string brushToText(const Brush& b);
Brush brushFromText(const std::string& s);

// Convex hard edges of a mesh, used by edge wear.
class EdgeField {
public:
    void build(const Mesh& m, float width);
    // 1 on a sharp convex edge, falling to 0 at `width` away.
    float at(glm::vec3 p) const;
    bool empty() const { return grid_.empty(); }

private:
    struct Seg { glm::vec3 a, b; };
    float width_ = 0.1f;
    std::unordered_map<uint64_t, std::vector<Seg>> grid_;
};

// Which triangle owns each texel of one texture set (-1: none), with padding
// around UV islands so filtering never shows seams.
struct TexelMap {
    int size = 0;
    std::vector<int32_t> owner;
    std::vector<uint8_t> inside; // 1 if really covered, 0 if padding
    void build(const Mesh& m, uint32_t material, int size);
};

struct TexelGeom {
    glm::vec3 pos, n, t, b;
};
// Surface data for one texel of `tri` (positions clamped to the triangle).
TexelGeom texelGeom(const Mesh& m, uint32_t tri, int x, int y, int size, float* inside = nullptr);

class Painter {
public:
    void setMesh(const Mesh* m, const Bvh* b);
    void begin(TextureSet& set, uint32_t material, uint64_t layer, const Brush& brush, bool paintMask);
    bool active() const { return set_ != nullptr; }
    // Feed successive surface hits; dabs are placed according to brush spacing.
    Rect stroke(const Hit& h, float pressure);
    // Deposit again at the same place (airbrush held still).
    Rect dwell(const Hit& h, float pressure);
    void end();
    void setCloneSource(const Hit& h) { cloneSource_ = h.pos; hasSource_ = true; cloneOffsetSet_ = false; }
    bool hasCloneSource() const { return hasSource_; }
    const TexelMap& texelMap(uint32_t material, int size);
    int dabCount() const { return dabs_; }

private:
    struct Texel { int x, y; float w; TexelGeom g; glm::vec2 local; };
    Rect dab(const Hit& h, float pressure);
    bool sampleAt(glm::vec3 p, glm::vec3 n, float r, int& x, int& y) const;

    const Mesh* mesh_ = nullptr;
    const Bvh* bvh_ = nullptr;
    std::map<std::pair<uint32_t, int>, TexelMap> maps_;
    EdgeField edges_;
    float edgeWidth_ = 0;

    TextureSet* set_ = nullptr;
    const TexelMap* map_ = nullptr;
    uint32_t material_ = 0;
    uint64_t layer_ = 0;
    Brush brush_;
    bool mask_ = false;
    Layer before_; // layer as it was when the stroke started
    std::unordered_map<uint32_t, float> coverage_; // texel -> accumulated alpha
    std::vector<uint32_t> stamp_, slot_, tris_;
    uint32_t dabId_ = 0;
    bool hasLast_ = false, hasSource_ = false, cloneOffsetSet_ = false;
    Hit last_;
    glm::vec3 lastDab_{0}, cloneSource_{0}, cloneOffset_{0}, smudgeDelta_{0};
    float travelled_ = 0;
    int dabs_ = 0;
    Rng rng_{12345};
};

} // namespace ap
