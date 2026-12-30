#include "mainwindow.h"

#include "nodeeditor.h"
#include "renderstudio.h"
#include "uveditor.h"
#include "viewport.h"

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace ap {

static QString dataDir() {
    const QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(d);
    return d;
}
QString settingsFile() { return dataDir() + "/settings.ini"; } // INI file, never the registry
static QString autosaveFile() { return dataDir() + "/autosave.apx"; }

Profile detectProfile() {
    double gb = 8;
#ifdef _WIN32
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) gb = double(m.ullTotalPhys) / (1 << 30);
#else
    gb = double(sysconf(_SC_PHYS_PAGES)) * double(sysconf(_SC_PAGE_SIZE)) / (1 << 30);
#endif
    const int forced = QSettings(settingsFile(), QSettings::IniFormat).value("profile", -1).toInt();
    if (forced >= 0 && forced <= 2) return Profile(forced);
    return gb <= 6 ? Profile::Low : gb <= 12 ? Profile::Balanced : Profile::High;
}

// ---------------------------------------------------------------- widget helpers

static QPushButton* addButton(QLayout* l, const QString& text, std::function<void()> fn) {
    auto* b = new QPushButton(text);
    l->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, fn);
    return b;
}

// `begin` runs once before an edit (used to take an undo snapshot).
static void addSlider(QFormLayout* form, const QString& label, double lo, double hi, double value, std::function<void(float)> fn,
                      std::function<void()> begin = {}) {
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    auto* s = new QSlider(Qt::Horizontal);
    s->setRange(0, 1000);
    s->setValue(int((value - lo) / (hi - lo) * 1000));
    auto* t = new QLabel(QString::number(value, 'f', 2));
    t->setMinimumWidth(36);
    h->addWidget(s);
    h->addWidget(t);
    form->addRow(label, row);
    if (begin) QObject::connect(s, &QSlider::sliderPressed, s, begin);
    QObject::connect(s, &QSlider::valueChanged, s, [=](int v) {
        if (begin && !s->isSliderDown()) begin(); // keyboard or click on the groove
        const double x = lo + (hi - lo) * v / 1000.0;
        t->setText(QString::number(x, 'f', 2));
        fn(float(x));
    });
}

static QPushButton* colorButton(glm::vec4 c, std::function<void(glm::vec4)> fn) {
    auto* b = new QPushButton;
    auto style = [b](const QColor& q) { b->setStyleSheet(QString("background:%1; min-width:48px;").arg(q.name())); };
    const Rgba r = toRgba(c);
    style(QColor(r.r, r.g, r.b));
    QObject::connect(b, &QPushButton::clicked, b, [=] {
        const QColor q = QColorDialog::getColor(QColor(r.r, r.g, r.b), b, "Colour");
        if (!q.isValid()) return;
        style(q);
        fn({float(q.redF()), float(q.greenF()), float(q.blueF()), 1});
    });
    return b;
}

static void clearLayout(QLayout* l) {
    while (l->count()) {
        QLayoutItem* i = l->takeAt(0);
        if (i->widget()) { i->widget()->hide(); i->widget()->deleteLater(); }
        if (i->layout()) clearLayout(i->layout());
        delete i;
    }
}

static QWidget* scrollable(QWidget* w) {
    auto* s = new QScrollArea;
    s->setWidget(w);
    s->setWidgetResizable(true);
    s->setFrameShape(QFrame::NoFrame);
    return s;
}

// ---------------------------------------------------------------- window

MainWindow::MainWindow() : profile_(detectProfile()) {
    resize(1380, 860);
    doc_.undoLimit = profile_ == Profile::Low ? 15 : 40;

    viewport_ = new Viewport(doc_);
    uv_ = new UvEditor(doc_);
    nodes_ = new NodeEditor(doc_);
    studio_ = new RenderStudio(doc_);
    auto* central = new QSplitter;
    central->addWidget(viewport_);
    central->addWidget(uv_);
    central->addWidget(nodes_);
    central->addWidget(studio_);
    setCentralWidget(central);

    buildDocks();
    buildActions();

    doc_.onMessage = [this](const QString& m) { statusBar()->showMessage(m, 8000); };
    doc_.onProject = [this] { refreshProject(); };
    doc_.onLayers = [this] { refreshLayers(); updateTitle(); };
    doc_.onPixels = [this](int set, Rect r, uint32_t c) {
        viewport_->pixelsChanged(set, r, c);
        if (uv_->isVisible()) uv_->refresh();
    };
    doc_.onScene = [this] { viewport_->sceneChanged(); };
    viewport_->onReady = [this] {
        statusBar()->showMessage(viewport_->ready() ? "GPU: " + viewport_->rendererName() : viewport_->error());
    };

    const char* names[] = {"Low-End", "Balanced", "High Quality"};
    statusBar()->addPermanentWidget(new QLabel(QString("Profile: %1").arg(names[int(profile_)])));

    doc_.reset(Project::create(makeCube(), defaultTextureSize()));
    setWorkspace(0);
    defaultState_ = saveState();
    QSettings s(settingsFile(), QSettings::IniFormat);
    restoreGeometry(s.value("geometry").toByteArray());
    restoreState(s.value("state").toByteArray());

    QObject::connect(&autosave_, &QTimer::timeout, this, [this] { autosave(); });
    autosave_.start(3 * 60 * 1000);
}

MainWindow::~MainWindow() {
    studio_->cancel();
    doc_.onLayers = {};
    doc_.onPixels = {};
    // Delete widgets while the members their callbacks use are still alive.
    refreshing_ = true;
    for (auto& [name, d] : docks_) delete d;
    delete takeCentralWidget();
}

int MainWindow::defaultTextureSize() const { return profile_ == Profile::High ? 2048 : profile_ == Profile::Balanced ? 1024 : 512; }

bool MainWindow::fail(const QString& what, const std::exception& e) {
    qWarning("%s: %s", qPrintable(what), e.what());
    QMessageBox::warning(this, what, QString::fromUtf8(e.what()));
    return false;
}

