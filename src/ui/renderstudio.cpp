#include "renderstudio.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

namespace ap {

static QImage toQImage(const Image8& i) {
    return QImage(reinterpret_cast<const uchar*>(i.px.data()), i.w, i.h, i.w * 4, QImage::Format_RGBA8888).copy();
}

RenderStudio::RenderStudio(Document& doc) : doc_(doc) {
    auto* root = new QHBoxLayout(this);
    auto* panel = new QWidget;
    auto* form = new QFormLayout(panel);
    auto spin = [&](const QString& label, int lo, int hi, int v) {
        auto* s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(v);
        form->addRow(label, s);
        return s;
    };
    auto dspin = [&](const QString& label, double lo, double hi, double v) {
        auto* s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setSingleStep(0.05);
        s->setDecimals(3);
        s->setValue(v);
        form->addRow(label, s);
        return s;
    };
    auto check = [&](const QString& label, bool v) {
        auto* c = new QCheckBox(label);
        c->setChecked(v);
        form->addRow(c);
        return c;
    };
    auto* quality = new QComboBox;
    quality->addItems({"Custom", "Low-end draft", "Balanced", "High"});
    form->addRow("Quality", quality);
    size_ = new QComboBox;
    size_->addItems({"512 × 512", "1024 × 1024", "2048 × 2048", "4096 × 4096", "Custom"});
    form->addRow("Resolution", size_);
    width_ = spin("Width", 16, 8192, 512);
    height_ = spin("Height", 16, 8192, 512);
    samples_ = spin("Samples", 1, 4096, 32);
    bounces_ = spin("Light bounces", 0, 12, 3);
    exposure_ = dspin("Exposure (stops)", -8, 8, 0);
    aperture_ = dspin("DoF aperture", 0, 5, 0);
    focus_ = dspin("Focus distance (0 = auto)", 0, 100000, 0);
    bloom_ = dspin("Bloom", 0, 4, 0);
    fov_ = dspin("Field of view", 5, 120, 40);
    ortho_ = check("Orthographic camera", false);
    transparent_ = check("Transparent background", false);
    shadows_ = check("Shadows", true);
    filmic_ = check("Filmic tone mapping", true);\n    denoise_ = check("Denoise render (edge-aware)", true);
    QObject::connect(size_, &QComboBox::currentIndexChanged, this, [this](int i) {
        const int v[] = {512, 1024, 2048, 4096};
        if (i >= 0 && i < 4) { width_->setValue(v[i]); height_->setValue(v[i]); }
        width_->setEnabled(i == 4);
        height_->setEnabled(i == 4);
    });
    width_->setEnabled(false);
    height_->setEnabled(false);
    QObject::connect(quality, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i == 1) { samples_->setValue(16); bounces_->setValue(2); }
        if (i == 2) { samples_->setValue(64); bounces_->setValue(4); }
        if (i == 3) { samples_->setValue(256); bounces_->setValue(6); }
    });
    QObject::connect(fov_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        doc_.project.camera.fov = float(v);
        if (doc_.onScene) doc_.onScene();
    });
    QObject::connect(ortho_, &QCheckBox::toggled, this, [this](bool v) {
        doc_.project.camera.ortho = v;
        if (doc_.onScene) doc_.onScene();
    });
    auto* scroll = new QScrollArea;
    scroll->setWidget(panel);
    scroll->setWidgetResizable(true);
    scroll->setFixedWidth(300);
    root->addWidget(scroll);

    auto* mid = new QVBoxLayout;
    root->addLayout(mid, 1);
    preview_ = new QLabel("Press Preview or Render.\nThe camera is the one set in the 3D viewport.");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(200, 200);
    preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    mid->addWidget(preview_, 1);
    progress_ = new QProgressBar;
    mid->addWidget(progress_);
    auto* buttons = new QHBoxLayout;
    mid->addLayout(buttons);
    auto button = [&](const QString& t, std::function<void()> fn) {
        auto* b = new QPushButton(t);
        buttons->addWidget(b);
        QObject::connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    quick_ = button("Preview", [this] { start(true); });
    render_ = button("Render", [this] { start(false); });
    cancel_ = button("Cancel", [this] { stop_ = true; });
    button("Save image…", [this] { save(); });
    cancel_->setEnabled(false);
    history_ = new QListWidget;
    history_->setFixedHeight(80);
    mid->addWidget(history_);
    QObject::connect(history_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= int(results_.size())) return;
        current_ = row;
        showImage(toQImage(tonemap(results_[size_t(row)].first, results_[size_t(row)].second)));
    });
}

