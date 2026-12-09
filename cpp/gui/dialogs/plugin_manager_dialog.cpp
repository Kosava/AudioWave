// cpp/gui/dialogs/plugin_manager_dialog.cpp
#include "dialogs/plugin_manager_dialog.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

#include "plugins/plugin_manager.h"

namespace aw {

namespace {

constexpr int kKeyRole = Qt::UserRole + 1;

}  // namespace

bool confirmUntrusted(QWidget* parent, const PluginRecord& record) {
    QStringList uses;
    if (record.manifest) {
        for (const QString& p : record.manifest->permissions) uses.append(QStringLiteral("  • ") + permissionDescription(p));
    }
    QString details = QStringLiteral("This plugin comes from %1.\n\n%2").arg(record.directory, kPluginTrustNote);
    if (!uses.isEmpty()) details += QStringLiteral("\n\nIt says it will:\n") + uses.join(u'\n');
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Enable Plugin"),
                    QStringLiteral("Enable “%1”?").arg(record.name()), QMessageBox::Yes | QMessageBox::No, parent);
    box.setInformativeText(details);
    box.setDefaultButton(QMessageBox::No);
    return box.exec() == QMessageBox::Yes;
}

PluginManagerDialog::PluginManagerDialog(PluginManager* plugins, QWidget* parent, ConfirmEnable confirmEnable)
    : QDialog(parent), plugins_(plugins), confirm_(std::move(confirmEnable)) {
    setWindowTitle(QStringLiteral("Plugin Manager"));
    setObjectName(QStringLiteral("pluginManager"));
    resize(780, 470);

    auto* note = new QLabel(kPluginTrustNote, this);
    note->setWordWrap(true);
    note->setForegroundRole(QPalette::PlaceholderText);

    list = new QListWidget(this);
    list->setObjectName(QStringLiteral("pluginList"));
    connect(list, &QListWidget::itemChanged, this, &PluginManagerDialog::onItemChanged);
    connect(list, &QListWidget::currentItemChanged, this, [this] { showDetails(); });

    auto* details = new QWidget(this);
    title = new QLabel(details);
    QFont titleFont = font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.3);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    meta = new QLabel(details);
    meta->setForegroundRole(QPalette::PlaceholderText);
    description = new QLabel(details);
    description->setWordWrap(true);
    permissions = new QLabel(details);
    permissions->setWordWrap(true);
    status = new QLabel(details);
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status->setObjectName(QStringLiteral("pluginStatus"));
    folder = new QLabel(details);
    folder->setWordWrap(true);
    folder->setForegroundRole(QPalette::PlaceholderText);
    folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
    for (QLabel* label : {description, permissions, status, folder}) label->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    settingsButton = new QPushButton(QStringLiteral("Settings…"), details);
    reloadButton = new QPushButton(QStringLiteral("Reload"), details);
    reloadButton->setToolTip(QStringLiteral("Stop the plugin, read its files again and start it"));
    openButton = new QPushButton(QStringLiteral("Open Folder"), details);
    connect(settingsButton, &QPushButton::clicked, this, &PluginManagerDialog::openSettings);
    connect(reloadButton, &QPushButton::clicked, this, &PluginManagerDialog::reloadSelected);
    connect(openButton, &QPushButton::clicked, this, [this] {
        if (const PluginRecord* record = selected(); record != nullptr && !record->builtin) {
            openDirectory(record->directory, false);
        }
    });
    auto* actions = new QHBoxLayout;
    for (QPushButton* button : {settingsButton, reloadButton, openButton}) actions->addWidget(button);
    actions->addStretch(1);

    auto* detailLayout = new QVBoxLayout(details);
    detailLayout->setContentsMargins(12, 0, 0, 0);
    detailLayout->addWidget(title);
    detailLayout->addWidget(meta);
    detailLayout->addSpacing(6);
    detailLayout->addWidget(description);
    detailLayout->addWidget(permissions);
    detailLayout->addWidget(status);
    detailLayout->addStretch(1);
    detailLayout->addWidget(folder);
    detailLayout->addLayout(actions);

    auto* splitter = new QSplitter(this);
    splitter->addWidget(list);
    splitter->addWidget(details);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({260, 520});
    splitter->setChildrenCollapsible(false);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    openUserDirButton = buttons->addButton(QStringLiteral("Open Plugins Folder"), QDialogButtonBox::ActionRole);
    rescanButton = buttons->addButton(QStringLiteral("Rescan"), QDialogButtonBox::ActionRole);
    connect(openUserDirButton, &QPushButton::clicked, this, [this] { openDirectory(plugins_->userDir(), true); });
    connect(rescanButton, &QPushButton::clicked, plugins_, &PluginManager::discover);
    openUserDirButton->setEnabled(!plugins_->userDir().isEmpty());

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(note);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttons);

    connect(plugins_, &PluginManager::changed, this, &PluginManagerDialog::refresh);
    refresh();
    if (list->count() > 0) list->setCurrentRow(0);
}

// ---- lista ---------------------------------------------------------------------------------

