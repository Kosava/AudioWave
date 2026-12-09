// cpp/plugins/builtin/theme-creator/theme_editor.cpp
#include "theme-creator/theme_editor.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include "theme-creator/colormath.h"

namespace aw::builtin {

QString tokenLabel(const QString& token) {
    static const QHash<QString, QString> labels{
        {QStringLiteral("window"), QStringLiteral("Window")},
        {QStringLiteral("surface"), QStringLiteral("Lists")},
        {QStringLiteral("surface_alt"), QStringLiteral("Alternate rows")},
        {QStringLiteral("raised"), QStringLiteral("Player and menus")},
        {QStringLiteral("border"), QStringLiteral("Borders")},
        {QStringLiteral("text"), QStringLiteral("Text")},
        {QStringLiteral("text_muted"), QStringLiteral("Secondary text")},
        {QStringLiteral("accent"), QStringLiteral("Accent")},
        {QStringLiteral("selection"), QStringLiteral("Selection")},
        {QStringLiteral("selection_text"), QStringLiteral("Selected text")},
        {QStringLiteral("error"), QStringLiteral("Error")},
        {QStringLiteral("warning"), QStringLiteral("Warning")},
        {QStringLiteral("success"), QStringLiteral("Success")},
        {QStringLiteral("hover"), QStringLiteral("Hover")},
        {QStringLiteral("pressed"), QStringLiteral("Pressed")},
        {QStringLiteral("accent_soft"), QStringLiteral("Buttons switched on")},
        {QStringLiteral("text_disabled"), QStringLiteral("Disabled text")},
        {QStringLiteral("groove"), QStringLiteral("Progress bar track")},
        {QStringLiteral("scrollbar"), QStringLiteral("Scroll bar")},
        {QStringLiteral("scrollbar_hover"), QStringLiteral("Scroll bar, hover")},
        {QStringLiteral("tooltip"), QStringLiteral("Tooltip")},
        {QStringLiteral("playing"), QStringLiteral("Playing track")},
        {QStringLiteral("selection_inactive"), QStringLiteral("Selection, unfocused")},
    };
    if (labels.contains(token)) return labels.value(token);
    QString text = token;
    text.replace(u'_', u' ');
    return text.isEmpty() ? text : text.left(1).toUpper() + text.mid(1).toLower();
}

QString themeSlug(const QString& name) {
    static const QRegularExpression other(QStringLiteral("[^a-z0-9]+"));
    QString text = name.toCaseFolded();
    text.replace(other, QStringLiteral("-"));
    while (text.startsWith(u'-')) text.remove(0, 1);
    while (text.endsWith(u'-')) text.chop(1);
    return (text.isEmpty() ? QStringLiteral("my-theme") : text).left(60);
}

// ---- ColorRow --------------------------------------------------------------------------------

ColorRow::ColorRow(QString tokenName, const QString& description, bool optional, QWidget* parent)
    : QWidget(parent), token(std::move(tokenName)) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    swatch = new QPushButton(this);
    swatch->setObjectName(QStringLiteral("themeSwatch"));
    swatch->setFixedSize(34, 22);
    swatch->setToolTip(QStringLiteral("Choose the color for: %1").arg(description));
    swatch->setAccessibleName(QStringLiteral("%1 color").arg(tokenLabel(token)));
    connect(swatch, &QPushButton::clicked, this, &ColorRow::choose);
    edit = new QLineEdit(this);
    edit->setMaxLength(9);
    edit->setFixedWidth(84);
    edit->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#[0-9a-fA-F]{0,8}")), edit));
    edit->setAccessibleName(QStringLiteral("%1 hex value").arg(tokenLabel(token)));
    connect(edit, &QLineEdit::textEdited, this, &ColorRow::typed);
    layout->addWidget(swatch);
    layout->addWidget(edit);
    if (optional) {
        autoBox = new QCheckBox(QStringLiteral("Auto"), this);
        autoBox->setToolTip(QStringLiteral("Worked out from the main colors"));
        connect(autoBox, &QCheckBox::toggled, this, [this] {
            edit->setEnabled(!isAuto());
            emit changed();
        });
        layout->addWidget(autoBox);
    }
    layout->addStretch(1);
}