void MainWindow::updateTitle() {
    const QString name = doc_.file.empty() ? "Untitled" : QFileInfo(fromPath(doc_.file)).fileName();
    setWindowTitle(QString("%1%2 — AetherPaint3D").arg(name, doc_.modified ? " *" : ""));
}

QDockWidget* MainWindow::dock(const QString& title, QWidget* w, Qt::DockWidgetArea area) {
    auto* d = new QDockWidget(title, this);
    d->setObjectName(title);
    d->setWidget(w);
    addDockWidget(area, d);
    docks_[title] = d;
    return d;
}

void MainWindow::buildDocks() {
    // Scene and texture sets
    scene_ = new QTreeWidget;
    scene_->setHeaderHidden(true);
    dock("Scene", scene_, Qt::LeftDockWidgetArea);
    QObject::connect(scene_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* i) {
        if (!i || refreshing_) return;
        const int part = i->data(0, Qt::UserRole).toInt();
        viewport_->highlightPart = part;
        if (part >= 0 && size_t(part) < doc_.project.mesh.parts.size()) {
            const auto& p = doc_.project.mesh.parts[size_t(part)];
            if (p.triCount) sets_->setCurrentRow(int(doc_.project.mesh.triMat[p.firstTri]));
        }
        viewport_->update();
    });

    auto* setBox = new QWidget;
    auto* sv = new QVBoxLayout(setBox);
    sets_ = new QListWidget;
    sv->addWidget(sets_);
    setSize_ = new QComboBox;
    for (int n : {256, 512, 1024, 2048, 4096}) setSize_->addItem(QString("%1 px").arg(n), n);
    sv->addWidget(setSize_);
    dock("Texture Sets", setBox, Qt::LeftDockWidgetArea);
    QObject::connect(sets_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (refreshing_ || row < 0 || row >= int(doc_.project.sets.size())) return;
        doc_.set = row;
        doc_.selectTop();
        setSize_->setCurrentIndex(setSize_->findData(doc_.textures().size));
        refreshLayers();
        uv_->rebuild();
    });
    QObject::connect(setSize_, &QComboBox::activated, this, [this] {
        const int n = setSize_->currentData().toInt();
        if (n == doc_.textures().size) return;
        const double mb = double(n) * n * 4 * 16 / 1e6;
        if ((n >= 4096 || (n >= 2048 && profile_ == Profile::Low)) &&
            QMessageBox::warning(this, "Large textures", QString("%1 px textures can use %2 MB or more. Continue?").arg(n).arg(int(mb)),
                                 QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
            setSize_->setCurrentIndex(setSize_->findData(doc_.textures().size));
            return;
        }
        try {
            doc_.textures().resize(n);
            doc_.clearHistory();
            viewport_->meshChanged();
            doc_.layersChanged();
        } catch (const std::bad_alloc&) {
            QMessageBox::warning(this, "Texture size", "Not enough memory for this size.");
        }
    });

    // Assets: selectable smart materials with an explicit Apply action.
    auto* assets = new QWidget;
    auto* av = new QVBoxLayout(assets);
    av->addWidget(new QLabel("Smart materials"));
    auto* mats = new QListWidget;
    mats->setSelectionMode(QAbstractItemView::SingleSelection);
    for (const auto& n : smartMaterialNames()) mats->addItem(qs(n));
    mats->setCurrentRow(0);
    av->addWidget(mats, 1);
    auto applySelectedMaterial = [this, mats] {
        auto* item = mats->currentItem();
        if (!item) {
            doc_.say("Select a smart material first.");
            return;
        }
        if (!doc_.project.mesh.hasUV) {
            QMessageBox::information(this, "Smart material", "This model has no UV coordinates. Smart materials need a UV-mapped model.");
            return;
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        bool checkpointed = false;
        try {
            doc_.checkpoint();
            checkpointed = true;
            applySmartMaterial(doc_.textures(), doc_.project.mesh, uint32_t(doc_.set), item->text().toStdString());
            doc_.selectTop();
            doc_.layersChanged();
            doc_.say("Applied " + item->text() + ".");
        } catch (const std::exception& e) {
            if (checkpointed) doc_.undo();
            fail("Smart material", e);
        }
        QApplication::restoreOverrideCursor();
    };
    addButton(av, "Apply selected material", applySelectedMaterial);
    QObject::connect(mats, &QListWidget::itemDoubleClicked, this, [applySelectedMaterial](QListWidgetItem*) {
        applySelectedMaterial();
    });
    addButton(av, "Save my material…", [this] {
        const QString f = QFileDialog::getSaveFileName(this, "Save material", "material.apmat", "Material (*.apmat)");
        if (f.isEmpty()) return;
        try { saveMaterial(doc_.textures(), toPath(f)); } catch (const std::exception& e) { fail("Save material", e); }
    });
    addButton(av, "Load material…", [this] {
        const QString f = QFileDialog::getOpenFileName(this, "Load material", {}, "Material (*.apmat)");
        if (f.isEmpty()) return;
        try {
            doc_.checkpoint();
            loadMaterial(doc_.textures(), toPath(f));
            doc_.selectTop();
            doc_.layersChanged();
        } catch (const std::exception& e) { fail("Load material", e); }
    });
    dock("Assets", assets, Qt::LeftDockWidgetArea);

    // Layers
    auto* lw = new QWidget;
    auto* lv = new QVBoxLayout(lw);
    auto* grid = new QGridLayout;
    lv->addLayout(grid);
    int cell = 0;
    auto tool = [&](const QString& text, std::function<void()> fn) {
        auto* b = new QPushButton(text);
        grid->addWidget(b, cell / 4, cell % 4);
        ++cell;
        QObject::connect(b, &QPushButton::clicked, this, fn);
    };
    auto addLayer = [this](LayerType t, const char* base) {
        doc_.checkpoint();
        TextureSet& s = doc_.textures();
        const Layer* cur = s.find(doc_.layer);
        const uint64_t parent = cur && cur->type == LayerType::Group ? cur->id : 0;
        doc_.layer = s.add(t, std::string(base) + " " + std::to_string(s.nextId), parent).id;
        doc_.layersChanged();
    };
    tool("+Paint", [=] { addLayer(LayerType::Paint, "Paint"); });
    tool("+Fill", [=] { addLayer(LayerType::Fill, "Fill"); });
    tool("+Group", [=] { addLayer(LayerType::Group, "Group"); });
    tool("+Image", [this] {
        const QString f = QFileDialog::getOpenFileName(this, "Image layer (base colour)", {}, "Images (*.png *.jpg *.jpeg *.bmp *.tga)");
        if (f.isEmpty()) return;
        try {
            const Image8 img = resizeImage(loadImage(toPath(f)), doc_.textures().size, doc_.textures().size);
            doc_.checkpoint();
            Layer& l = doc_.textures().add(LayerType::Image, QFileInfo(f).baseName().toStdString());
            for (int y = 0; y < img.h; ++y)
                for (int x = 0; x < img.w; ++x) l.px[BaseColor].set(x, y, img.at(x, y));
            doc_.layer = l.id;
            doc_.layersChanged();
        } catch (const std::exception& e) { fail("Image layer", e); }
    });
    auto edit = [this](std::function<bool(TextureSet&)> fn) {
        doc_.checkpoint();
        if (fn(doc_.textures())) doc_.layersChanged();
        else doc_.undo();
    };
    tool("Copy", [=, this] { edit([this](TextureSet& s) { const auto n = s.duplicate(doc_.layer); if (n) doc_.layer = n; return n != 0; }); });
    tool("Delete", [=, this] { edit([this](TextureSet& s) { const bool ok = !s.isLocked(doc_.layer) && s.remove(doc_.layer); if (ok) doc_.selectTop(); return ok; }); });
    tool("Up", [=, this] { edit([this](TextureSet& s) { return s.move(doc_.layer, 1); }); });
    tool("Down", [=, this] { edit([this](TextureSet& s) { return s.move(doc_.layer, -1); }); });
    tool("Into grp", [=, this] { edit([this](TextureSet& s) { return s.intoGroup(doc_.layer); }); });
    tool("Out grp", [=, this] { edit([this](TextureSet& s) { return s.outOfGroup(doc_.layer); }); });

    layers_ = new QTreeWidget;
    layers_->setHeaderHidden(true);
    layers_->setMinimumHeight(150);
    lv->addWidget(layers_, 1);
    QObject::connect(layers_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* i) {
        if (!i || refreshing_) return;
        doc_.layer = i->data(0, Qt::UserRole).toULongLong();
        doc_.paintMask = false;
        refreshLayerProps();
    });
    QObject::connect(layers_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* i) {
        if (refreshing_) return;
        const uint64_t id = i->data(0, Qt::UserRole).toULongLong();
        const Layer* l = doc_.textures().find(id);
        if (!l) return;
        const bool visible = i->checkState(0) == Qt::Checked;
        const std::string name = i->text(0).toStdString();
        if (visible == l->visible && name == l->name) return;
        doc_.checkpoint();
        Layer* m = doc_.textures().find(id);
        m->visible = visible;
        if (!name.empty()) m->name = name;
        // Rebuilding the tree inside its own signal is unsafe, so defer.
        QTimer::singleShot(0, this, [this] { doc_.layersChanged(); });
    });
    layerProps_ = new QWidget;
    new QVBoxLayout(layerProps_);
    auto* propsScroll = scrollable(layerProps_);
    propsScroll->setMinimumHeight(200);
    lv->addWidget(propsScroll, 1);
    dock("Layers", lw, Qt::RightDockWidgetArea);

    brushProps_ = new QWidget;
    new QVBoxLayout(brushProps_);
    dock("Brush", scrollable(brushProps_), Qt::RightDockWidgetArea);

    lightProps_ = new QWidget;
    new QVBoxLayout(lightProps_);
    dock("Lighting", scrollable(lightProps_), Qt::RightDockWidgetArea);
    tabifyDockWidget(docks_["Brush"], docks_["Lighting"]);
    docks_["Brush"]->raise();

    // Export
    exportPanel_ = new QWidget;
    auto* form = new QFormLayout(exportPanel_);
    auto* format = new QComboBox;
    format->addItems({"png", "tga", "jpg", "bmp", "hdr"});
    auto* res = new QComboBox;
    res->addItem("Texture set size", 0);
    for (int n : {256, 512, 1024, 2048, 4096}) res->addItem(QString::number(n), n);
    auto* pattern = new QLineEdit("{set}_{channel}");
    auto* orm = new QCheckBox("Also pack ORM (AO, Roughness, Metallic)");
    form->addRow("Format", format);
    form->addRow("Size", res);
    form->addRow("Naming", pattern);
    std::vector<QCheckBox*> boxes;
    for (int c = 0; c < ChannelCount; ++c) {
        auto* b = new QCheckBox(channelName(c));
        b->setChecked(true);
        boxes.push_back(b);
        form->addRow(b);
    }
    form->addRow(orm);
    form->addRow(new QLabel("8 bit per channel. Base colour and emissive\nare sRGB; the other maps are linear."));
    auto* go = new QPushButton("Export textures…");
    form->addRow(go);
    QObject::connect(go, &QPushButton::clicked, this, [=, this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Export to folder");
        if (dir.isEmpty()) return;
        ExportOptions o;
        o.directory = toPath(dir);
        o.format = format->currentText().toStdString();
        o.size = res->currentData().toInt();
        o.pattern = pattern->text().toStdString();
        o.packOrm = orm->isChecked();
        o.channels = 0;
        for (int c = 0; c < ChannelCount; ++c)
            if (boxes[size_t(c)]->isChecked()) o.channels |= 1u << c;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        try {
            const auto files = exportTextures(doc_.project.sets, o);
            QApplication::restoreOverrideCursor();
            QMessageBox::information(this, "Export", QString("Wrote %1 files to %2").arg(files.size()).arg(dir));
        } catch (const std::exception& e) {
            QApplication::restoreOverrideCursor();
            fail("Export", e);
        }
    });
    dock("Export", scrollable(exportPanel_), Qt::RightDockWidgetArea);
}

