// cpp/gui/icons.h
// Učitava SVG ikone iz resursa (:/icons/) i boji ih bojom teme (`currentColor` se zamenjuje pri učitavanju).
#pragma once

#include <QColor>
#include <QHash>
#include <QIcon>
#include <QString>

namespace aw {

inline constexpr int kIconSizes[] = {16, 20, 24, 32, 48};

// Ikona aplikacije: iz teme sistema (instalirani paket), inače iz resursa.
QIcon appIcon();
// Ikona aplikacije u bojama teme: pozadina u gradijentu `from` → `to`, talas u boji `wave`.
QIcon themedAppIcon(const QColor& from, const QColor& to, const QColor& wave);

// Kešira obojene ikone po (naziv, boja, boja za onemogućeno stanje, boja za selektovan red).
class IconProvider {
public:
    // `directory` prazno = ugrađene ikone (:/icons).
    explicit IconProvider(QString directory = {});

    // Ikona u boji `color`; opciono posebna boja za onemogućeno stanje i selektovan red (Selected mode).
    QIcon icon(const QString& name, const QColor& color, const QColor& disabled = {}, const QColor& selected = {});
    // Briše keš obojenih ikona (npr. posle promene teme).
    void clear() { icons_.clear(); }

private:
    QString load(const QString& name);
    static QPixmap render(const QString& source, const QColor& color, int size);

    QString directory_;
    QHash<QString, QString> svg_;
    QHash<QString, QIcon> icons_;
};

}  // namespace aw
