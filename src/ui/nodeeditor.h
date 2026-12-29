#pragma once
#include "document.h"

#include <QImage>
#include <QWidget>

class QFormLayout;

namespace ap {

class NodeCanvas;

class NodeEditor : public QWidget {
public:
    explicit NodeEditor(Document& doc);
    void refresh(); // graph replaced or changed

private:
    void showProperties(int id);
    Document& doc_;
    NodeCanvas* canvas_ = nullptr;
    QWidget* props_ = nullptr;
};

} // namespace ap
