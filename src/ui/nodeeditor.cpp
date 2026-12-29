#include "nodeeditor.h"

#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace ap {

// Draws the graph. Drag from an output dot to an input dot to connect,
// right-click an input to disconnect, right-click empty space to add.
class NodeCanvas : public QWidget {
public:
    NodeCanvas(Document& d) : doc(d) {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setMinimumSize(300, 240);
    }
    Document& doc;
    int selected = 0;
    std::function<void(int)> onSelect;
    std::map<int, QImage> previews;

    void changed() {
        doc.modified = true;
        previews.clear();
        update();
    }

protected:
    static constexpr int W = 130;
    NodeGraph& graph() { return doc.project.graph; }
    int height_(const Node& n) const { return 28 + std::max(int(nodeInputs(n.type).size()), 3) * 18 + 6; }
    QRectF box(const Node& n) const { return QRectF(n.x, n.y, W, height_(n)).translated(pan); }
    QPointF inPort(const Node& n, int i) const { return box(n).topLeft() + QPointF(0, 36 + i * 18); }
    QPointF outPort(const Node& n) const { return box(n).topLeft() + QPointF(W, 36); }

    const QImage& preview(const Node& n) {
        auto it = previews.find(n.id);
        if (it != previews.end()) return it->second;
        QImage img(24, 24, QImage::Format_RGB32);
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x) {
                const glm::vec2 uv(x / 24.f, 1 - y / 24.f);
                const Rgba c = toRgba(graph().eval(n.id, uv, glm::vec3(uv * 2.f - 1.f, 0)));
                img.setPixel(x, y, qRgb(c.r, c.g, c.b));
            }
        return previews[n.id] = img;
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(22, 24, 29));
        auto wire = [&](QPointF a, QPointF b) {
            QPainterPath path(a);
            path.cubicTo(a + QPointF(60, 0), b - QPointF(60, 0), b);
            p.strokePath(path, QPen(QColor(220, 180, 90), 2));
        };
        for (const Node& n : graph().nodes)
            for (int i = 0; i < int(nodeInputs(n.type).size()); ++i)
                if (const Node* s = graph().find(n.in[size_t(i)])) wire(outPort(*s), inPort(n, i));
        if (from) wire(outPort(*graph().find(from)), mouse);
        for (const Node& n : graph().nodes) {
            const QRectF r = box(n);
            p.setPen(QPen(n.id == selected ? QColor(255, 165, 50) : QColor(70, 76, 90), 1.5));
            p.setBrush(QColor(42, 46, 56));
            p.drawRoundedRect(r, 6, 6);
            p.setPen(Qt::white);
            p.drawText(r.adjusted(8, 5, -8, 0), Qt::AlignTop | Qt::AlignLeft, nodeName(n.type));
            const auto inputs = nodeInputs(n.type);
            p.setBrush(QColor(220, 180, 90));
            for (int i = 0; i < int(inputs.size()); ++i) {
                p.setPen(Qt::NoPen);
                p.drawEllipse(inPort(n, i), 5, 5);
                p.setPen(QColor(190, 195, 205));
                p.drawText(inPort(n, i) + QPointF(9, 4), qs(inputs[size_t(i)]));
            }
            if (n.type != NodeType::Output) {
                p.setPen(Qt::NoPen);
                p.drawEllipse(outPort(n), 5, 5);
                p.drawImage(QRectF(r.right() - 34, r.bottom() - 34, 28, 28), preview(n));
            }
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        setFocus();
        last = mouse = e->position();
        for (const Node& n : graph().nodes)
            for (int i = 0; i < int(nodeInputs(n.type).size()); ++i)
                if (e->button() == Qt::RightButton && (inPort(n, i) - mouse).manhattanLength() < 14) {
                    graph().connect(0, n.id, i);
                    changed();
                    return;
                }
        for (const Node& n : graph().nodes)
            if (e->button() == Qt::LeftButton && n.type != NodeType::Output && (outPort(n) - mouse).manhattanLength() < 14) {
                from = n.id;
                return;
            }
        for (auto it = graph().nodes.rbegin(); it != graph().nodes.rend(); ++it)
            if (e->button() == Qt::LeftButton && box(*it).contains(mouse)) {
                selected = dragging = it->id;
                if (onSelect) onSelect(selected);
                update();
                return;
            }
        if (e->button() == Qt::RightButton) {
            QMenu menu(this);
            for (int t = 0; t < int(NodeType::Output); ++t) menu.addAction(nodeName(NodeType(t)))->setData(t);
            if (QAction* a = menu.exec(e->globalPosition().toPoint())) {
                const QPointF at = e->position() - pan;
                selected = graph().add(NodeType(a->data().toInt()), float(at.x()), float(at.y())).id;
                changed();
                if (onSelect) onSelect(selected);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        mouse = e->position();
        if (dragging) {
            if (Node* n = graph().find(dragging)) {
                n->x += float(mouse.x() - last.x());
                n->y += float(mouse.y() - last.y());
                doc.modified = true;
            }
        } else if (e->buttons() & (Qt::MiddleButton | Qt::LeftButton) && !from) {
            pan += mouse - last;
        }
        last = mouse;
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        if (from)
            for (const Node& n : graph().nodes)
                for (int i = 0; i < int(nodeInputs(n.type).size()); ++i)
                    if ((inPort(n, i) - mouse).manhattanLength() < 18) {
                        if (!graph().connect(from, n.id, i)) doc.say("That connection would create a loop.");
                        changed();
                    }
        from = dragging = 0;
        update();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) && selected) {
            graph().remove(selected);
            selected = 0;
            changed();
            if (onSelect) onSelect(0);
        } else QWidget::keyPressEvent(e);
    }

