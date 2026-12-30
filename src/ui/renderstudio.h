#pragma once
#include "document.h"

#include <QImage>
#include <QWidget>
#include <atomic>
#include <thread>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace ap {

class RenderStudio : public QWidget {
public:
    explicit RenderStudio(Document& doc);
    ~RenderStudio() override;
    void cancel();
    void preview() { start(true); }
    bool hasResult() const { return !results_.empty(); }

private:
    void start(bool preview);
    void finish();
    void save();
    void showImage(const QImage& img);
    RenderSettings settings() const;

    Document& doc_;
    QComboBox* size_;
    QSpinBox *width_, *height_, *samples_, *bounces_;
    QDoubleSpinBox *exposure_, *aperture_, *focus_, *bloom_, *fov_;
    QCheckBox *transparent_, *shadows_, *filmic_, *ortho_, *denoise_;
    QLabel* preview_;
    QProgressBar* progress_;
    QPushButton *render_, *quick_, *cancel_;
    QListWidget* history_;
    std::vector<std::pair<RenderResult, RenderSettings>> results_;
    int current_ = -1;
    std::thread thread_;
    std::atomic<bool> stop_{false}, running_{false};
    RenderResult result_;
    RenderSettings used_;
    std::string failure_;
};

} // namespace ap
