// cpp/tests/gui/test_theme_creator.cpp
// Theme Creator: računanje boja, ThemesAPI za pluginove (pregled, čuvanje, brisanje), automatska
// popravka čitljivosti i ceo uređivač u prozoru. Prevod tests/test_theme_creator.py.
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QStatusBar>
#include <QStyle>
#include <QTemporaryDir>
#include <QTest>

#include "gui_support.h"
#include "dialogs/preferences_dialog.h"
#include "main_window.h"
#include "plugins/plugin_manager.h"
#include "test_support.h"
#include "theme-creator/colormath.h"
#include "theme-creator/theme_creator_plugin.h"

using namespace aw;
using namespace aw::builtin;
using namespace aw::test;

namespace {

struct Rig {
    Rig() : themes(tmp.filePath(QStringLiteral("assets")), tmp.filePath(QStringLiteral("user-themes"))) {
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 20);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("My Music"))});
        themes.apply(QStringLiteral("graphite"));
        config.appearance.theme = QStringLiteral("graphite");
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.themes = &themes;
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), &themes, tmp.filePath(QStringLiteral("plugin-data")), tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString());
        window->attachPlugins(plugins.get());
        window->show();
        plugins->start();
    }
    ~Rig() {
        plugins.reset();
        window.reset();
        controller->shutdown();
        qApp->setStyleSheet({});
        qApp->setPalette(qApp->style()->standardPalette());
    }
    ThemeCreatorPlugin* plugin() const { return dynamic_cast<ThemeCreatorPlugin*>(plugins->instance(QStringLiteral("theme-creator"))); }
    QAction* menuAction(const QString& text) const {
        for (QAction* a : window->pluginsMenu->actions()) {
            if (a->text() == text) return a;
        }
        return nullptr;
    }
    ThemeEditor* openEditor() {
        menuAction(QStringLiteral("Theme Creator…"))->trigger();
        ThemeEditor* editor = plugin()->editor();
        if (editor == nullptr || !editor->isVisible()) qWarning("editor not visible");
        return editor;
    }

    QTemporaryDir tmp;
    ThemeManager themes;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<PluginManager> plugins;
};

}  // namespace

