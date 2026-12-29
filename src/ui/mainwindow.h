#pragma once
#include "document.h"

#include <QMainWindow>
#include <QTimer>

class QCheckBox;
class QComboBox;
class QDockWidget;
class QListWidget;
class QMenu;
class QTreeWidget;
class QVBoxLayout;

namespace ap {

class Viewport;
class UvEditor;
class NodeEditor;
class RenderStudio;

enum class Profile { Low, Balanced, High };
Profile detectProfile();
QString settingsFile();

class MainWindow : public QMainWindow {
public:
    MainWindow();
    ~MainWindow() override;
    Viewport* viewport() { return viewport_; }
    Document& document() { return doc_; }
    void openFile(const QString& path);
    void offerRecovery();
    void setWorkspace(int index);
    RenderStudio* renderStudio() { return studio_; }

protected:
    void closeEvent(QCloseEvent* e) override;

private:
    void buildActions();
    void buildDocks();
    QDockWidget* dock(const QString& title, QWidget* w, Qt::DockWidgetArea area);
    void refreshProject();
    void refreshLayers();
    void refreshLayerProps();
    void refreshBrush();
    void refreshLights();
    void newProject();
    void importModelDialog();
    bool importInto(const QString& file, int textureSize);
    void exportModelDialog();
    bool save(bool saveAs);
    bool confirmDiscard();
    void addRecent(const QString& f);
    void autosave();
    void updateTitle();
    int defaultTextureSize() const;
    bool fail(const QString& what, const std::exception& e);

    Document doc_;
    Profile profile_;
    Viewport* viewport_ = nullptr;
    UvEditor* uv_ = nullptr;
    NodeEditor* nodes_ = nullptr;
    RenderStudio* studio_ = nullptr;
    QTreeWidget *layers_ = nullptr, *scene_ = nullptr;
    QListWidget* sets_ = nullptr;
    QComboBox* setSize_ = nullptr;
    QWidget *layerProps_ = nullptr, *brushProps_ = nullptr, *lightProps_ = nullptr, *exportPanel_ = nullptr;
    QMenu* recent_ = nullptr;
    std::map<QString, QDockWidget*> docks_;
    std::vector<QAction*> workspaces_;
    QByteArray defaultState_;
    QTimer autosave_;
    int light_ = 0;
    bool refreshing_ = false;
};

} // namespace ap
