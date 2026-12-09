// cpp/plugins/builtin/theme-creator/theme_creator_plugin.cpp
#include "theme-creator/theme_creator_plugin.h"

namespace aw::builtin {

void ThemeCreatorPlugin::activate(plugin::Context& ctx) {
    if (!ctx.themes().available()) throw plugin::PluginError(QStringLiteral("Themes are not available in this window."));
    ctx_ = &ctx;
    plugin::ActionOptions options;
    options.icon = QStringLiteral("palette");
    ctx.addAction(QStringLiteral("Theme Creator…"), [this] { openEditor(); }, options);
}

ThemeEditor* ThemeCreatorPlugin::openEditor() {
    if (!editor_) {
        editor_ = new ThemeEditor(ctx_->themes(), ctx_->window());
        editor_->setAttribute(Qt::WA_DeleteOnClose, false);
        QObject::connect(editor_, &ThemeEditor::saved, ctx_->qobject(), ctx_->guard([this](const QString& id) { onSaved(id); }));
        QObject::connect(editor_, &QDialog::finished, ctx_->qobject(), ctx_->guard([this](int) {
            if (editor_) editor_->deleteLater();   // zatvoren uređivač se pravi iznova sledeći put
            editor_ = nullptr;
        }));
    }
    editor_->show();
    editor_->raise();
    editor_->activateWindow();
    return editor_;
}

void ThemeCreatorPlugin::onSaved(const QString& themeId) {
    QString name = themeId;
    for (const plugin::ThemeInfo& info : ctx_->themes().list()) {
        if (info.id == themeId) name = info.name;
    }
    ctx_->showStatus(QStringLiteral("Theme “%1” saved — find it in View → Theme").arg(name));
}

void ThemeCreatorPlugin::deactivate() {
    QPointer<ThemeEditor> editor = editor_;
    editor_ = nullptr;
    if (editor) {
        editor->close();   // vraća izabranu temu (closeEvent → endPreview)
        delete editor;     // pre izbacivanja plugina; uređivač koristi kontekst plugina
    }
}

}  // namespace aw::builtin