class TestThemeCreator : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    void colorMathFix() {
        using namespace colormath;
        QCOMPARE(std::round(contrast(QStringLiteral("#000000"), QStringLiteral("#ffffff")) * 10) / 10, 21.0);
        const QString fixed = readable(QStringLiteral("#555555"), QStringLiteral("#202020"), 4.5);
        QVERIFY(contrast(fixed, QStringLiteral("#202020")) >= 4.5 && fixed != u"#555555");
        QCOMPARE(readable(QStringLiteral("#eeeeee"), QStringLiteral("#202020"), 4.5), QStringLiteral("#eeeeee"));   // već čitljivo
        const QString light = readable(QStringLiteral("#bbbbbb"), QStringLiteral("#ffffff"), 4.5);
        QVERIFY(contrast(light, QStringLiteral("#ffffff")) >= 4.5 && rgb(light)[0] < 0xbb);   // na svetloj pozadini tamni
        QVERIFY(readable(QStringLiteral("#55555580"), QStringLiteral("#202020"), 4.5).endsWith(QStringLiteral("80")));   // providnost ostaje
        QCOMPARE(themeSlug(QStringLiteral("My  Nord! (v2)")), QStringLiteral("my-nord-v2"));
        // Isti rezultat kao Python verzija (zaokruživanje na paran broj).
        QCOMPARE(fixed, QStringLiteral("#888888"));
    }

    void themesApiForPlugins() {
        Rig rig;
        plugin::Themes& api = rig.plugins->record(QStringLiteral("theme-creator"))->context->themes();
        QVERIFY(api.available());
        QCOMPARE(api.selectedId(), QStringLiteral("graphite"));
        QVERIFY(api.requiredTokens().contains(QStringLiteral("accent")));
        QVERIFY(api.optionalTokens().contains(QStringLiteral("hover")));
        QVERIFY(!api.describe(QStringLiteral("window")).isEmpty());
        QJsonObject document{{QStringLiteral("schema"), 1}, {QStringLiteral("id"), QStringLiteral("my-nord")},
                             {QStringLiteral("name"), QStringLiteral("My Nord")}, {QStringLiteral("base"), QStringLiteral("nord")},
                             {QStringLiteral("colors"), QJsonObject{{QStringLiteral("accent"), QStringLiteral("#b48ead")}}}};
        const auto [info, problems] = api.check(document);
        QCOMPARE(info.colors.value(QStringLiteral("accent")), QStringLiteral("#b48ead"));
        for (const plugin::ContrastProblem& p : problems) QVERIFY(p.ratio < p.minimum && !p.purpose.isEmpty());
        try {
            api.check(QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}, {QStringLiteral("name"), QStringLiteral("X")},
                                  {QStringLiteral("colors"), QJsonObject{{QStringLiteral("accent"), QStringLiteral("red")}}}});
            QFAIL("PluginError expected");
        } catch (const plugin::PluginError&) {
        }
        api.preview(document);
        QVERIFY(api.previewing() && rig.themes.current()->id == u"my-nord");
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("graphite"));   // pregled se ne pamti
        const plugin::ThemeInfo saved = api.save(document);
        QCOMPARE(saved.id, QStringLiteral("my-nord"));
        QVERIFY(!saved.builtin && !api.previewing());
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("my-nord"));
        QCOMPARE(api.document(QStringLiteral("my-nord")).value(u"name").toString(), QStringLiteral("My Nord"));
        api.deleteTheme(QStringLiteral("my-nord"));
        QCOMPARE(rig.themes.current()->id, QStringLiteral("midnight"));
        try {
            api.deleteTheme(QStringLiteral("nord"));
            QFAIL("PluginError expected");
        } catch (const plugin::PluginError&) {
        }
        // Pregled koji je plugin pokrenuo završava se sa pluginom.
        api.preview(document);
        rig.plugins->setEnabled(QStringLiteral("theme-creator"), false);
        QVERIFY(!rig.themes.previewing());
    }

    void editorLivePreviewCancelRestores() {
        Rig rig;
        QCOMPARE(rig.plugins->record(QStringLiteral("theme-creator"))->status, PluginStatus::Active);
        ThemeEditor* editor = rig.openEditor();
        QVERIFY(editor != nullptr);
        QCOMPARE(editor->base->currentData().toString(), QStringLiteral("graphite"));
        QCOMPARE(editor->name->text(), QStringLiteral("Graphite Custom"));
        QCOMPARE(editor->themeId(), QStringLiteral("graphite-custom"));
        QVERIFY(!editor->deleteButton->isEnabled());
        QVERIFY(editor->rows.value(QStringLiteral("hover"))->isAuto());
        QVERIFY(!editor->rows.value(QStringLiteral("hover"))->edit->isEnabled());
        QVERIFY2(editor->summary->text().startsWith(QStringLiteral("✓")), qUtf8Printable(editor->summary->text()));

        QLineEdit* accent = editor->rows.value(QStringLiteral("accent"))->edit;
        accent->clear();
        QTest::keyClicks(accent, QStringLiteral("#ff00aa"));
        QVERIFY(waitUntil([&] { return rig.themes.previewing(); }, 2000));
        QCOMPARE(rig.themes.current()->hex(QStringLiteral("accent")).left(7), QStringLiteral("#ff00aa"));
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("graphite"));   // pregled se ne pamti kao izbor
        // izvedena boja prati osnovnu
        const QString before = editor->rows.value(QStringLiteral("accent_soft"))->value();
        editor->rows.value(QStringLiteral("accent"))->setManual(QStringLiteral("#00c0ff"));
        QVERIFY(editor->rows.value(QStringLiteral("accent_soft"))->value() != before);

        editor->cancelButton->click();
        QVERIFY(!editor->isVisible() && !rig.themes.previewing());
        QCOMPARE(rig.themes.current()->id, QStringLiteral("graphite"));
        QVERIFY(waitUntil([&] { return rig.plugin()->editor() == nullptr; }, 1000));
    }

    void editorReadabilityFixAndSave() {
        Rig rig;
        ThemeEditor* editor = rig.openEditor();
        editor->name->setText(QStringLiteral("Low Contrast"));
        emit editor->name->textEdited(QStringLiteral("Low Contrast"));
        editor->rows.value(QStringLiteral("text_muted"))->setManual(editor->rows.value(QStringLiteral("raised"))->value());   // nevidljiv
        editor->rows.value(QStringLiteral("playing"))->setManual(QStringLiteral("#3a3a3a"));
        QVERIFY(!editor->problems().isEmpty() && editor->fixButton->isEnabled());
        QSet<QString> tokens;
        for (const plugin::ContrastProblem& p : editor->problems()) tokens.insert(p.foreground);
        QVERIFY(tokens.contains(QStringLiteral("text_muted")) && tokens.contains(QStringLiteral("playing")));
        QVERIFY(editor->problemList->count() >= 2);
        QVERIFY(editor->problemList->item(0)->text().contains(QStringLiteral(" : 1, needs ")));
        const int changed = editor->fixContrast();
        QVERIFY(changed >= 2);
        QVERIFY(editor->problems().isEmpty());
        QVERIFY(editor->summary->text().startsWith(QStringLiteral("✓")));
        QVERIFY(!editor->rows.value(QStringLiteral("playing"))->isAuto());

        const QString exported = rig.tmp.filePath(QStringLiteral("exported.json"));
        editor->exportTo(exported);
        const QJsonObject doc = QJsonDocument::fromJson(readText(exported).toUtf8()).object();
        QCOMPARE(doc.value(u"id").toString(), QStringLiteral("low-contrast"));
        QVERIFY(doc.value(u"colors").toObject().contains(u"playing"));

        QVERIFY(editor->save());
        QCOMPARE(rig.themes.current()->id, QStringLiteral("low-contrast"));
        QVERIFY(!rig.themes.previewing());
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("low-contrast"));
        QVERIFY(QFileInfo(rig.themes.userDir() + QStringLiteral("/low-contrast.json")).isFile());
        QCOMPARE(rig.window->statusBar()->currentMessage(), QStringLiteral("Theme “Low Contrast” saved — find it in View → Theme"));
        emit rig.window->themeMenu->aboutToShow();
        QStringList menu;
        for (const QAction* a : rig.window->themeMenu->actions()) menu.append(a->text());
        QVERIFY2(menu.join(u'|').contains(QStringLiteral("Low Contrast")), qUtf8Printable(menu.join(u'|')));

        // ponovo otvoren: menja se ista tema; ime koje već postoji traži potvrdu
        QVERIFY(waitUntil([&] { return rig.plugin()->editor() == nullptr; }, 1000));
        editor = rig.openEditor();
        QCOMPARE(editor->base->currentData().toString(), QStringLiteral("low-contrast"));
        QCOMPARE(editor->name->text(), QStringLiteral("Low Contrast"));
        QVERIFY(editor->deleteButton->isEnabled());
        QCOMPARE(editor->themeId(), QStringLiteral("low-contrast"));
        editor->rows.value(QStringLiteral("accent"))->setManual(QStringLiteral("#e0a030"));
        QVERIFY(editor->save());
        QCOMPARE(QDir(rig.themes.userDir()).entryList({QStringLiteral("*.json")}), QStringList{QStringLiteral("low-contrast.json")});

        QVERIFY(waitUntil([&] { return rig.plugin()->editor() == nullptr; }, 1000));
        editor = rig.openEditor();
        editor->base->setCurrentIndex(editor->base->findData(QStringLiteral("nord")));
        editor->name->setText(QStringLiteral("Low Contrast"));
        QStringList asked;
        editor->confirm = [&asked](const QString& title, const QString&) {
            asked.append(title);
            return false;
        };
        QVERIFY(!editor->save());
        QCOMPARE(asked, QStringList{QStringLiteral("Replace Theme")});
        editor->confirm = [](const QString&, const QString&) { return true; };
        editor->base->setCurrentIndex(editor->base->findData(QStringLiteral("low-contrast")));
        QVERIFY(editor->deleteTheme());
        QVERIFY(!rig.themes.theme(QStringLiteral("low-contrast")));
        QCOMPARE(rig.themes.current()->id, QStringLiteral("midnight"));
        // ime ugrađene teme se ne može uzeti
        QString warning;
        editor->warn = [&warning](const QString& text) { warning = text; };
        editor->name->setText(QStringLiteral("Nord"));
        QVERIFY(!editor->save());
        QVERIFY(warning.contains(QStringLiteral("built-in")));
        editor->close();
    }

    void invalidInputAndDisableEndsPreview() {
        Rig rig;
        ThemeEditor* editor = rig.openEditor();
        editor->name->setText(QString());
        emit editor->name->textEdited(QString());
        QVERIFY(!editor->saveButton->isEnabled());
        editor->name->setText(QStringLiteral("Ok"));
        emit editor->name->textEdited(QStringLiteral("Ok"));
        ColorRow* text = editor->rows.value(QStringLiteral("text"));
        text->edit->setText(QStringLiteral("#12"));   // nedovršen unos se ignoriše
        emit text->edit->textEdited(QStringLiteral("#12"));
        QVERIFY(text->value() != u"#12");
        editor->rows.value(QStringLiteral("accent"))->setManual(QStringLiteral("#123456"));
        QVERIFY(waitUntil([&] { return rig.themes.previewing(); }, 2000));
        rig.plugins->setEnabled(QStringLiteral("theme-creator"), false);
        QVERIFY(!rig.themes.previewing());
        QCOMPARE(rig.themes.current()->id, QStringLiteral("graphite"));
        QVERIFY(rig.menuAction(QStringLiteral("Theme Creator…")) == nullptr);
        QCOMPARE(rig.plugins->record(QStringLiteral("theme-creator"))->lastError, QString());
    }

    void preferencesButtonOpensTheEditor() {
        Rig rig;
        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("appearance"));
        prefs->themeCreator->click();
        QVERIFY(rig.plugin()->editor() != nullptr && rig.plugin()->editor()->isVisible());
        rig.plugin()->editor()->close();
        rig.plugins->setEnabled(QStringLiteral("theme-creator"), false);
        prefs->themeCreator->click();   // bez plugina: stranica Plugins
        QCOMPARE(prefs->currentPage(), QStringLiteral("plugins"));
    }
};

QTEST_MAIN(TestThemeCreator)
#include "test_theme_creator.moc"