private:
    QPointF pan{20, 40}, last, mouse;
    int from = 0, dragging = 0;
};

NodeEditor::NodeEditor(Document& doc) : doc_(doc) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    auto* bar = new QHBoxLayout;
    root->addLayout(bar);
    auto button = [&](const QString& text, std::function<void()> fn) {
        auto* b = new QPushButton(text);
        bar->addWidget(b);
        QObject::connect(b, &QPushButton::clicked, this, fn);
    };
    button("Apply to new layer", [this] {
        try {
            doc_.checkpoint();
            doc_.project.graph.images.clear();
            doc_.project.graph.bake(doc_.textures(), doc_.project.mesh, uint32_t(doc_.set), "Node material");
            doc_.selectTop();
            doc_.layersChanged();
        } catch (const std::exception& e) {
            doc_.undo();
            QMessageBox::warning(this, "Node graph", e.what());
        }
    });
    button("Save graph…", [this] {
        const QString f = QFileDialog::getSaveFileName(this, "Save node graph", "material.apgraph", "Node graph (*.apgraph)");
        if (f.isEmpty()) return;
        try {
            const std::string t = doc_.project.graph.toText();
            writeFileAtomic(toPath(f), t.data(), t.size());
        } catch (const std::exception& e) { QMessageBox::warning(this, "Node graph", e.what()); }
    });
    button("Load graph…", [this] {
        const QString f = QFileDialog::getOpenFileName(this, "Load node graph", {}, "Node graph (*.apgraph)");
        if (f.isEmpty()) return;
        try {
            const auto d = readFile(toPath(f));
            doc_.project.graph = NodeGraph::fromText(std::string(d.begin(), d.end()));
            doc_.project.graph.ensureOutput();
            doc_.modified = true;
            refresh();
        } catch (const std::exception& e) { QMessageBox::warning(this, "Node graph", e.what()); }
    });
    bar->addWidget(new QLabel("Right-click: add node / cut input"), 1, Qt::AlignRight);
    auto* mid = new QHBoxLayout;
    root->addLayout(mid, 1);
    canvas_ = new NodeCanvas(doc_);
    canvas_->onSelect = [this](int id) { showProperties(id); };
    mid->addWidget(canvas_, 1);
    props_ = new QWidget;
    props_->setFixedWidth(180);
    new QFormLayout(props_);
    mid->addWidget(props_);
}

void NodeEditor::refresh() {
    canvas_->selected = 0;
    canvas_->previews.clear();
    showProperties(0);
    canvas_->update();
}

void NodeEditor::showProperties(int id) {
    auto* form = static_cast<QFormLayout*>(props_->layout());
    while (form->rowCount()) form->removeRow(0);
    Node* n = doc_.project.graph.find(id);
    if (!n) return;
    form->addRow(new QLabel(QString("<b>%1</b>").arg(nodeName(n->type))));
    const auto params = nodeParams(n->type);
    for (int i = 0; i < int(params.size()); ++i) {
        auto* s = new QDoubleSpinBox;
        s->setRange(-100, 100);
        s->setSingleStep(0.05);
        s->setValue(double(n->p[i]));
        QObject::connect(s, &QDoubleSpinBox::valueChanged, this, [this, id, i](double v) {
            if (Node* m = doc_.project.graph.find(id)) { m->p[i] = float(v); canvas_->changed(); }
        });
        form->addRow(qs(params[size_t(i)]), s);
    }
    if (n->type == NodeType::Image) {
        auto* b = new QPushButton("Choose image…");
        QObject::connect(b, &QPushButton::clicked, this, [this, id] {
            const QString f = QFileDialog::getOpenFileName(this, "Image", {}, "Images (*.png *.jpg *.jpeg *.bmp *.tga *.hdr)");
            if (f.isEmpty()) return;
            try {
                auto img = std::make_shared<Image8>(loadImage(toPath(f)));
                if (Node* m = doc_.project.graph.find(id)) {
                    m->image = f.toStdString();
                    doc_.project.graph.images[m->image] = img;
                    canvas_->changed();
                }
            } catch (const std::exception& e) { QMessageBox::warning(this, "Image", e.what()); }
        });
        form->addRow(b);
    }
}

} // namespace ap