bool ColorRow::isAuto() const {
    return autoBox != nullptr && autoBox->isChecked();
}

void ColorRow::setValue(const QString& value, int autoState) {
    value_ = value.toLower();
    if (edit->text().toLower() != value_ && !edit->hasFocus()) edit->setText(value_);
    if (autoState >= 0 && autoBox != nullptr) {
        const bool blocked = autoBox->blockSignals(true);
        autoBox->setChecked(autoState == 1);
        autoBox->blockSignals(blocked);
    }
    edit->setEnabled(!isAuto());
    paint();
}

void ColorRow::setManual(const QString& value) {
    setValue(value, 0);
    edit->setText(value_);
    emit changed();
}

void ColorRow::choose() {
    const QColor color = QColorDialog::getColor(QColor(value_.left(7)), this, QStringLiteral("%1 Color").arg(tokenLabel(token)));
    if (color.isValid()) setManual(color.name());
}

void ColorRow::typed(const QString& text) {
    if (!colormath::isHex(text)) return;   // nedovršen unos se ignoriše
    value_ = text.toLower();
    if (autoBox != nullptr && autoBox->isChecked()) autoBox->setChecked(false);
    paint();
    emit changed();
}

void ColorRow::paint() {
    swatch->setStyleSheet(QStringLiteral("QPushButton#themeSwatch { background: %1; border: 1px solid palette(mid); "
                                         "border-radius: 4px; min-width: 32px; max-width: 32px; padding: 0; }")
                              .arg(value_.left(7)));
}

// ---- ThemeEditor -----------------------------------------------------------------------------

