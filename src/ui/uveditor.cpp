#include "uveditor.h"

#include <QFileDialog>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>
#include <numeric>

namespace ap {

UvEditor::UvEditor(Document& doc) : doc_(doc) { setMinimumSize(240, 200); }

void UvEditor::rebuild() {
    const Mesh& m = doc_.project.mesh;
    selected_ = -1;
    stale_ = true;
    // Islands: triangles connected by an edge with identical UVs.
    std::vector<int> parent(m.triCount());
    std::iota(parent.begin(), parent.end(), 0);
    auto root = [&](int i) {
        while (parent[size_t(i)] != i) i = parent[size_t(i)] = parent[size_t(parent[size_t(i)])];
        return i;
    };
    using P = std::pair<int, int>;
    std::map<std::pair<P, P>, int> edges;
    auto q = [](glm::vec2 v) { return P(int(std::lround(v.x * 100000)), int(std::lround(v.y * 100000))); };
    std::vector<uint8_t> count(512 * 512, 0);
    for (size_t t = 0; t < m.triCount(); ++t) {
        if (m.triMat[t] != uint32_t(doc_.set)) continue;
        glm::vec2 p[3];
        for (int k = 0; k < 3; ++k) {
            P a = q(m.vert(t, k).uv), b = q(m.vert(t, (k + 1) % 3).uv);
            if (b < a) std::swap(a, b);
            auto [it, added] = edges.emplace(std::make_pair(a, b), int(t));
            if (!added) parent[size_t(root(int(t)))] = root(it->second);
            p[k] = {m.vert(t, k).uv.x * 512, (1 - m.vert(t, k).uv.y) * 512};
        }
        // Count strictly covered texels for the overlap display.
        const float det = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
        if (std::abs(det) < 1e-6f) continue;
        const glm::vec2 lo = glm::max(glm::min(p[0], glm::min(p[1], p[2])), glm::vec2(0));
        const glm::vec2 hi = glm::min(glm::max(p[0], glm::max(p[1], p[2])), glm::vec2(511));
        for (int y = int(lo.y); y <= int(hi.y); ++y)
            for (int x = int(lo.x); x <= int(hi.x); ++x) {
                const glm::vec2 d = glm::vec2(x + 0.5f, y + 0.5f) - p[0];
                const float v = (d.x * (p[2].y - p[0].y) - (p[2].x - p[0].x) * d.y) / det;
                const float w = ((p[1].x - p[0].x) * d.y - d.x * (p[1].y - p[0].y)) / det;
                if (v > 0.002f && w > 0.002f && v + w < 0.998f && count[size_t(y * 512 + x)] < 255) ++count[size_t(y * 512 + x)];
            }
    }
    island_.assign(m.triCount(), -1);
    std::map<int, int> ids;
    for (size_t t = 0; t < m.triCount(); ++t)
        if (m.triMat[t] == uint32_t(doc_.set)) island_[t] = ids.emplace(root(int(t)), int(ids.size())).first->second;
    islands_ = int(ids.size());
    overlaps_ = QImage(512, 512, QImage::Format_ARGB32);
    overlaps_.fill(Qt::transparent);
    overlapTexels_ = 0;
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x)
            if (count[size_t(y * 512 + x)] > 1) { overlaps_.setPixel(x, y, qRgba(255, 40, 40, 170)); ++overlapTexels_; }
    update();
}

QPointF UvEditor::toScreen(glm::vec2 uv) const {
    const double s = side();
    return QPointF(width() / 2.0 - s / 2 + uv.x * s, height() / 2.0 - s / 2 + (1 - uv.y) * s) + pan_;
}

void UvEditor::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(24, 26, 31));
    if (doc_.project.sets.empty()) return;
    const TextureSet& s = doc_.textures();
    if (stale_) { // preview is limited to 1024 px to save memory
        const Image8 full = s.composite(channel);
        const Image8 small = s.size > 1024 ? resizeImage(full, 1024, 1024) : full;
        texture_ = QImage(reinterpret_cast<const uchar*>(small.px.data()), small.w, small.h, QImage::Format_RGBA8888).copy();
        stale_ = false;
    }
    const QRectF r(toScreen({0, 1}), toScreen({1, 0}));
    p.drawImage(r, texture_);
    if (showOverlaps) p.drawImage(r, overlaps_);
    p.setRenderHint(QPainter::Antialiasing);
    const Mesh& m = doc_.project.mesh;
    for (size_t t = 0; t < island_.size() && t < m.triCount(); ++t) {
        if (island_[t] < 0) continue;
        QPolygonF poly;
        for (int k = 0; k < 3; ++k) poly << toScreen(m.vert(t, k).uv);
        const bool sel = island_[t] == selected_;
        p.setBrush(sel ? QBrush(QColor(255, 160, 40, 70)) : QBrush(Qt::NoBrush));
        p.setPen(QPen(sel ? QColor(255, 170, 50) : QColor(120, 200, 255, 200), 0));
        p.drawPolygon(poly);
    }
    p.setPen(Qt::white);
    QString info = QString("%1 — %2 px — %3 UV island(s)").arg(qs(s.name)).arg(s.size).arg(islands_);
    if (overlapTexels_) info += " — overlapping UVs detected";
    if (selected_ >= 0) info += QString(" — island %1 selected").arg(selected_ + 1);
    p.drawText(10, 20, info);
}

void UvEditor::mousePressEvent(QMouseEvent* e) {
    last_ = e->position();
    if (e->button() != Qt::LeftButton) return;
    selected_ = -1;
    const Mesh& m = doc_.project.mesh;
    for (size_t t = 0; t < island_.size() && t < m.triCount(); ++t) {
        if (island_[t] < 0) continue;
        QPolygonF poly;
        for (int k = 0; k < 3; ++k) poly << toScreen(m.vert(t, k).uv);
        if (poly.containsPoint(e->position(), Qt::OddEvenFill)) { selected_ = island_[t]; break; }
    }
    update();
}

void UvEditor::mouseMoveEvent(QMouseEvent* e) {
    if (e->buttons() & (Qt::MiddleButton | Qt::RightButton)) pan_ += e->position() - last_;
    last_ = e->position();
    update();
}

void UvEditor::wheelEvent(QWheelEvent* e) {
    const double f = std::pow(1.0015, e->angleDelta().y());
    const double z = std::clamp(zoom_ * f, 0.1, 40.0);
    const QPointF c = e->position() - QPointF(width() / 2.0, height() / 2.0);
    pan_ = c - (c - pan_) * (z / zoom_);
    zoom_ = z;
    update();
}

void UvEditor::exportLayout() {
    const QString f = QFileDialog::getSaveFileName(this, "Export UV layout", "uv_layout.png", "PNG (*.png)");
    if (f.isEmpty()) return;
    const int n = doc_.textures().size;
    QImage img(n, n, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::black, 1));
        const Mesh& m = doc_.project.mesh;
        for (size_t t = 0; t < m.triCount(); ++t) {
            if (m.triMat[t] != uint32_t(doc_.set)) continue;
            QPolygonF poly;
            for (int k = 0; k < 3; ++k) poly << QPointF(m.vert(t, k).uv.x * n, (1 - m.vert(t, k).uv.y) * n);
            p.drawPolygon(poly);
        }
    }
    doc_.say(img.save(f, "PNG") ? "UV layout exported." : "Could not write the UV layout.");
}

} // namespace ap
