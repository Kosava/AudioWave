// cpp/gui/widgets/elided_label.h
// QLabel koji predugačak tekst skraćuje trotačkom umesto da širi raspored; pun tekst ostaje u tooltip-u.
#pragma once

#include <QLabel>

namespace aw {

class ElidedLabel : public QLabel {
    Q_OBJECT

public:
    explicit ElidedLabel(const QString& text = {}, QWidget* parent = nullptr);

    QString fullText() const { return fullText_; }
    void setFullText(const QString& text);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void updateElision();

    QString fullText_;
};

}  // namespace aw
