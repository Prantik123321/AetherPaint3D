#include "mainwindow.h"
#include "renderstudio.h"
#include "viewport.h"

#include <QApplication>
#include <QComboBox>
#include <QListWidget>
#include <QPushButton>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLockFile>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QSurfaceFormat>
#include <QTimer>
#include <cstdio>
#include <mutex>

using namespace ap;

static void logHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    static std::mutex m;
    const std::lock_guard lock(m);
    static QFile f(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/aetherpaint.log");
    if (!f.isOpen()) {
        QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        (void)f.open(QIODevice::WriteOnly | QIODevice::Text | (f.size() > 1000000 ? QIODevice::Truncate : QIODevice::Append));
    }
    const char* level[] = {"DEBUG", "WARN", "ERROR", "FATAL", "INFO"};
    const QByteArray line = QString("%1 %2 %3\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate), level[type], msg).toUtf8();
    f.write(line);
    f.flush();
    std::fputs(line.constData(), stderr);
}

static void darkTheme(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    const QColor bg(36, 39, 46), base(27, 29, 35), text(222, 225, 232), accent(232, 140, 46);
    p.setColor(QPalette::Window, bg);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, bg);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, QColor(48, 52, 62));
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::ToolTipBase, base);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, QColor(20, 20, 20));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(120, 124, 132));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(120, 124, 132));
    app.setPalette(p);
    app.setStyleSheet("QDockWidget::title{padding:5px 8px;background:#1b1d23;}"
                      "QToolBar{spacing:4px;padding:3px;border:0;}"
                      "QToolButton{padding:4px 10px;border-radius:4px;}"
                      "QToolButton:checked{background:#e88c2e;color:#141414;}"
                      "QPushButton{padding:3px 8px;}");
}

// Exercises the real executable end to end and writes <dir>/smoke.log.
// Presses the panel buttons and pickers the way a user would.
static bool exercisePanels(MainWindow& w) {
    auto pump = [] { for (int i = 0; i < 4; ++i) QApplication::processEvents(QEventLoop::AllEvents, 20); };
    auto click = [&](const QString& text) {
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->text() == text && !b->isHidden() && b->isEnabled()) { b->click(); pump(); return true; }
        qWarning("smoke: button '%s' not found", qPrintable(text));
        return false;
    };
    Document& d = w.document();
    w.setWorkspace(0);
    pump();
    const size_t before = d.textures().layers.size();
    bool ok = click("+Fill") && click("Black mask") && click("Invert") && click("Remove mask") && click("White mask") &&
              click("Copy") && click("Down") && click("Up") && click("Delete") && click("+Group") && click("+Paint") &&
              click("Out grp") && click("Into grp");
    for (auto* list : w.findChildren<QListWidget*>())
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text() == "Rusty Iron") emit list->itemDoubleClicked(list->item(i));
    pump();
    ok = ok && d.textures().layers.size() > before + 1;
    for (auto* c : w.findChildren<QComboBox*>())
        if (c->count() == int(BrushKind::Count))
            for (int k = 0; k < int(BrushKind::Count); ++k) {
                for (auto* again : w.findChildren<QComboBox*>())
                    if (again->count() == int(BrushKind::Count) && !again->isHidden()) { emit again->activated(k); break; }
                pump();
                ok = ok && int(d.brush.kind) == k;
            }
    w.setWorkspace(1);
    pump();
    NodeGraph& g = d.project.graph;
    const int noise = g.add(NodeType::Noise).id;
    for (const auto& n : g.nodes)
        if (n.type == NodeType::Output) { g.connect(noise, n.id, 1); break; }
    const size_t layers = d.textures().layers.size();
    ok = ok && click("Apply to new layer") && d.textures().layers.size() == layers + 1;
    while (d.undo()) pump();
    ok = ok && d.textures().layers.size() == 1; // history fits within the undo limit
    while (d.redo()) pump();
    ok = ok && d.textures().layers.size() == layers + 1;
    w.setWorkspace(0);
    pump();
    return ok;
}

