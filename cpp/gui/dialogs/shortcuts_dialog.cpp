// cpp/gui/dialogs/shortcuts_dialog.cpp
#include "dialogs/shortcuts_dialog.h"

#include <functional>

#include <QAction>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QMenu>
#include <QSet>
#include <QVBoxLayout>

namespace aw {

QString cleanMenuText(const QString& text) {
    QString out = text;
    out.replace(QStringLiteral("&&"), QString(QChar(0)));
    out.remove(u'&');
    out.replace(QChar(0), u'&');
    out.remove(u'…');
    return out.trimmed();
}

const QList<ShortcutRow>& extraShortcuts() {
    static const QList<ShortcutRow> rows{
        {QStringLiteral("Playlist"), QStringLiteral("Play the selected track"), QStringLiteral("Enter / double-click")},
        {QStringLiteral("Playlist"), QStringLiteral("Copy tracks to another tab (drag); Shift moves them"),
         QStringLiteral("drag / Shift+drag")},
        {QStringLiteral("Tabs"), QStringLiteral("Rename a playlist"), QStringLiteral("double-click the tab")},
        {QStringLiteral("Search"), QStringLiteral("Clear the search, or go back to the list"), QStringLiteral("Esc / Down")},
        {QStringLiteral("Player"), QStringLiteral("Seek to a position"), QStringLiteral("click the progress bar")},
        {QStringLiteral("Player"), QStringLiteral("Change the volume"), QStringLiteral("mouse wheel over the volume")},
    };
    return rows;
}

QList<ShortcutRow> collectShortcuts(const QMenuBar* menuBar) {
    QList<ShortcutRow> rows;
    QSet<const QAction*> seen;
    std::function<void(const QMenu*, const QString&)> walk = [&](const QMenu* menu, const QString& section) {
        for (const QAction* action : menu->actions()) {
            if (const QMenu* submenu = action->menu()) {
                walk(submenu, section);
                continue;
            }
            if (seen.contains(action) || action->isSeparator() || action->shortcuts().isEmpty()) continue;
            seen.insert(action);
            QStringList keys;
            for (const QKeySequence& s : action->shortcuts()) keys.append(s.toString(QKeySequence::NativeText));
            rows.append({section, cleanMenuText(action->text()), keys.join(QStringLiteral(", "))});
        }
    };
    for (const QAction* top : menuBar->actions()) {
        if (const QMenu* menu = top->menu(); menu != nullptr && top->isVisible()) walk(menu, cleanMenuText(top->text()));
    }
    return rows;
}

ShortcutsDialog::ShortcutsDialog(const QList<ShortcutRow>& rows, const QList<ShortcutRow>& extra, QWidget* parent)
    : QDialog(parent), filter(new QLineEdit(this)), table(new QTableWidget(0, 3, this)) {
    setWindowTitle(QStringLiteral("Keyboard Shortcuts"));
    setObjectName(QStringLiteral("shortcutsDialog"));
    resize(560, 560);
    filter->setPlaceholderText(QStringLiteral("Filter…"));
    filter->setClearButtonEnabled(true);
    table->setHorizontalHeaderLabels({QStringLiteral("Menu"), QStringLiteral("Action"), QStringLiteral("Shortcut")});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    QHeaderView* header = table->horizontalHeader();
    header->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    for (const ShortcutRow& row : rows + extra) {
        const int index = table->rowCount();
        table->insertRow(index);
        const QString texts[] = {row.menu, row.action, row.keys};
        for (int column = 0; column < 3; ++column) {
            auto* item = new QTableWidgetItem(texts[column]);
            if (column == 2) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(index, column, item);
        }
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(filter);
    layout->addWidget(table, 1);
    layout->addWidget(buttons);
    connect(filter, &QLineEdit::textChanged, this, &ShortcutsDialog::applyFilter);
}

QList<ShortcutRow> ShortcutsDialog::visibleRows() const {
    QList<ShortcutRow> rows;
    for (int r = 0; r < table->rowCount(); ++r) {
        if (!table->isRowHidden(r)) rows.append({table->item(r, 0)->text(), table->item(r, 1)->text(), table->item(r, 2)->text()});
    }
    return rows;
}

void ShortcutsDialog::applyFilter(const QString& text) {
    const QString needle = text.trimmed().toCaseFolded();
    for (int r = 0; r < table->rowCount(); ++r) {
        const QString haystack = QStringList{table->item(r, 0)->text(), table->item(r, 1)->text(), table->item(r, 2)->text()}
                                     .join(u' ')
                                     .toCaseFolded();
        table->setRowHidden(r, !needle.isEmpty() && !haystack.contains(needle));
    }
}

}  // namespace aw