void MainWindow::setWorkspace(int w) {
    // 0 painting, 1 material, 2 UV, 3 rendering, 4 export
    if (w >= 0 && w < int(workspaces_.size())) workspaces_[size_t(w)]->setChecked(true);
    viewport_->setVisible(true);
    uv_->setVisible(w == 2);
    nodes_->setVisible(w == 1);
    studio_->setVisible(w == 3);
    const std::map<QString, std::array<bool, 5>> show = {
        {"Scene", {true, true, true, false, true}},   {"Texture Sets", {true, true, true, false, true}},
        {"Assets", {true, true, false, false, false}}, {"Layers", {true, true, true, false, false}},
        {"Brush", {true, false, false, false, false}}, {"Lighting", {true, true, false, true, false}},
        {"Export", {false, false, false, false, true}}};
    for (const auto& [name, v] : show) docks_[name]->setVisible(v[size_t(w)]);
    if (w == 2) uv_->rebuild();
    if (w == 1) nodes_->refresh();
    const QList<int> sizes = w == 3 ? QList<int>{400, 0, 0, 900} : QList<int>{600, 600, 600, 0};
    static_cast<QSplitter*>(centralWidget())->setSizes(sizes);
}

void MainWindow::buildActions() {
    auto* file = menuBar()->addMenu("&File");
    auto* edit = menuBar()->addMenu("&Edit");
    auto* view = menuBar()->addMenu("&View");
    auto* help = menuBar()->addMenu("&Help");
    auto act = [this](QMenu* m, const QString& text, const QKeySequence& key, std::function<void()> fn) {
        QAction* a = m->addAction(text);
        a->setShortcut(key);
        QObject::connect(a, &QAction::triggered, this, fn);
        return a;
    };
    act(file, "New project…", QKeySequence::New, [this] { newProject(); });
    act(file, "Open project…", QKeySequence::Open, [this] {
        const QString f = QFileDialog::getOpenFileName(this, "Open project", {}, "AetherPaint3D project (*.apx)");
        if (!f.isEmpty()) openFile(f);
    });
    recent_ = file->addMenu("Recent projects");
    QObject::connect(recent_, &QMenu::aboutToShow, this, [this] {
        recent_->clear();
        for (const QString& f : QSettings(settingsFile(), QSettings::IniFormat).value("recent").toStringList())
            QObject::connect(recent_->addAction(f), &QAction::triggered, this, [this, f] { openFile(f); });
    });
    act(file, "Save", QKeySequence::Save, [this] { save(false); });
    act(file, "Save as…", QKeySequence("Ctrl+Shift+S"), [this] { save(true); });
    file->addSeparator();
    act(file, "Import model…", QKeySequence("Ctrl+I"), [this] { importModelDialog(); });
    act(file, "Export model…", {}, [this] { exportModelDialog(); });
    act(file, "Project notes…", {}, [this] {
        bool ok = false;
        const QString t = QInputDialog::getMultiLineText(this, "Project notes", "Notes", qs(doc_.project.notes), &ok);
        if (ok) { doc_.project.notes = t.toStdString(); doc_.modified = true; updateTitle(); }
    });
    file->addSeparator();
    act(file, "Exit", QKeySequence::Quit, [this] { close(); });

    QAction* undo = act(edit, "Undo", QKeySequence::Undo, [this] { if (!doc_.undo()) doc_.say("Nothing to undo."); });
    QAction* redo = act(edit, "Redo", QKeySequence::Redo, [this] { if (!doc_.redo()) doc_.say("Nothing to redo."); });
    act(edit, "Smaller brush", QKeySequence("["), [this] { doc_.brush.radius *= 0.85f; refreshBrush(); viewport_->update(); });
    act(edit, "Larger brush", QKeySequence("]"), [this] { doc_.brush.radius *= 1.18f; refreshBrush(); viewport_->update(); });

    act(view, "Focus model / selection", QKeySequence("F"), [this] { viewport_->focusPart(viewport_->highlightPart); });
    act(view, "Reset camera", QKeySequence("Home"), [this] { viewport_->resetCamera(); });
    act(view, "Toggle orthographic", QKeySequence("O"), [this] { doc_.project.camera.ortho = !doc_.project.camera.ortho; viewport_->update(); });
    auto toggle = [&](const QString& text, const QKeySequence& key, bool on, std::function<void(bool)> fn) {
        QAction* a = view->addAction(text);
        a->setCheckable(true);
        a->setChecked(on);
        a->setShortcut(key);
        QObject::connect(a, &QAction::toggled, this, fn);
    };
    toggle("Wireframe", QKeySequence("W"), false, [this](bool v) { viewport_->wireframe = v; viewport_->update(); });
    toggle("Grid and axes", QKeySequence("Ctrl+G"), true, [this](bool v) { viewport_->grid = v; viewport_->update(); });
    toggle("Show UV overlaps", {}, false, [this](bool v) { uv_->showOverlaps = v; uv_->update(); });
    act(view, "Viewport background…", {}, [this] {
        const QColor c = QColorDialog::getColor(viewport_->background, this);
        if (c.isValid()) { viewport_->background = c; doc_.project.env.visible = false; refreshLights(); viewport_->update(); }
    });
    act(view, "Export UV layout…", {}, [this] { uv_->exportLayout(); });
    auto* prof = view->addMenu("Performance profile (applies on restart)");
    const std::pair<const char*, int> profiles[] = {{"Automatic", -1}, {"Low-End", 0}, {"Balanced", 1}, {"High Quality", 2}};
    for (const auto& [name, value] : profiles)
        act(prof, name, {}, [v = value] { QSettings(settingsFile(), QSettings::IniFormat).setValue("profile", v); });
    view->addSeparator();
    for (auto& [name, d] : docks_) view->addAction(d->toggleViewAction());
    act(view, "Restore default panel layout", {}, [this] { restoreState(defaultState_); setWorkspace(0); });

    act(help, "Controls", QKeySequence::HelpContents, [this] {
        QMessageBox::information(this, "Controls",
            "Left drag: paint\nRight drag, Alt+drag or Space+drag: orbit\nMiddle drag or Shift+right drag: pan\n"
            "Wheel / two-finger scroll: zoom\nCtrl+click with the Clone brush: set source\n[ and ]: brush size\n"
            "F: focus, Home: reset camera, O: orthographic, W: wireframe, Ctrl+G: grid, G then drag: move, X/Y/Z: constrain move");
    });
    act(help, "About", {}, [this] {
        QMessageBox::about(this, "AetherPaint3D", "AetherPaint3D 0.1.0\nNative C++20 texture painting.\nBuilt with Qt (LGPLv3), Assimp, GLM and stb.");
    });

    auto* bar = addToolBar("Main");
    bar->setObjectName("MainToolbar");
    bar->setMovable(false);
    bar->addAction(undo);
    bar->addAction(redo);
    bar->addSeparator();
    auto* group = new QActionGroup(this);
    int i = 0;
    for (const char* n : {"Painting", "Material", "UV Editing", "Rendering", "Export"}) {
        QAction* a = bar->addAction(n);
        a->setCheckable(true);
        a->setChecked(i == 0);
        a->setToolTip(QString("%1 workspace (Ctrl+%2)").arg(n).arg(i + 1));
        a->setShortcut(QKeySequence(QString("Ctrl+%1").arg(i + 1)));
        group->addAction(a);
        workspaces_.push_back(a);
        QObject::connect(a, &QAction::triggered, this, [this, i] { setWorkspace(i); });
        ++i;
    }
    bar->addSeparator();
    bar->addWidget(new QLabel(" View "));
    auto* mode = new QComboBox;
    mode->addItems({"Material", "Solid"});
    for (int c = 0; c < ChannelCount; ++c) mode->addItem(channelName(c));
    bar->addWidget(mode);
    QObject::connect(mode, &QComboBox::currentIndexChanged, this, [this](int m) {
        viewport_->view = m;
        uv_->channel = m >= 2 ? m - 2 : BaseColor;
        viewport_->update();
        uv_->refresh();
    });
}

