#pragma once
// Layer stack and PBR texture sets. Layers are value types: copying a stack
// shares tile memory (copy-on-write), which is how undo/redo works.
#include "image.h"

namespace ap {

enum Channel { BaseColor, Roughness, Metallic, Normal, Height, AmbientOcclusion, Opacity, Emissive, ChannelCount };
const char* channelName(int c);
Rgba channelDefault(int c);
inline bool channelIsSrgb(int c) { return c == BaseColor || c == Emissive; }

enum class Blend { Normal, Multiply, Screen, Overlay, Add, Subtract, SoftLight, HardLight, Count };
const char* blendName(Blend b);
glm::vec3 blendRgb(Blend mode, glm::vec3 base, glm::vec3 top);

enum class LayerType { Paint, Fill, Group, Image, Count };

struct Layer {
    uint64_t id = 0;
    std::string name;
    LayerType type = LayerType::Paint;
    bool visible = true, locked = false;
    float opacity = 1.f;
    Blend blend = Blend::Normal;
    uint32_t channels = (1u << ChannelCount) - 1; // channels this layer affects
    std::array<TiledImage, ChannelCount> px;      // Paint / Image layers
    std::array<Rgba, ChannelCount> fill{};        // Fill layers
    bool hasMask = false, maskInvert = false;
    uint8_t maskBase = 255; // value of unpainted mask texels: 255 white, 0 black
    float maskOpacity = 1.f;
    TiledImage mask; // grey value in r
    std::vector<Layer> children; // Group layers, bottom first

    float maskAt(int x, int y) const;
};

struct TextureSet {
    std::string name;
    int size = 1024;
    std::vector<Layer> layers; // bottom first
    uint64_t nextId = 1;

    Layer makeLayer(LayerType type, const std::string& name);
    Layer& add(LayerType type, const std::string& name, uint64_t parent = 0);
    Layer* find(uint64_t id);
    // The sibling list containing `id` (and its index), or nullptr.
    std::vector<Layer>* parentList(uint64_t id, size_t* index = nullptr);
    bool remove(uint64_t id);
    uint64_t duplicate(uint64_t id);
    bool move(uint64_t id, int delta);      // reorder within its list
    bool intoGroup(uint64_t id);            // into the group directly below
    bool outOfGroup(uint64_t id);
    bool isLocked(uint64_t id) const;       // the layer or any parent group
    void addMask(uint64_t id, bool white);

    // Composites one channel over its default value. `out` holds r.w()*r.h() texels.
    void composite(int channel, const Rect& r, Rgba* out) const;
    Image8 composite(int channel) const;
    // Normal channel combined with normals derived from the height channel.
    Image8 finalNormal(float heightStrength = 4.f) const;
    void resize(int newSize); // resamples every layer
    size_t memoryBytes() const;
};

} // namespace ap