RenderStudio::~RenderStudio() { cancel(); }

void RenderStudio::cancel() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    running_ = false;
}

RenderSettings RenderStudio::settings() const {
    RenderSettings s;
    s.width = width_->value();
    s.height = height_->value();
    s.samples = samples_->value();
    s.bounces = bounces_->value();
    s.exposure = float(exposure_->value());
    s.aperture = float(aperture_->value());
    s.focus = float(focus_->value());
    s.bloom = float(bloom_->value());
    s.transparent = transparent_->isChecked();
    s.shadows = shadows_->isChecked();
    s.filmic = filmic_->isChecked();\n    s.denoise = denoise_->isChecked();
    return s;
}

void RenderStudio::showImage(const QImage& img) {
    preview_->setPixmap(QPixmap::fromImage(img).scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void RenderStudio::start(bool isPreview) {
    if (running_) return;
    if (thread_.joinable()) thread_.join();
    used_ = settings();
    if (isPreview) {
        const float k = 320.f / float(std::max(used_.width, used_.height));
        used_.width = std::max(16, int(used_.width * k));
        used_.height = std::max(16, int(used_.height * k));
        used_.samples = 8;
        used_.bounces = 2;
    }
    const double mb = double(used_.width) * used_.height * 60 / 1e6;
    if (mb > 500 && QMessageBox::warning(this, "Large render", QString("This render needs about %1 MB of memory. Continue?").arg(int(mb)),
                                         QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;
    std::shared_ptr<RenderScene> scene;
    try {
        scene = std::make_shared<RenderScene>();
        scene->mesh = doc_.project.mesh;
        for (const auto& s : doc_.project.sets) scene->materials.push_back(flattenMaterial(s));
        scene->camera = doc_.project.camera;
        scene->lights = doc_.project.lights;
        scene->env = doc_.project.env;
    } catch (const std::bad_alloc&) {
        QMessageBox::warning(this, "Render", "Not enough memory to prepare the scene.");
        return;
    }
    stop_ = false;
    running_ = true;
    failure_.clear();
    result_ = {};
    progress_->setRange(0, used_.samples);
    progress_->setValue(0);
    render_->setEnabled(false);
    quick_->setEnabled(false);
    cancel_->setEnabled(true);
    thread_ = std::thread([this, scene, s = used_] {
        try {
            result_ = renderScene(*scene, s, stop_, [this, s](const RenderResult& r, int done) {
                QImage img;
                if (done == 1 || (done & (done - 1)) == 0 || done % 16 == 0) img = toQImage(tonemap(r, s));
                QMetaObject::invokeMethod(this, [this, img, done] {
                    progress_->setValue(done);
                    if (!img.isNull()) showImage(img);
                }, Qt::QueuedConnection);
            });
        } catch (const std::exception& e) {
            failure_ = e.what();
        }
        QMetaObject::invokeMethod(this, [this] { finish(); }, Qt::QueuedConnection);
    });
}

void RenderStudio::finish() {
    if (thread_.joinable()) thread_.join();
    running_ = false;
    render_->setEnabled(true);
    quick_->setEnabled(true);
    cancel_->setEnabled(false);
    if (!failure_.empty()) { QMessageBox::warning(this, "Render failed", qs(failure_)); return; }
    if (!result_.samples) return;
    if (results_.size() >= 6) { // bounded history
        results_.erase(results_.begin());
        delete history_->takeItem(0);
    }
    const QString label = QString("%1×%2, %3 samples").arg(used_.width).arg(used_.height).arg(result_.samples);
    results_.push_back({std::move(result_), used_});
    history_->addItem(label);
    history_->setCurrentRow(history_->count() - 1);
}

void RenderStudio::save() {
    if (current_ < 0 || current_ >= int(results_.size())) {
        QMessageBox::information(this, "Save image", "Render an image first.");
        return;
    }
    QString f = QFileDialog::getSaveFileName(this, "Save render", "render.png",
                                             "PNG (*.png);;JPEG (*.jpg);;BMP (*.bmp);;TGA (*.tga);;Radiance HDR (*.hdr)");
    if (f.isEmpty()) return;
    try {
        const auto& [res, set] = results_[size_t(current_)];
        if (f.endsWith(".hdr", Qt::CaseInsensitive)) saveHdr(toPath(f), res.hdr);
        else saveImage(toPath(f), tonemap(res, set));
        doc_.say("Saved " + f);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, "Save image", e.what());
    }
}

} // namespace ap