// ---------------------------------------------------------------- refresh

void MainWindow::refreshProject() {
    refreshing_ = true;
    scene_->clear();
    auto* root = new QTreeWidgetItem(scene_, {"Model"});
    root->setData(0, Qt::UserRole, -1);
    for (size_t i = 0; i < doc_.project.mesh.parts.size(); ++i)
        (new QTreeWidgetItem(root, {qs(doc_.project.mesh.parts[i].name)}))->setData(0, Qt::UserRole, int(i));
    root->setExpanded(true);
    sets_->clear();
    for (const auto& s : doc_.project.sets) sets_->addItem(qs(s.name));
    sets_->setCurrentRow(doc_.set);
    setSize_->setCurrentIndex(setSize_->findData(doc_.textures().size));
    refreshing_ = false;
    light_ = 0;
    viewport_->highlightPart = -1;
    viewport_->meshChanged();
    viewport_->sceneChanged();
    refreshLayers();
    refreshBrush();
    refreshLights();
    uv_->rebuild();
    nodes_->refresh();
    updateTitle();
}

void MainWindow::refreshLayers() {
    refreshing_ = true;
    layers_->clear();
    auto fill = [&](auto&& self, const std::vector<Layer>& list, QTreeWidgetItem* parent) -> void {
        for (auto it = list.rbegin(); it != list.rend(); ++it) { // top layer first
            auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(layers_);
            item->setText(0, qs(it->name));
            item->setData(0, Qt::UserRole, qulonglong(it->id));
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
            item->setCheckState(0, it->visible ? Qt::Checked : Qt::Unchecked);
            const char* kind[] = {"Paint", "Fill", "Group", "Image"};
            item->setToolTip(0, QString("%1 layer%2%3").arg(kind[int(it->type)], it->hasMask ? ", masked" : "", it->locked ? ", locked" : ""));
            if (it->id == doc_.layer) layers_->setCurrentItem(item);
            self(self, it->children, item);
        }
    };
    fill(fill, doc_.textures().layers, nullptr);
    layers_->expandAll();
    sets_->setCurrentRow(doc_.set); // undo may return to another texture set
    refreshing_ = false;
    refreshLayerProps();
}