ThemeEditor::ThemeEditor(plugin::Themes& themes, QWidget* parent, Confirm confirmFn)
    : QDialog(parent), confirm(std::move(confirmFn)), themes_(themes), preview_(new QTimer(this)) {
    setObjectName(QStringLiteral("themeCreator"));
    setWindowTitle(QStringLiteral("Theme Creator"));
    setModal(false);
    resize(820, 640);
    if (!confirm) {
        confirm = [this](const QString& title, const QString& text) {
            return QMessageBox::question(this, title, text) == QMessageBox::Yes;
        };
    }
    warn = [this](const QString& text) { QMessageBox::warning(this, QStringLiteral("Theme Creator"), text); };
    preview_->setSingleShot(true);
    preview_->setInterval(kThemePreviewDelayMs);
    connect(preview_, &QTimer::timeout, this, &ThemeEditor::applyPreview);

    base = new QComboBox(this);
    base->setObjectName(QStringLiteral("themeBase"));
    name = new QLineEdit(this);
    name->setObjectName(QStringLiteral("themeName"));
    name->setMaxLength(60);
    connect(name, &QLineEdit::textEdited, this, &ThemeEditor::changed);
    dark = new QCheckBox(QStringLiteral("Dark theme"), this);
    dark->setToolTip(QStringLiteral("Used for details that depend on it, like how hover colors are mixed"));
    connect(dark, &QCheckBox::toggled, this, &ThemeEditor::changed);
    radius = new QSpinBox(this);
    radius->setRange(0, 12);
    radius->setSuffix(QStringLiteral(" px"));
    connect(radius, &QSpinBox::valueChanged, this, &ThemeEditor::changed);
    auto* top = new QFormLayout;
    top->addRow(QStringLiteral("Start from:"), base);
    top->addRow(QStringLiteral("Name:"), name);
    auto* options = new QHBoxLayout;
    options->addWidget(dark);
    options->addSpacing(16);
    options->addWidget(new QLabel(QStringLiteral("Corner radius:"), this));
    options->addWidget(radius);
    options->addStretch(1);
    top->addRow(QString(), options);

    auto* colors = new QWidget(this);
    auto* colorsLayout = new QVBoxLayout(colors);
    colorsLayout->addWidget(group(QStringLiteral("Main colors"), themes_.requiredTokens(), false));
    colorsLayout->addWidget(group(QStringLiteral("Fine-tuning"), themes_.optionalTokens(), true));
    colorsLayout->addStretch(1);
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(colors);

    summary = new QLabel(this);
    summary->setObjectName(QStringLiteral("themeReadability"));
    summary->setWordWrap(true);
    problemList = new QListWidget(this);
    problemList->setObjectName(QStringLiteral("themeProblems"));
    problemList->setWordWrap(true);
    problemList->setSpacing(3);
    connect(problemList, &QListWidget::itemActivated, this, &ThemeEditor::focusProblem);
    fixButton = new QPushButton(QStringLiteral("Fix Automatically"), this);
    fixButton->setToolTip(QStringLiteral("Change the listed colors just enough to make them easy to read"));
    connect(fixButton, &QPushButton::clicked, this, [this] { fixContrast(); });
    auto* readability = new QGroupBox(QStringLiteral("Readability"), this);
    auto* rLayout = new QVBoxLayout(readability);
    rLayout->addWidget(summary);
    rLayout->addWidget(problemList, 1);
    rLayout->addWidget(fixButton);

    live = new QCheckBox(QStringLiteral("Live preview"), this);
    live->setChecked(true);
    live->setToolTip(QStringLiteral("Show changes in the whole window while you edit"));
    connect(live, &QCheckBox::toggled, this, &ThemeEditor::liveToggled);
    exportButton = new QPushButton(QStringLiteral("Export…"), this);
    connect(exportButton, &QPushButton::clicked, this, &ThemeEditor::exportDialog);
    deleteButton = new QPushButton(QStringLiteral("Delete Theme"), this);
    connect(deleteButton, &QPushButton::clicked, this, [this] { deleteTheme(); });
    cancelButton = new QPushButton(QStringLiteral("Cancel"), this);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    saveButton = new QPushButton(QStringLiteral("Save && Use"), this);
    saveButton->setDefault(true);
    connect(saveButton, &QPushButton::clicked, this, [this] { save(); });
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(live);
    buttons->addStretch(1);
    buttons->addWidget(exportButton);
    buttons->addWidget(deleteButton);
    buttons->addWidget(cancelButton);
    buttons->addWidget(saveButton);

    auto* body = new QHBoxLayout;
    body->addWidget(scroll, 3);
    body->addWidget(readability, 2);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addLayout(body, 1);
    layout->addLayout(buttons);

    fillBases();
    connect(base, &QComboBox::currentIndexChanged, this, [this] {
        const QString id = base->currentData().toString();
        if (!id.isEmpty()) load(id);
    });
    load(base->currentData().toString());
}

// ---- izgradnja -------------------------------------------------------------------------------

QGroupBox* ThemeEditor::group(const QString& title, const QStringList& tokens, bool optional) {
    auto* box = new QGroupBox(title, this);
    auto* grid = new QGridLayout(box);
    grid->setColumnStretch(2, 1);
    int row = 0;
    for (const QString& token : tokens) {
        const QString description = themes_.describe(token);
        auto* caption = new QLabel(tokenLabel(token), box);
        caption->setToolTip(description);
        auto* hint = new QLabel(description, box);
        hint->setWordWrap(true);
        hint->setEnabled(false);
        auto* color = new ColorRow(token, description, optional, box);
        connect(color, &ColorRow::changed, this, &ThemeEditor::changed);
        caption->setBuddy(color->edit);
        rows.insert(token, color);
        grid->addWidget(caption, row, 0);
        grid->addWidget(color, row, 1);
        grid->addWidget(hint, row, 2);
        ++row;
    }
    return box;
}

