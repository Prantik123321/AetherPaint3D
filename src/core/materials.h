#pragma once
// Procedural smart materials and the node-graph evaluator.
#include "brush.h"

namespace ap {

const std::vector<std::string>& smartMaterialNames();
// Adds a group of editable fill layers with procedurally generated masks.
void applySmartMaterial(TextureSet& set, const Mesh& mesh, uint32_t material, const std::string& name, uint32_t seed = 1);

enum class NodeType { Color, Roughness, Metallic, Normal, Height, Noise, Image, ColorCorrect, Multiply, Add, Mix, Output, Count };
const char* nodeName(NodeType t);
std::vector<std::string> nodeInputs(NodeType t);
std::vector<std::string> nodeParams(NodeType t);

struct Node {
    int id = 0;
    NodeType type = NodeType::Color;
    float x = 0, y = 0;
    glm::vec4 p{0};          // meaning given by nodeParams()
    std::string image;       // Image node file (UTF-8)
    std::array<int, 5> in{}; // source node ids, 0 = unconnected
};

struct NodeGraph {
    std::vector<Node> nodes;
    int nextId = 1;
    std::map<std::string, std::shared_ptr<Image8>> images; // cache, not serialized

    Node& add(NodeType t, float x = 0, float y = 0);
    Node* find(int id);
    void remove(int id);
    // Returns false (and changes nothing) if the link would create a cycle.
    bool connect(int from, int to, int slot);
    void ensureOutput();
    glm::vec4 eval(int id, glm::vec2 uv, glm::vec3 pos) const;
    // Evaluates the Output node into a new paint layer.
    void bake(TextureSet& set, const Mesh& mesh, uint32_t material, const std::string& layerName);
    std::string toText() const;
    static NodeGraph fromText(const std::string& s);
};

} // namespace ap
