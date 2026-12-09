// cpp/gui/dialogs/shortcuts_dialog.h
// Help → Keyboard Shortcuts: tabela svih prečica, sastavljena iz menija prozora, pa je uvek tačna
// i ne mora se ručno održavati.
#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QList>
#include <QMenuBar>
#include <QTableWidget>

namespace aw {

struct ShortcutRow {
    QString menu;
    QString action;
    QString keys;
    bool operator==(const ShortcutRow&) const = default;
};

// „&Save Playlist…“ → „Save Playlist“ („&&“ ostaje „&“).
QString cleanMenuText(const QString& text);
// Prečice koje nisu stavke menija.
const QList<ShortcutRow>& extraShortcuts();
// (meni, radnja, prečice) za svaku stavku menija koja ima prečicu; podmeniji se obilaze.
QList<ShortcutRow> collectShortcuts(const QMenuBar* menuBar);

class ShortcutsDialog : public QDialog {
    Q_OBJECT

public:
    ShortcutsDialog(const QList<ShortcutRow>& rows, const QList<ShortcutRow>& extra, QWidget* parent = nullptr);

    QList<ShortcutRow> visibleRows() const;

    QLineEdit* filter;
    QTableWidget* table;

private:
    void applyFilter(const QString& text);
};

}  // namespace aw
