#pragma once
// Camera, lights, environment and a multithreaded CPU path tracer.
#include "layers.h"
#include "mesh.h"
#include <atomic>
#include <functional>

namespace ap {

struct Camera {
    float yaw = 35, pitch = 22, distance = 6, fov = 40;
    glm::vec3 target{0};
    bool ortho = false;
    glm::vec3 position() const;
    glm::mat4 view() const;
    glm::mat4 projection(float aspect) const;
    // ndc in -1..1, y up
    void ray(glm::vec2 ndc, float aspect, glm::vec3& origin, glm::vec3& dir) const;
    void frame(const Mesh& m);
};

enum class LightType { Directional, Point, Spot };
struct Light {
    LightType type = LightType::Directional;
    glm::vec3 pos{3, 4, 3};  // directional lights shine from pos towards the origin
    glm::vec3 color{1, 1, 1};
    float intensity = 2.5f;
    float angle = 35;        // spot half angle, degrees
};

const std::vector<std::string>& environmentPresetNames();
struct Environment {
    int preset = 4;
    std::string hdrPath; // UTF-8; overrides the preset when set
    std::shared_ptr<ImageF> image;
    float rotation = 0, intensity = 1;
    bool visible = true;
    void load(); // (re)builds `image` from hdrPath or preset
    glm::vec3 sample(glm::vec3 dir) const;
};

struct RenderSettings {
    int width = 1024, height = 1024, samples = 64, bounces = 4;
    float exposure = 0;           // stops
    float aperture = 0, focus = 0; // depth of field; focus 0 = camera target
    float bloom = 0;
    bool transparent = false, shadows = true, filmic = true, denoise = true;
    glm::vec3 background{0.08f, 0.09f, 0.11f}; // used when the environment is hidden
};

// Flattened material textures of one texture set.
struct MaterialMaps {
    Image8 base, rough, metal, normal, ao, opacity, emissive;
};
MaterialMaps flattenMaterial(const TextureSet& s);

struct RenderScene {
    Mesh mesh;
    std::vector<MaterialMaps> materials;
    Camera camera;
    std::vector<Light> lights;
    Environment env;
};

struct RenderResult {
    ImageF hdr;                // linear radiance
    std::vector<float> alpha;  // coverage, for transparent backgrounds
    int samples = 0;
};

// Calls `progress` after each sample pass. Returns when done or cancelled.
RenderResult renderScene(const RenderScene& scene, const RenderSettings& s, std::atomic<bool>& cancel,
                         const std::function<void(const RenderResult&, int done)>& progress = {});
Image8 tonemap(const RenderResult& r, const RenderSettings& s);

} // namespace ap
