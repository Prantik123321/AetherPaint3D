#pragma once
// Triangle meshes, spatial queries and model import/export (Assimp).
#include "image.h"
#include <map>

namespace ap {

struct Vertex {
    glm::vec3 p{0};
    glm::vec3 n{0, 1, 0};
    glm::vec2 uv{0};
    glm::vec4 t{1, 0, 0, 1}; // tangent + handedness
};

struct MeshPart {
    std::string name;
    uint32_t firstTri = 0, triCount = 0;
};

struct Mesh {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    std::vector<uint32_t> triMat; // material (texture set) per triangle
    std::vector<std::string> materials;
    std::vector<MeshPart> parts;
    bool hasUV = true;

    size_t triCount() const { return idx.size() / 3; }
    const Vertex& vert(size_t tri, int k) const { return v[idx[tri * 3 + k]]; }
    void bounds(glm::vec3& lo, glm::vec3& hi) const;
    glm::vec3 faceNormal(size_t tri) const;
    void computeNormals();
    void computeTangents();
};

Mesh makeCube();
Mesh makeSphere(int rings = 32, int sectors = 48);
Mesh makePlane();

struct Hit {
    uint32_t tri = 0;
    float t = 0;
    glm::vec3 bary{0}, pos{0}, n{0, 1, 0};
    glm::vec2 uv{0};
};

class Bvh {
public:
    void build(const Mesh& m);
    bool raycast(glm::vec3 origin, glm::vec3 dir, Hit& out, float tMax = 1e30f) const;
    void querySphere(glm::vec3 c, float r, std::vector<uint32_t>& out) const;

private:
    struct Node { glm::vec3 lo, hi; uint32_t first, count, right; };
    uint32_t buildNode(uint32_t first, uint32_t count, int depth);
    const Mesh* mesh_ = nullptr;
    std::vector<Node> nodes_;
    std::vector<uint32_t> order_;
    std::vector<glm::vec3> centers_;
};

struct ImportResult {
    Mesh mesh;
    std::vector<std::string> warnings;
    std::map<std::string, fs::path> baseColorTextures; // material name -> file
};

ImportResult importModel(const fs::path& p);
// Format comes from the extension: obj, gltf, glb, stl, ply.
void exportModel(const Mesh& m, const fs::path& p, const std::map<std::string, std::string>& baseColorFiles = {});

} // namespace ap