void MainWindow::refreshLayerProps() {
    auto* v = static_cast<QVBoxLayout*>(layerProps_->layout());
    clearLayout(v);
    Layer* l = doc_.textures().find(doc_.layer);
    if (!l) return;
    const uint64_t id = l->id;
    // Property edits share one helper: snapshot, modify, redraw.
    auto change = [this, id](std::function<void(Layer&)> fn, bool undoable = true) {
        if (undoable) doc_.checkpoint();
        if (Layer* m = doc_.textures().find(id)) fn(*m);
        doc_.modified = true;
        doc_.pixelsChanged({0, 0, doc_.textures().size, doc_.textures().size});
    };
    auto* form = new QFormLayout;
    v->addLayout(form);
    auto* blend = new QComboBox;
    for (int b = 0; b < int(Blend::Count); ++b) blend->addItem(blendName(Blend(b)));
    blend->setCurrentIndex(int(l->blend));
    form->addRow("Blend", blend);
    QObject::connect(blend, &QComboBox::activated, blend, [change](int i) { change([i](Layer& x) { x.blend = Blend(i); }); });
    addSlider(form, "Opacity", 0, 1, l->opacity, [change](float o) { change([o](Layer& x) { x.opacity = o; }, false); }, [this] { doc_.checkpoint(); });
    auto* locked = new QCheckBox("Locked");
    locked->setChecked(l->locked);
    form->addRow(locked);
    QObject::connect(locked, &QCheckBox::toggled, locked, [change](bool on) { change([on](Layer& x) { x.locked = on; }); });

    auto* mask = new QHBoxLayout;
    v->addLayout(mask);
    auto later = [this] { QTimer::singleShot(0, this, [this] { doc_.layersChanged(); }); };
    if (!l->hasMask) {
        addButton(mask, "White mask", [=, this] { doc_.checkpoint(); doc_.textures().addMask(id, true); doc_.paintMask = true; later(); });
        addButton(mask, "Black mask", [=, this] { doc_.checkpoint(); doc_.textures().addMask(id, false); doc_.paintMask = true; later(); });
    } else {
        addButton(mask, "Invert", [=] { change([](Layer& x) { x.maskInvert = !x.maskInvert; }); });
        addButton(mask, "Remove mask", [=, this] { change([](Layer& x) { x.hasMask = false; x.mask.clear(); }); doc_.paintMask = false; later(); });
        auto* pm = new QCheckBox("Paint on mask (white reveals, black hides)");
        const bool forced = l->type == LayerType::Fill || l->type == LayerType::Group;
        pm->setChecked(doc_.paintMask || forced);
        pm->setEnabled(!forced);
        v->addWidget(pm);
        QObject::connect(pm, &QCheckBox::toggled, pm, [this](bool on) { doc_.paintMask = on; });
        auto* mf = new QFormLayout;
        v->addLayout(mf);
        addSlider(mf, "Mask opacity", 0, 1, l->maskOpacity, [change](float o) { change([o](Layer& x) { x.maskOpacity = o; }, false); }, [this] { doc_.checkpoint(); });
    }
    if (l->type == LayerType::Group) return;
    v->addWidget(new QLabel(l->type == LayerType::Fill ? "Fill channels" : "Active channels"));
    auto* grid = new QGridLayout;
    v->addLayout(grid);
    for (int c = 0; c < ChannelCount; ++c) {
        auto* on = new QCheckBox(channelName(c));
        on->setChecked(l->channels & (1u << c));
        grid->addWidget(on, c, 0);
        QObject::connect(on, &QCheckBox::toggled, on, [change, c](bool b) {
            change([c, b](Layer& x) { x.channels = b ? x.channels | (1u << c) : x.channels & ~(1u << c); });
        });
        if (l->type == LayerType::Fill)
            grid->addWidget(colorButton(toVec(l->fill[c]), [change, c](glm::vec4 col) {
                change([c, col](Layer& x) { x.fill[c] = toRgba(col); });
            }), c, 1);
    }
}

