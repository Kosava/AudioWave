// cpp/gui/widgets/elided_label.cpp
#include "widgets/elided_label.h"

#include <algorithm>

#include <QEvent>

namespace aw {

ElidedLabel::ElidedLabel(const QString& text, QWidget* parent) : QLabel(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setTextFormat(Qt::PlainText);
    setFullText(text);
}

void ElidedLabel::setFullText(const QString& text) {
    fullText_ = text;
    setToolTip(text);
    updateElision();
}

void ElidedLabel::resizeEvent(QResizeEvent* event) {
    QLabel::resizeEvent(event);
    updateElision();
}

void ElidedLabel::changeEvent(QEvent* event) {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) updateElision();
}

void ElidedLabel::updateElision() {
    const int width = std::max(contentsRect().width(), 0);
    const QString elided = fontMetrics().elidedText(fullText_, Qt::ElideRight, width);
    if (elided != text()) QLabel::setText(elided);
}

}  // namespace aw
