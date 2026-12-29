#include "mesh.h"

#include <assimp/Exporter.hpp>
#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

namespace ap {

ImportResult importModel(const fs::path& p) {
    if (!fs::exists(p)) throw std::runtime_error("Model file not found: " + pathUtf8(p));
    Assimp::Importer importer;
    const aiScene* s = importer.ReadFile(pathUtf8(p).c_str(),
        aiProcess_Triangulate | aiProcess_JoinIdenticalVertices |
        aiProcess_GenSmoothNormals | aiProcess_SortByPType | aiProcess_FindInvalidData);
    if (!s || !s->mNumMeshes)
        throw std::runtime_error(std::string("Could not import model: ") + importer.GetErrorString());

    ImportResult r;
    Mesh& m = r.mesh;
    std::map<unsigned, uint32_t> matMap;
    bool missingUv = false, skipped = false, outsideUv = false;
    // One part per mesh instance in the node tree, with its transform applied.
    struct Instance { unsigned mesh; aiMatrix4x4 xf; std::string name; };
    std::vector<Instance> instances;
    auto walk = [&](auto&& self, const aiNode* node, aiMatrix4x4 parent, int depth) -> void {
        if (depth > 256 || instances.size() > 100000) throw std::runtime_error("Model hierarchy is too deep or large.");
        const aiMatrix4x4 xf = parent * node->mTransformation;
        for (unsigned i = 0; i < node->mNumMeshes; ++i)
            instances.push_back({node->mMeshes[i], xf, node->mName.C_Str()});
        for (unsigned i = 0; i < node->mNumChildren; ++i) self(self, node->mChildren[i], xf, depth + 1);
    };
    walk(walk, s->mRootNode, aiMatrix4x4(), 0);
    for (const Instance& inst : instances) {
        const unsigned mi = inst.mesh;
        const aiMesh* am = s->mMeshes[mi];
        const aiMatrix3x3 linear(inst.xf);
        const bool mirrored = linear.Determinant() < 0;
        aiMatrix3x3 normalXf = linear;
        if (linear.Determinant() != 0) normalXf.Inverse().Transpose();
        if (!(am->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) { skipped = true; continue; }
        auto it = matMap.find(am->mMaterialIndex);
        if (it == matMap.end()) {
            const aiMaterial* mat = s->mMaterials[am->mMaterialIndex];
            aiString an;
            std::string name = "Material";
            if (mat->Get(AI_MATKEY_NAME, an) == AI_SUCCESS && an.length) name = an.C_Str();
            const std::string base = name;
            for (int k = 2; std::find(m.materials.begin(), m.materials.end(), name) != m.materials.end(); ++k)
                name = base + "_" + std::to_string(k);
            aiString tex;
            if (mat->GetTexture(aiTextureType_DIFFUSE, 0, &tex) == AI_SUCCESS) {
                const fs::path tp = p.parent_path() / pathFromUtf8(tex.C_Str());
                if (tex.length && tex.data[0] != '*' && fs::exists(tp)) r.baseColorTextures[name] = tp;
                else r.warnings.push_back("Texture of material '" + name + "' is embedded or missing and was not loaded.");
            }
            for (auto type : {aiTextureType_NORMALS, aiTextureType_HEIGHT, aiTextureType_METALNESS, aiTextureType_DIFFUSE_ROUGHNESS,
                              aiTextureType_EMISSIVE, aiTextureType_AMBIENT_OCCLUSION, aiTextureType_OPACITY}) {
                if (!mat->GetTextureCount(type)) continue;
                r.warnings.push_back("Material '" + name + "' has normal/roughness/metallic or other maps. Only the base colour map is imported.");
                break;
            }
            it = matMap.emplace(am->mMaterialIndex, uint32_t(m.materials.size())).first;
            m.materials.push_back(name);
        }
        const uint32_t base = uint32_t(m.v.size());
        const uint32_t firstTri = uint32_t(m.triCount());
        if (!am->HasTextureCoords(0)) missingUv = true;
        for (unsigned i = 0; i < am->mNumVertices; ++i) {
            Vertex v;
            const aiVector3D wp = inst.xf * am->mVertices[i];
            v.p = {wp.x, wp.y, wp.z};
            if (am->HasNormals()) {
                aiVector3D wn = normalXf * am->mNormals[i];
                wn.NormalizeSafe();
                v.n = {wn.x, wn.y, wn.z};
            }
            if (am->HasTextureCoords(0)) v.uv = {am->mTextureCoords[0][i].x, am->mTextureCoords[0][i].y};
            if (v.uv.x < -0.001f || v.uv.x > 1.001f || v.uv.y < -0.001f || v.uv.y > 1.001f) outsideUv = true;
            m.v.push_back(v);
        }
        for (unsigned f = 0; f < am->mNumFaces; ++f) {
            const aiFace& face = am->mFaces[f];
            if (face.mNumIndices != 3) continue;
            for (int k = 0; k < 3; ++k) m.idx.push_back(base + face.mIndices[mirrored ? 2 - k : k]);
            m.triMat.push_back(it->second);
        }
        const std::string name = !inst.name.empty() ? inst.name : am->mName.length ? am->mName.C_Str() : "Mesh " + std::to_string(mi + 1);
        m.parts.push_back({name, firstTri, uint32_t(m.triCount()) - firstTri});
    }
    if (!m.triCount()) throw std::runtime_error("The file contains no triangles.");
    if (m.triCount() > 2000000) throw std::runtime_error("Model has more than 2 million triangles.");
    m.hasUV = !missingUv;
    if (missingUv)
        r.warnings.push_back("Some meshes have no UV coordinates. Painting needs UVs; unwrap the model in a DCC tool first.");
    if (outsideUv) r.warnings.push_back("Some UVs lie outside 0-1. Only the 0-1 tile is paintable (no UDIM).");
    if (skipped) r.warnings.push_back("Point and line primitives were skipped.");
    if (s->mNumAnimations) r.warnings.push_back("Animations are not imported.");
    m.computeTangents();
    return r;
}

void exportModel(const Mesh& m, const fs::path& p, const std::map<std::string, std::string>& baseColorFiles) {
    std::string e = pathUtf8(p.extension());
    for (auto& c : e) c = char(std::tolower(static_cast<unsigned char>(c)));
    std::string fmt;
    if (e == ".obj") fmt = "obj";
    else if (e == ".gltf") fmt = "gltf2";
    else if (e == ".glb") fmt = "glb2";
    else if (e == ".stl") fmt = "stlb";
    else if (e == ".ply") fmt = "plyb";
    else throw std::runtime_error("Unsupported export format: " + e);

    aiScene scene; // aiScene's destructor releases everything allocated below
    scene.mRootNode = new aiNode("root");
    scene.mNumMaterials = unsigned(std::max<size_t>(1, m.materials.size()));
    scene.mMaterials = new aiMaterial*[scene.mNumMaterials];
    for (unsigned i = 0; i < scene.mNumMaterials; ++i) {
        auto* mat = scene.mMaterials[i] = new aiMaterial;
        const std::string name = i < m.materials.size() ? m.materials[i] : "Material";
        const aiString an(name);
        mat->AddProperty(&an, AI_MATKEY_NAME);
        if (auto it = baseColorFiles.find(name); it != baseColorFiles.end()) {
            const aiString t(it->second);
            mat->AddProperty(&t, AI_MATKEY_TEXTURE(aiTextureType_DIFFUSE, 0));
        }
    }
    std::vector<std::vector<uint32_t>> byMat(scene.mNumMaterials);
    for (size_t t = 0; t < m.triCount(); ++t) byMat[m.triMat[t]].push_back(uint32_t(t));
    std::vector<unsigned> used;
    for (unsigned i = 0; i < byMat.size(); ++i)
        if (!byMat[i].empty()) used.push_back(i);

    scene.mNumMeshes = unsigned(used.size());
    scene.mMeshes = new aiMesh*[used.size()];
    scene.mRootNode->mNumMeshes = scene.mNumMeshes;
    scene.mRootNode->mMeshes = new unsigned[used.size()];
    for (unsigned k = 0; k < used.size(); ++k) {
        const auto& tris = byMat[used[k]];
        auto* am = scene.mMeshes[k] = new aiMesh;
        scene.mRootNode->mMeshes[k] = k;
        am->mName = aiString(used[k] < m.materials.size() ? m.materials[used[k]] : "Mesh");
        am->mMaterialIndex = used[k];
        am->mPrimitiveTypes = aiPrimitiveType_TRIANGLE;
        std::map<uint32_t, uint32_t> remap;
        std::vector<uint32_t> verts;
        am->mNumFaces = unsigned(tris.size());
        am->mFaces = new aiFace[tris.size()];
        for (size_t f = 0; f < tris.size(); ++f) {
            am->mFaces[f].mNumIndices = 3;
            am->mFaces[f].mIndices = new unsigned[3];
            for (int c = 0; c < 3; ++c) {
                const uint32_t vi = m.idx[tris[f] * 3 + c];
                auto [it, added] = remap.emplace(vi, uint32_t(verts.size()));
                if (added) verts.push_back(vi);
                am->mFaces[f].mIndices[c] = it->second;
            }
        }
        am->mNumVertices = unsigned(verts.size());
        am->mVertices = new aiVector3D[verts.size()];
        am->mNormals = new aiVector3D[verts.size()];
        am->mTextureCoords[0] = new aiVector3D[verts.size()];
        am->mNumUVComponents[0] = 2;
        for (size_t i = 0; i < verts.size(); ++i) {
            const Vertex& v = m.v[verts[i]];
            am->mVertices[i] = {v.p.x, v.p.y, v.p.z};
            am->mNormals[i] = {v.n.x, v.n.y, v.n.z};
            am->mTextureCoords[0][i] = {v.uv.x, v.uv.y, 0};
        }
    }
    Assimp::Exporter exporter;
    if (exporter.Export(&scene, fmt.c_str(), pathUtf8(p).c_str()) != aiReturn_SUCCESS)
        throw std::runtime_error(std::string("Model export failed: ") + exporter.GetErrorString());
}

} // namespace ap
