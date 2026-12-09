// cpp/gui/playlist/playlist_search.h
// Polje za pretragu ispod plejliste: filtriranje dok se kuca, izbor opsega i broj pronađenih.
#pragma once

#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>

namespace aw {

inline const QString kScopePlaylist = QStringLiteral("playlist");
inline const QString kScopeLibrary = QStringLiteral("library");

// Esc pripada polju (briše pretragu), a ne prečici prozora; ↓ vraća fokus na listu.
class SearchEdit : public QLineEdit {
    Q_OBJECT

public:
    using QLineEdit::QLineEdit;

signals:
    void escapePressed();
    void downPressed();

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
};

class PlaylistSearchBar : public QFrame {
    Q_OBJECT

public:
    static constexpr int kDebounceMs = 120;

    explicit PlaylistSearchBar(QWidget* parent = nullptr);

    QString text() const { return edit->text(); }
    QString scopeValue() const { return scope->currentData().toString(); }
    // Postavlja tekst bez emitovanja (npr. pri promeni taba).
    void setText(const QString& text);
    void setCount(int shown, int total, bool filtered);
    void focus();
    // Odmah primenjuje tekst koji čeka (bez pauze).
    void flush();

    SearchEdit* edit;
    QComboBox* scope;
    QLabel* countLabel;

signals:
    void queryChanged(const QString& text, const QString& scope);   // posle kratke pauze u kucanju
    void activated();                                               // Enter
    void leaveRequested();                                          // Esc ili ↓: fokus nazad na listu

private:
    void emitQuery();

    QTimer timer_;
};

}  // namespace aw
