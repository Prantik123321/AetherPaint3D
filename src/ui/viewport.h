#pragma once
#include "document.h"

#include <QElapsedTimer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QTimer>
#include <memory>

namespace ap {

class Viewport : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
public:
    explicit Viewport(Document& doc, QWidget* parent = nullptr);
    ~Viewport() override;

    void meshChanged() { meshDirty_ = true; texturesDirty_ = true; update(); }
    void pixelsChanged(int set, Rect r, uint32_t channels);
    void sceneChanged() { envDirty_ = true; update(); }
    void focusPart(int part); // -1: whole model
    void resetCamera();

    int view = 0;        // 0 material, 1 solid, 2.. channel
    bool wireframe = false, grid = true;
    int highlightPart = -1;
    float exposure = 0;
    QColor background{26, 29, 36};

    bool ready() const { return ok_; }
    QString rendererName() const { return renderer_; }
    QString error() const { return error_; }
    std::function<void()> onReady;

protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void tabletEvent(QTabletEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Drag { None, Paint, Orbit, Pan, Move };
    void press(QPointF p, Qt::MouseButton button, Qt::KeyboardModifiers mods, float pressure);
    void drag(QPointF p, float pressure);
    void release();
    bool pick(QPointF p, Hit& h) const;
    void paintSegment(QPointF from, QPointF to, float pressure);
    uint32_t touchedChannels();
    void uploadMesh();
    void uploadTextures();
    void uploadEnvironment();
    void flushDirty();
    void drawLines(const std::vector<float>& data, const glm::mat4& mvp);
    void cleanup();

    Document& doc_;
    std::unique_ptr<QOpenGLShaderProgram> mesh_, sky_, line_, ground_, depth_;
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0, lineVao_ = 0, lineVbo_ = 0, emptyVao_ = 0, envTex_ = 0, groundVao_ = 0, groundVbo_ = 0, shadowTex_ = 0, shadowFbo_ = 0;
    std::vector<std::array<GLuint, ChannelCount>> textures_;
    std::vector<std::pair<uint32_t, uint32_t>> matRanges_, partRanges_; // first index, count
    std::vector<uint32_t> matOfPart_;
    std::vector<std::pair<Rect, uint32_t>> dirty_;
    bool shadowReady_ = false;
    bool ok_ = false, meshDirty_ = true, texturesDirty_ = true, envDirty_ = true, spaceDown_ = false, tablet_ = false;\n    bool moveArmed_ = false;\n    int moveAxis_ = -1; // -1 free, 0 X, 1 Y, 2 Z
    Drag drag_ = Drag::None;
    QPointF last_;
    float pressure_ = 1;
    bool hover_ = false;
    Hit hoverHit_;
    QTimer airTimer_;
    QString renderer_, error_;
};

} // namespace ap