void ThemeEditor::fillBases() {
    const bool blocked = base->blockSignals(true);
    base->clear();
    for (const plugin::ThemeInfo& info : themes_.list()) {
        base->addItem(info.builtin ? info.name : info.name + QStringLiteral("  (yours)"), info.id);
    }
    base->setCurrentIndex(std::max(base->findData(themes_.selectedId()), 0));
    base->blockSignals(blocked);
}

// ---- učitavanje i opis -----------------------------------------------------------------------

void ThemeEditor::load(const QString& id) {
    const QJsonObject doc = themes_.document(id);
    bool builtin = true;
    for (const plugin::ThemeInfo& info : themes_.list()) {
        if (info.id == id) builtin = info.builtin;
    }
    editingId_ = builtin ? QString() : id;
    loading_ = true;
    const QString docName = doc.value(u"name").toString();
    name->setText(builtin ? docName + QStringLiteral(" Custom") : docName);
    dark->setChecked(doc.value(u"dark").toBool());
    radius->setValue(doc.value(u"radius").toInt());
    const QJsonObject authored = doc.value(u"colors").toObject();
    for (ColorRow* row : std::as_const(rows)) {
        if (authored.contains(row->token)) {
            row->setValue(authored.value(row->token).toString(), 0);
        } else {
            row->setValue(row->value(), 1);
        }
    }
    loading_ = false;
    deleteButton->setEnabled(!editingId_.isEmpty());
    changed();
}

QString ThemeEditor::themeId() const {
    return editingId_.isEmpty() ? themeSlug(name->text()) : editingId_;
}

QJsonObject ThemeEditor::document() const {
    QJsonObject colors;
    for (const ColorRow* row : rows) {
        if (!row->isAuto()) colors.insert(row->token, row->value());
    }
    const QString shown = name->text().trimmed();
    return {{QStringLiteral("schema"), 1},
            {QStringLiteral("id"), themeId()},
            {QStringLiteral("name"), shown.isEmpty() ? QStringLiteral("My Theme") : shown},
            {QStringLiteral("dark"), dark->isChecked()},
            {QStringLiteral("radius"), radius->value()},
            {QStringLiteral("colors"), colors}};
}

// ---- provera i pregled -----------------------------------------------------------------------

void ThemeEditor::changed() {
    if (loading_) return;
    refreshCheck();
    if (live->isChecked()) preview_->start();
}

void ThemeEditor::refreshCheck() {
    plugin::ThemeInfo info;
    try {
        std::tie(info, problems_) = themes_.check(document());
    } catch (const plugin::PluginError& error) {
        error_ = error.message();
        problems_.clear();
        summary->setText(QStringLiteral("This theme can't be used yet: %1").arg(error_));
        problemList->clear();
        fixButton->setEnabled(false);
        saveButton->setEnabled(false);
        return;
    }
    error_.clear();
    for (ColorRow* row : std::as_const(rows)) {
        if (row->isAuto()) row->setValue(info.colors.value(row->token));   // prikaz izvedene boje
    }
    problemList->clear();
    for (const plugin::ContrastProblem& problem : problems_) {
        const QString text = QStringLiteral("%1 on %2: %3 : 1, needs %4 : 1 (%5)")
                                 .arg(tokenLabel(problem.foreground), tokenLabel(problem.background).toLower())
                                 .arg(problem.ratio, 0, 'f', 1)
                                 .arg(problem.minimum, 0, 'g')
                                 .arg(problem.purpose);
        auto* item = new QListWidgetItem(QStringLiteral("⚠ ") + text, problemList);
        item->setData(Qt::UserRole, problem.foreground);
    }
    summary->setText(problems_.isEmpty()
                         ? QStringLiteral("✓ All text and controls are easy to read.")
                         : QStringLiteral("%1 color pair(s) may be hard to read. Double-click one to edit it, or let the "
                                          "editor fix them.")
                               .arg(problems_.size()));
    fixButton->setEnabled(!problems_.isEmpty());
    saveButton->setEnabled(!name->text().trimmed().isEmpty());
}

