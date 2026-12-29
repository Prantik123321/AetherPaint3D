#pragma once
// 2D view of UV islands over the texture. Viewing and selection only: no unwrapping.
#include "document.h"

#include <QImage>
#include <QWidget>

namespace ap {

class UvEditor : public QWidget {
public:
    explicit UvEditor(Document& doc);
    void rebuild();                    // mesh or texture set changed
    void refresh() { stale_ = true; update(); } // texture changed
    void exportLayout();
    bool showOverlaps = false;
    int channel = BaseColor;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    QPointF toScreen(glm::vec2 uv) const;
    double side() const { return std::min(width(), height()) * 0.9 * zoom_; }
    Document& doc_;
    std::vector<int> island_; // per triangle of the active set, else -1
    QImage texture_, overlaps_;
    bool stale_ = true;
    int selected_ = -1, islands_ = 0, overlapTexels_ = 0;
    double zoom_ = 1;
    QPointF pan_, last_;
};

} // namespace ap