void MainWindow::refreshBrush() {
    auto* v = static_cast<QVBoxLayout*>(brushProps_->layout());
    clearLayout(v);
    Brush& b = doc_.brush;
    auto* pick = new QComboBox;
    for (int k = 0; k < int(BrushKind::Count); ++k)
        pick->addItem(QString("%1 — %2").arg(brushCategory(BrushKind(k)), brushName(BrushKind(k))), k);
    pick->setCurrentIndex(int(b.kind));
    v->addWidget(pick);
    QObject::connect(pick, &QComboBox::activated, this, [this](int k) {
        const glm::vec4 colour = doc_.brush.value[BaseColor];
        doc_.brush = brushPreset(BrushKind(k));
        if (doc_.brush.channels == (1u << BaseColor)) doc_.brush.value[BaseColor] = colour;
        QTimer::singleShot(0, this, [this] { refreshBrush(); });
    });
    auto* form = new QFormLayout;
    v->addLayout(form);
    glm::vec3 lo, hi;
    doc_.project.mesh.bounds(lo, hi);
    const float diag = std::max(glm::length(hi - lo), 0.01f);
    addSlider(form, "Size", diag * 0.002, diag * 0.25, b.radius, [this](float x) { doc_.brush.radius = x; viewport_->update(); });
    auto slider = [&](const char* n, double a, double z, float Brush::*m) {
        addSlider(form, n, a, z, double(b.*m), [this, m](float x) { doc_.brush.*m = x; });
    };
    slider("Opacity", 0.01, 1, &Brush::opacity);
    slider("Flow", 0.01, 1, &Brush::flow);
    slider("Hardness", 0, 1, &Brush::hardness);
    slider("Spacing", 0.02, 3, &Brush::spacing);
    slider("Rotation", 0, 360, &Brush::rotation);
    slider("Jitter", 0, 1, &Brush::jitter);
    slider("Scatter", 0, 3, &Brush::scatter);
    slider("Strength", 0, 1, &Brush::strength);
    slider("Texture scale", 0.5, 20, &Brush::texScale);
    auto flag = [&](const char* n, bool Brush::*m) {
        auto* c = new QCheckBox(n);
        c->setChecked(b.*m);
        v->addWidget(c);
        QObject::connect(c, &QCheckBox::toggled, c, [this, m](bool on) { doc_.brush.*m = on; });
    };
    flag("Pen pressure controls size", &Brush::pressureSize);
    flag("Pen pressure controls flow", &Brush::pressureOpacity);
    flag("Height brush lowers", &Brush::subtract);
    v->addWidget(new QLabel("Material painted by the brush"));
    auto* grid = new QGridLayout;
    v->addLayout(grid);
    for (int c = 0; c < ChannelCount; ++c) {
        auto* on = new QCheckBox(channelName(c));
        on->setChecked(b.channels & (1u << c));
        grid->addWidget(on, c, 0);
        QObject::connect(on, &QCheckBox::toggled, on, [this, c](bool x) {
            doc_.brush.channels = x ? doc_.brush.channels | (1u << c) : doc_.brush.channels & ~(1u << c);
        });
        grid->addWidget(colorButton(b.value[c], [this, c](glm::vec4 col) { doc_.brush.value[c] = col; }), c, 1);
    }
    auto importImage = [this](std::shared_ptr<Image8> Brush::*m, const QString& title) {
        const QString f = QFileDialog::getOpenFileName(this, title, {}, "Images (*.png *.jpg *.jpeg *.bmp *.tga)");
        if (f.isEmpty()) return;
        try { doc_.brush.*m = std::make_shared<Image8>(loadImage(toPath(f))); doc_.say(title + " loaded."); }
        catch (const std::exception& e) { fail(title, e); }
    };
    addButton(v, "Alpha mask (tip shape)…", [importImage] { importImage(&Brush::alpha, "Alpha mask"); });
    addButton(v, "Texture for Texture brush…", [importImage] { importImage(&Brush::texture, "Brush texture"); });
    addButton(v, "Clear alpha and texture", [this] { doc_.brush.alpha.reset(); doc_.brush.texture.reset(); });
    addButton(v, "Save brush preset…", [this] {
        const QString f = QFileDialog::getSaveFileName(this, "Save brush", "brush.apbrush", "Brush (*.apbrush)");
        if (f.isEmpty()) return;
        try {
            const std::string t = brushToText(doc_.brush);
            writeFileAtomic(toPath(f), t.data(), t.size());
        } catch (const std::exception& e) { fail("Save brush", e); }
    });
    addButton(v, "Load brush preset…", [this] {
        const QString f = QFileDialog::getOpenFileName(this, "Load brush", {}, "Brush (*.apbrush)");
        if (f.isEmpty()) return;
        try {
            const auto d = readFile(toPath(f));
            doc_.brush = brushFromText(std::string(d.begin(), d.end()));
            QTimer::singleShot(0, this, [this] { refreshBrush(); });
        } catch (const std::exception& e) { fail("Load brush", e); }
    });
    v->addStretch();
}

