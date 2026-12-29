#pragma once
// Project and material files, and texture export. Format: docs/FILE_FORMAT.md
#include "materials.h"
#include "render.h"

namespace ap {

struct Project {
    Mesh mesh;
    std::vector<TextureSet> sets; // one per mesh material
    Camera camera;
    std::vector<Light> lights;
    Environment env;
    NodeGraph graph;
    std::string author, notes;

    static Project create(Mesh mesh, int textureSize);
};

constexpr uint32_t kProjectVersion = 1;
std::vector<uint8_t> serializeProject(const Project& p);
Project deserializeProject(const std::vector<uint8_t>& data); // throws on corruption
void saveProject(const Project& p, const fs::path& file);
Project loadProject(const fs::path& file);

// A saved material is a layer stack without any mesh. Loading appends it to `set`.
void saveMaterial(const TextureSet& set, const fs::path& file);
void loadMaterial(TextureSet& set, const fs::path& file);

struct ExportOptions {
    fs::path directory;
    std::string format = "png";             // png tga jpg bmp hdr
    std::string pattern = "{set}_{channel}";
    uint32_t channels = (1u << ChannelCount) - 1;
    int size = 0;                           // 0 = texture set size
    bool packOrm = false;                   // extra AO/Roughness/Metallic texture
};
std::vector<fs::path> exportTextures(const std::vector<TextureSet>& sets, const ExportOptions& o);

} // namespace ap