void ThemeEditor::applyPreview() {
    if (error_.isEmpty() && live->isChecked()) themes_.preview(document());
}

void ThemeEditor::liveToggled(bool on) {
    if (on) {
        applyPreview();
    } else {
        preview_->stop();
        themes_.endPreview();
    }
}

int ThemeEditor::fixContrast() {
    QSet<QString> fixed;
    for (int attempt = 0; attempt < 6 && !problems_.isEmpty(); ++attempt) {
        const plugin::ThemeInfo info = themes_.check(document()).first;
        for (const plugin::ContrastProblem& problem : std::as_const(problems_)) {
            ColorRow* row = rows.value(problem.foreground);
            if (row == nullptr) continue;
            const QString current = info.colors.value(problem.foreground);
            const QString better = colormath::readable(current, info.colors.value(problem.background), problem.minimum);
            if (better != current) {
                row->setValue(better, 0);
                fixed.insert(problem.foreground);
            }
        }
        refreshCheck();
    }
    if (live->isChecked()) preview_->start();
    return static_cast<int>(fixed.size());
}

void ThemeEditor::focusProblem(QListWidgetItem* item) {
    if (ColorRow* row = rows.value(item->data(Qt::UserRole).toString())) {
        row->edit->setFocus();
        row->choose();
    }
}

// ---- čuvanje ---------------------------------------------------------------------------------

bool ThemeEditor::save() {
    if (!error_.isEmpty() || name->text().trimmed().isEmpty()) return false;
    const QString id = themeId();
    std::optional<plugin::ThemeInfo> existing;
    for (const plugin::ThemeInfo& info : themes_.list()) {
        if (info.id == id) existing = info;
    }
    if (existing && existing->builtin) {
        warn(QStringLiteral("“%1” is a built-in theme. Please choose another name.").arg(existing->name));
        return false;
    }
    if (existing && id != editingId_ &&
        !confirm(QStringLiteral("Replace Theme"),
                 QStringLiteral("You already have a theme called “%1”. Replace it?").arg(existing->name))) {
        return false;
    }
    plugin::ThemeInfo info;
    try {
        info = themes_.save(document());
    } catch (const plugin::PluginError& error) {
        warn(error.message());
        return false;
    }
    editingId_ = info.id;
    emit saved(info.id);
    fillBases();
    accept();
    return true;
}

bool ThemeEditor::deleteTheme() {
    if (editingId_.isEmpty()) return false;
    const QString shown = name->text().trimmed().isEmpty() ? editingId_ : name->text().trimmed();
    if (!confirm(QStringLiteral("Delete Theme"), QStringLiteral("Delete the theme “%1”? This can't be undone.").arg(shown))) {
        return false;
    }
    preview_->stop();
    themes_.endPreview();
    themes_.deleteTheme(editingId_);
    editingId_.clear();
    fillBases();
    load(base->currentData().toString());
    return true;
}

void ThemeEditor::exportTo(const QString& path) const {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(document()).toJson(QJsonDocument::Indented)) < 0 ||
        !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

void ThemeEditor::exportDialog() {
    const QString start = QDir::home().filePath(themeId() + QStringLiteral(".json"));
    const QString filename =
        QFileDialog::getSaveFileName(this, QStringLiteral("Export Theme"), start, QStringLiteral("Themes (*.json)"));
    if (filename.isEmpty()) return;
    try {
        exportTo(filename);
    } catch (const std::exception& error) {
        warn(QStringLiteral("Cannot write the file: %1").arg(QString::fromUtf8(error.what())));
    }
}

// ---- zatvaranje ------------------------------------------------------------------------------

void ThemeEditor::done(int result) {
    preview_->stop();
    if (result != QDialog::Accepted) themes_.endPreview();   // Cancel: vrati izabranu temu
    QDialog::done(result);
}

void ThemeEditor::closeEvent(QCloseEvent* event) {
    preview_->stop();
    themes_.endPreview();
    QDialog::closeEvent(event);
}

}  // namespace aw::builtin