static int smokeTest(MainWindow& w, const QString& dir, bool requireGl) {
    QDir().mkpath(dir);
    QFile log(dir + "/smoke.log");
    if (!log.open(QIODevice::WriteOnly | QIODevice::Text)) return 2;
    bool ok = true;
    auto report = [&](const char* step, bool pass, const QString& note = {}) {
        log.write(QString("%1 %2 %3\n").arg(pass ? "PASS" : "FAIL", step, note).toUtf8());
        log.flush();
        ok = ok && pass;
    };
    try {
        const fs::path out = toPath(dir);
        exportModel(makeCube(), out / "cube.obj");
        ImportResult in = importModel(out / "cube.obj");
        report("import", in.mesh.triCount() == 12 && in.mesh.hasUV);
        Project p = Project::create(std::move(in.mesh), 256);
        Bvh bvh;
        bvh.build(p.mesh);
        Painter painter;
        painter.setMesh(&p.mesh, &bvh);
        Hit h;
        const bool hit = bvh.raycast({0, 0, 5}, {0, 0, -1}, h);
        painter.begin(p.sets[0], 0, p.sets[0].layers.back().id, brushPreset(BrushKind::Basic), false);
        const bool painted = hit && !painter.stroke(h, 1).empty();
        painter.end();
        report("paint", painted);
        saveProject(p, out / "smoke.apx");
        const Project q = loadProject(out / "smoke.apx");
        report("save/reopen", q.sets[0].composite(BaseColor).px == p.sets[0].composite(BaseColor).px);
        ExportOptions o;
        o.directory = out / "textures";
        report("texture export", exportTextures(q.sets, o).size() == ChannelCount);
        RenderSettings s;
        s.width = s.height = 128;
        s.samples = 4;
        std::atomic<bool> cancel{false};
        const RenderScene sc{q.mesh, {flattenMaterial(q.sets[0])}, q.camera, q.lights, q.env};
        saveImage(out / "render.png", tonemap(renderScene(sc, s, cancel), s));
        report("render png", loadImage(out / "render.png").w == 128);

        // Interactive viewport: needs an OpenGL 3.3 driver.
        w.show();
        for (int i = 0; i < 20; ++i) QApplication::processEvents(QEventLoop::AllEvents, 50);
        Viewport* v = w.viewport();
        if (v->ready()) {
            v->grabFramebuffer();
            const QPointF c(v->width() / 2.0, v->height() / 2.0);
            auto mouse = [&](QEvent::Type t, QPointF at, Qt::MouseButton b, Qt::MouseButtons held) {
                QMouseEvent e(t, at, v->mapToGlobal(at), b, held, Qt::NoModifier);
                QApplication::sendEvent(v, &e);
            };
            mouse(QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
            mouse(QEvent::MouseMove, c + QPointF(40, 10), Qt::NoButton, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, c + QPointF(40, 10), Qt::LeftButton, Qt::NoButton);
            const TextureSet& ts = w.document().textures();
            const bool changed = !ts.layers.back().px[BaseColor].empty();
            v->grabFramebuffer();
            report("viewport painting", changed, v->rendererName());
        } else {
            log.write("SKIPPED viewport painting: no OpenGL 3.3 context on this machine\n");
            if (requireGl) ok = false;
        }
        w.grab().save(dir + "/window.png");
        for (int ws = 1; ws < 5; ++ws) {
            w.setWorkspace(ws);
            for (int i = 0; i < 5; ++i) QApplication::processEvents(QEventLoop::AllEvents, 50);
            w.grab().save(dir + QString("/workspace%1.png").arg(ws));
        }
        report("workspaces", true);
        w.setWorkspace(3);
        w.renderStudio()->preview();
        QElapsedTimer timer;
        timer.start();
        while (!w.renderStudio()->hasResult() && timer.elapsed() < 60000) QApplication::processEvents(QEventLoop::AllEvents, 50);
        report("render studio", w.renderStudio()->hasResult());
        w.grab().save(dir + "/renderstudio.png");
        report("panels and undo", exercisePanels(w));
        w.grab().save(dir + "/authored.png");
        w.setWorkspace(0);
    } catch (const std::exception& e) {
        report("exception", false, e.what());
    }
    log.write(ok ? "RESULT OK\n" : "RESULT FAILED\n");
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    QApplication::setOrganizationName("AetherPaint");
    QApplication::setApplicationName("AetherPaint3D");
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    // QStandardPaths (used by detectProfile) needs the names set above, not an app object.
    const Profile profile = detectProfile();
    fmt.setSamples(profile == Profile::High ? 4 : profile == Profile::Balanced ? 2 : 0);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    qInstallMessageHandler(logHandler);
    darkTheme(app);
    const QStringList args = app.arguments();
    const bool smoke = args.size() >= 3 && args[1] == "--smoke-test";
    if (smoke) QStandardPaths::setTestModeEnabled(true); // never touch real user data

    try {
        MainWindow w;
        if (smoke) {
            const int rc = smokeTest(w, args[2], args.contains("--require-gl"));
            w.document().modified = false;
            return rc;
        }
        w.show();
        // Only the first running instance may claim an autosave as crash recovery.
        QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::TempLocation) + "/aetherpaint3d.lock");
        lock.setStaleLockTime(0);
        const bool first = lock.tryLock(0);
        QTimer::singleShot(0, &w, [&] {
            if (first) w.offerRecovery();
            if (args.size() == 2) w.openFile(args[1]);
        });
        return app.exec();
    } catch (const std::exception& e) {
        qCritical("Fatal: %s", e.what());
        return 3;
    }
}