void MainWindow::refreshLights() {
    auto* v = static_cast<QVBoxLayout*>(lightProps_->layout());
    clearLayout(v);
    Environment& env = doc_.project.env;
    auto changed = [this] { doc_.modified = true; viewport_->update(); };
    auto reload = [this] {
        try { doc_.project.env.load(); }
        catch (const std::exception& e) { doc_.project.env.hdrPath.clear(); doc_.project.env.load(); fail("HDRI", e); }
        doc_.modified = true;
        viewport_->sceneChanged();
    };
    auto rebuild = [this] { QTimer::singleShot(0, this, [this] { refreshLights(); }); };
    auto* envBox = new QComboBox;
    for (const auto& n : environmentPresetNames()) envBox->addItem(qs(n));
    if (!env.hdrPath.empty()) envBox->addItem(QFileInfo(qs(env.hdrPath)).fileName());
    envBox->setCurrentIndex(env.hdrPath.empty() ? env.preset : envBox->count() - 1);
    v->addWidget(new QLabel("Environment"));
    v->addWidget(envBox);
    QObject::connect(envBox, &QComboBox::activated, this, [=, this](int i) {
        if (i >= int(environmentPresetNames().size())) return;
        doc_.project.env.preset = i;
        doc_.project.env.hdrPath.clear();
        reload();
        rebuild();
    });
    addButton(v, "Import HDRI…", [=, this] {
        const QString f = QFileDialog::getOpenFileName(this, "HDRI (equirectangular)", {}, "Environment (*.exr *.hdr *.png *.jpg)");
        if (f.isEmpty()) return;
        doc_.project.env.hdrPath = f.toStdString();
        reload();
        rebuild();
    });
    auto* form = new QFormLayout;
    v->addLayout(form);
    addSlider(form, "Rotation", 0, 360, env.rotation, [this, changed](float x) { doc_.project.env.rotation = x; changed(); });
    addSlider(form, "Intensity", 0, 4, env.intensity, [this, changed](float x) { doc_.project.env.intensity = x; changed(); });
    addSlider(form, "View exposure", -4, 4, viewport_->exposure, [this](float x) { viewport_->exposure = x; viewport_->update(); });
    auto* vis = new QCheckBox("Show environment as background");
    vis->setChecked(env.visible);
    form->addRow(vis);
    QObject::connect(vis, &QCheckBox::toggled, vis, [this, changed](bool b) { doc_.project.env.visible = b; changed(); });

    auto& lights = doc_.project.lights;
    v->addWidget(new QLabel("Lights"));
    auto* list = new QComboBox;
    const char* types[] = {"Directional", "Point", "Spot"};
    for (size_t i = 0; i < lights.size(); ++i) list->addItem(QString("%1: %2").arg(i + 1).arg(types[std::clamp(int(lights[i].type), 0, 2)]));
    light_ = std::clamp(light_, 0, std::max(0, int(lights.size()) - 1));
    list->setCurrentIndex(light_);
    v->addWidget(list);
    QObject::connect(list, &QComboBox::activated, this, [this, rebuild](int i) { light_ = i; rebuild(); });
    addButton(v, "Add light", [this, changed, rebuild] {
        if (doc_.project.lights.size() >= 8) return;
        doc_.project.lights.push_back({});
        light_ = int(doc_.project.lights.size()) - 1;
        changed();
        rebuild();
    });
    if (lights.empty()) { v->addStretch(); return; }
    addButton(v, "Remove light", [this, changed, rebuild] {
        if (light_ < int(doc_.project.lights.size())) doc_.project.lights.erase(doc_.project.lights.begin() + light_);
        changed();
        rebuild();
    });
    auto edit = [this, changed](std::function<void(Light&)> fn) {
        if (light_ >= int(doc_.project.lights.size())) return;
        fn(doc_.project.lights[size_t(light_)]);
        changed();
    };
    const Light& l = lights[size_t(light_)];
    auto* lf = new QFormLayout;
    v->addLayout(lf);
    auto* type = new QComboBox;
    for (const char* t : types) type->addItem(t);
    type->setCurrentIndex(int(l.type));
    lf->addRow("Type", type);
    QObject::connect(type, &QComboBox::activated, this, [edit, rebuild](int i) { edit([i](Light& x) { x.type = LightType(i); }); rebuild(); });
    lf->addRow("Colour", colorButton(glm::vec4(l.color, 1), [edit](glm::vec4 c) { edit([c](Light& x) { x.color = glm::vec3(c); }); }));
    addSlider(lf, "Intensity", 0, 20, l.intensity, [edit](float f) { edit([f](Light& x) { x.intensity = f; }); });
    addSlider(lf, "Spot angle", 1, 89, l.angle, [edit](float f) { edit([f](Light& x) { x.angle = f; }); });
    const char* axes[] = {"X", "Y", "Z"};
    for (int a = 0; a < 3; ++a) addSlider(lf, axes[a], -10, 10, l.pos[a], [edit, a](float f) { edit([a, f](Light& x) { x.pos[a] = f; }); });
    v->addStretch();
}

// ---------------------------------------------------------------- files

bool MainWindow::confirmDiscard() {
    if (!doc_.modified) return true;
    const auto r = QMessageBox::question(this, "Unsaved changes", "Save changes to the current project?",
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Save) return save(false);
    return r == QMessageBox::Discard;
}

