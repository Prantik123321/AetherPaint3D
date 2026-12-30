#pragma once
// The open project plus editing state shared by all panels.
#include "core/project.h"

#include <QString>
#include <deque>
#include <functional>\n#include <optional>

namespace ap {

inline QString qs(const std::string& s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
inline fs::path toPath(const QString& s) { return pathFromUtf8(s.toStdString()); }
inline QString fromPath(const fs::path& p) { return qs(pathUtf8(p)); }

struct Document {
    Project project;
    Bvh bvh;
    Painter painter;
    fs::path file;
    bool modified = false;
    int set = 0;
    uint64_t layer = 0;
    bool paintMask = false;
    Brush brush = brushPreset(BrushKind::Basic);
    int undoLimit = 30;

    std::function<void()> onProject;            // mesh or project replaced
    std::function<void()> onLayers;             // layer stack changed
    std::function<void(int, Rect, uint32_t)> onPixels; // set, region, channel bits
    std::function<void()> onScene;              // camera, lights, environment
    std::function<void(const QString&)> onMessage;

    TextureSet& textures() { return project.sets[size_t(set)]; }
    void say(const QString& m) { if (onMessage) onMessage(m); }

    void reset(Project p, const fs::path& path = {}) {
        painter.end();
        project = std::move(p);
        bvh.build(project.mesh);
        painter.setMesh(&project.mesh, &bvh);
        file = path;
        set = 0;
        paintMask = false;
        modified = false;
        undo_.clear();
        redo_.clear();
        selectTop();
        if (onProject) onProject();
    }
    void selectTop() { layer = textures().layers.empty() ? 0 : textures().layers.back().id; }

    // Call before changing the layer stack.
    void checkpoint() {
        undo_.push_back({set, textures().layers, textures().nextId});
        while (int(undo_.size()) > undoLimit) undo_.pop_front();
        redo_.clear();
        modified = true;
    }
    void checkpointMesh() {\n        undo_.push_back({set, textures().layers, textures().nextId, project.mesh});\n        while (int(undo_.size()) > undoLimit) undo_.pop_front();\n        redo_.clear();\n        modified = true;\n    }\n    void clearHistory() { undo_.clear(); redo_.clear(); }
    bool undo() { return step(undo_, redo_); }
    bool redo() { return step(redo_, undo_); }

    // Refresh everything that depends on layer contents.
    void layersChanged() {
        modified = true;
        if (onLayers) onLayers();
        pixelsChanged({0, 0, textures().size, textures().size});
    }
    void pixelsChanged(Rect r, uint32_t channels = (1u << ChannelCount) - 1) {
        if (onPixels) onPixels(set, r, channels);
    }

private:
    struct State { int set; std::vector<Layer> layers; uint64_t nextId; std::optional<Mesh> mesh; };
    bool step(std::deque<State>& from, std::deque<State>& to) {
        if (from.empty() || painter.active()) return false;
        State s = std::move(from.back());
        from.pop_back();
        set = s.set;
        to.push_back({set, textures().layers, textures().nextId,
                      s.mesh ? std::optional<Mesh>(project.mesh) : std::nullopt});
        textures().layers = std::move(s.layers);
        textures().nextId = s.nextId;
        if (s.mesh) {
            project.mesh = std::move(*s.mesh);
            bvh.build(project.mesh);
            painter.setMesh(&project.mesh, &bvh);
            if (onProject) onProject();
        }
        if (!textures().find(layer)) selectTop();
        layersChanged();
        return true;
    }
    std::deque<State> undo_, redo_;
};

} // namespace ap