void PluginManagerDialog::refresh() {
    const PluginRecord* current = selected();
    const QString selectedKey = current != nullptr ? current->key : QString();
    refreshing_ = true;
    list->clear();
    const QColor error = QApplication::palette().color(QPalette::BrightText);
    const QColor muted = QApplication::palette().color(QPalette::PlaceholderText);
    for (const PluginRecord* record : plugins_->records()) {
        QString label = record->name();
        const bool broken = record->status == PluginStatus::Failed || record->status == PluginStatus::Incompatible ||
                            record->status == PluginStatus::Invalid;
        if (broken) {
            label += QStringLiteral("  (%1)").arg(statusName(record->status));
        } else if (!record->builtin) {
            label += QStringLiteral("  (user)");
        }
        auto* item = new QListWidgetItem(label);
        item->setData(kKeyRole, record->key);
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (record->manifest && record->status != PluginStatus::Incompatible) flags |= Qt::ItemIsUserCheckable;
        item->setFlags(flags);
        const bool checked =
            record->active() || (record->status == PluginStatus::Failed && plugins_->isEnabled(*record));
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        if (record->status == PluginStatus::Failed || record->status == PluginStatus::Invalid ||
            !record->lastError.isEmpty()) {
            item->setForeground(error);
        } else if (record->status == PluginStatus::Incompatible) {
            item->setForeground(muted);
        }
        list->addItem(item);
        if (record->key == selectedKey) list->setCurrentItem(item);
    }
    refreshing_ = false;
    showDetails();
}

PluginRecord* PluginManagerDialog::selected() const {
    const QListWidgetItem* item = list->currentItem();
    return item != nullptr ? plugins_->record(item->data(kKeyRole).toString()) : nullptr;
}

void PluginManagerDialog::onItemChanged(QListWidgetItem* item) {
    if (refreshing_) return;
    const PluginRecord* record = plugins_->record(item->data(kKeyRole).toString());
    if (record == nullptr) return;
    const bool enable = item->checkState() == Qt::Checked;
    if (enable && !record->builtin && !confirm_(this, *record)) {
        refresh();
        return;
    }
    const QString key = record->key;
    list->setCurrentItem(item);
    plugins_->setEnabled(key, enable);   // changed → refresh
}

// ---- detalji -------------------------------------------------------------------------------

void PluginManagerDialog::showDetails() {
    const PluginRecord* record = selected();
    reloadButton->setEnabled(record != nullptr);
    openButton->setEnabled(record != nullptr && !record->builtin);
    if (record == nullptr) {
        for (QLabel* label : {title, meta, description, permissions, status, folder}) label->clear();
        settingsButton->setEnabled(false);
        return;
    }
    title->setText(record->name());
    const QString origin = record->builtin ? QStringLiteral("Built-in") : QStringLiteral("From your plugins folder");
    if (record->manifest) {
        const PluginManifest& manifest = *record->manifest;
        QStringList parts{QStringLiteral("Version %1").arg(manifest.version)};
        if (!manifest.author.isEmpty()) parts.append(QStringLiteral("by %1").arg(manifest.author));
        parts.append(origin);
        meta->setText(parts.join(QStringLiteral(" · ")));
        description->setText(manifest.description.isEmpty() ? QStringLiteral("No description.") : manifest.description);
        QStringList uses;
        for (const QString& p : manifest.permissions) uses.append(permissionDescription(p));
        permissions->setText(uses.isEmpty() ? QString() : QStringLiteral("Uses: ") + uses.join(QStringLiteral("; ")) + u'.');
    } else {
        meta->setText(origin);
        description->clear();
        permissions->clear();
    }
    QString text;
    if (record->status == PluginStatus::Active) {
        text = QStringLiteral("Active");
        if (record->loadMs) text += QStringLiteral(" · started in %1 ms").arg(qRound(*record->loadMs));
        if (!record->lastError.isEmpty()) text += QStringLiteral("\nLast error: ") + record->lastError;
    } else if (record->status == PluginStatus::Disabled) {
        text = QStringLiteral("Disabled");
    } else {
        text = statusName(record->status) + QStringLiteral(": ") + record->error;
    }
    status->setText(text);
    QPalette palette = status->palette();
    const bool problem = !record->error.isEmpty() || !record->lastError.isEmpty();
    palette.setColor(QPalette::WindowText,
                     QApplication::palette().color(problem ? QPalette::BrightText : QPalette::WindowText));
    status->setPalette(palette);
    folder->setText(record->builtin ? QStringLiteral("Built into AudioWave") : QDir::toNativeSeparators(record->directory));
    settingsButton->setEnabled(record->active() && record->instance && record->instance->hasSettings());
    reloadButton->setEnabled(record->manifest.has_value() || record->status == PluginStatus::Invalid);
}

// ---- radnje --------------------------------------------------------------------------------

void PluginManagerDialog::openSettings() {
    PluginRecord* record = selected();
    if (record == nullptr || !record->instance || !record->context) return;
    const QString key = record->key;
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose, false);
    dialog->setWindowTitle(QStringLiteral("%1 Settings").arg(record->name()));
    QWidget* widget = nullptr;
    try {
        widget = record->instance->createSettingsWidget(dialog);
    } catch (const std::exception& error) {   // greška plugina se prikazuje, ne obara dijalog
        plugins_->reportError(key, QString::fromUtf8(error.what()));
    }
    if (widget == nullptr) {
        delete dialog;
        return;
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(widget);
    layout->addWidget(buttons);
    exec(dialog);
    delete dialog;
    record = plugins_->record(key);   // plugin je mogao biti isključen dok je dijalog bio otvoren
    if (record == nullptr || !record->context) return;
    try {
        record->context->settings().save();
    } catch (const std::exception& error) {
        plugins_->reportError(key, QString::fromUtf8(error.what()));
    }
}

void PluginManagerDialog::reloadSelected() {
    if (const PluginRecord* record = selected()) plugins_->reload(QString(record->key));
}

void PluginManagerDialog::openDirectory(const QString& directory, bool create) {
    if (directory.isEmpty()) return;
    if (create && !QDir().mkpath(directory)) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
}

}  // namespace aw