void MainWindow::newProject() {
    if (!confirmDiscard()) return;
    QDialog d(this);
    d.setWindowTitle("New project");
    auto* form = new QFormLayout(&d);
    auto* model = new QComboBox;
    model->addItems({"Cube", "Sphere", "Plane", "Import a model file…"});
    auto* size = new QComboBox;
    for (int n : {256, 512, 1024, 2048, 4096}) size->addItem(QString::number(n), n);
    size->setCurrentIndex(size->findData(defaultTextureSize()));
    form->addRow("Model", model);
    form->addRow("Texture size", size);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    const int n = size->currentData().toInt();
    if (model->currentIndex() == 3) {
        const QString f = QFileDialog::getOpenFileName(this, "Import model", {}, "3D models (*.obj *.fbx *.gltf *.glb *.stl *.ply *.dae *.3ds)");
        if (!f.isEmpty()) importInto(f, n);
        return;
    }
    const int i = model->currentIndex();
    doc_.reset(Project::create(i == 0 ? makeCube() : i == 1 ? makeSphere() : makePlane(), n));
}

void MainWindow::importModelDialog() {
    if (!confirmDiscard()) return;
    const QString f = QFileDialog::getOpenFileName(this, "Import model", {}, "3D models (*.obj *.fbx *.gltf *.glb *.stl *.ply *.dae *.3ds)");
    if (!f.isEmpty()) importInto(f, defaultTextureSize());
}

bool MainWindow::importInto(const QString& file, int size) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        ImportResult r = importModel(toPath(file));
        Project p = Project::create(std::move(r.mesh), size);
        for (auto& set : p.sets) {
            auto it = r.baseColorTextures.find(set.name);
            if (it == r.baseColorTextures.end()) continue;
            try {
                const Image8 img = resizeImage(loadImage(it->second), size, size);
                Layer& l = set.add(LayerType::Image, "Imported texture");
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x) l.px[BaseColor].set(x, y, img.at(x, y));
                std::swap(set.layers.front(), set.layers.back()); // keep the paint layer on top
            } catch (const std::exception& e) { r.warnings.push_back(e.what()); }
        }
        doc_.reset(std::move(p));
        doc_.modified = true;
        updateTitle();
        QApplication::restoreOverrideCursor();
        if (!r.warnings.empty()) {
            QString all;
            for (const auto& w : r.warnings) all += qs(w) + "\n";
            QMessageBox::information(this, "Import notes", all);
        }
        return true;
    } catch (const std::exception& e) {
        QApplication::restoreOverrideCursor();
        return fail("Import failed", e);
    }
}

void MainWindow::exportModelDialog() {
    const QString f = QFileDialog::getSaveFileName(this, "Export model", "model.glb",
                                                   "glTF binary (*.glb);;glTF (*.gltf);;Wavefront OBJ (*.obj);;STL (*.stl);;PLY (*.ply)");
    if (f.isEmpty()) return;
    try {
        std::map<std::string, std::string> textures;
        if (!f.endsWith(".stl", Qt::CaseInsensitive) && !f.endsWith(".ply", Qt::CaseInsensitive)) {
            ExportOptions o;
            o.directory = toPath(QFileInfo(f).absolutePath());
            o.channels = 1u << BaseColor;
            o.pattern = QFileInfo(f).completeBaseName().toStdString() + "_{set}_{channel}";
            const auto files = exportTextures(doc_.project.sets, o);
            for (size_t i = 0; i < files.size(); ++i) textures[doc_.project.sets[i].name] = pathUtf8(files[i].filename());
        }
        exportModel(doc_.project.mesh, toPath(f), textures);
        doc_.say("Model exported with its base colour textures.");
    } catch (const std::exception& e) { fail("Export model", e); }
}

void MainWindow::addRecent(const QString& f) {
    QSettings s(settingsFile(), QSettings::IniFormat);
    QStringList r = s.value("recent").toStringList();
    r.removeAll(f);
    r.prepend(f);
    s.setValue("recent", QStringList(r.mid(0, 10)));
}

bool MainWindow::save(bool saveAs) {
    QString f = fromPath(doc_.file);
    if (saveAs || f.isEmpty()) {
        f = QFileDialog::getSaveFileName(this, "Save project", "project.apx", "AetherPaint3D project (*.apx)");
        if (f.isEmpty()) return false;
    }
    try {
        saveProject(doc_.project, toPath(f));
    } catch (const std::exception& e) { return fail("Save failed", e); }
    doc_.file = toPath(f);
    doc_.modified = false;
    QFile::remove(autosaveFile());
    addRecent(f);
    updateTitle();
    doc_.say("Saved " + f);
    return true;
}

void MainWindow::openFile(const QString& path) {
    if (!confirmDiscard()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        Project p = loadProject(toPath(path));
        doc_.reset(std::move(p), toPath(path));
        addRecent(path);
        QApplication::restoreOverrideCursor();
    } catch (const std::exception& e) {
        QApplication::restoreOverrideCursor();
        fail("Open failed", e);
    }
}

void MainWindow::autosave() {
    if (!doc_.modified || doc_.painter.active()) return;
    try {
        saveProject(doc_.project, toPath(autosaveFile()));
        doc_.say("Autosaved.");
    } catch (const std::exception& e) { doc_.say(QString("Autosave failed: %1").arg(e.what())); }
}

void MainWindow::offerRecovery() {
    if (!QFile::exists(autosaveFile())) return;
    if (QMessageBox::question(this, "Recovery", "An autosave from a previous session exists. Recover it?") == QMessageBox::Yes) {
        try {
            doc_.reset(loadProject(toPath(autosaveFile())));
            doc_.modified = true;
            updateTitle();
        } catch (const std::exception& e) {
            fail("Recovery failed", e);
            return; // keep the file for inspection
        }
    } else {
        QFile::remove(autosaveFile());
    }
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!confirmDiscard()) { e->ignore(); return; }
    studio_->cancel();
    QFile::remove(autosaveFile());
    QSettings s(settingsFile(), QSettings::IniFormat);
    s.setValue("geometry", saveGeometry());
    setWorkspace(0);
    s.setValue("state", saveState());
    e->accept();
}

} // namespace ap
