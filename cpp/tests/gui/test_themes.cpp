// cpp/tests/gui/test_themes.cpp
// Teme: ugrađene teme i njihova čitljivost, učitavanje i greške u JSON-u, primena uživo
// (prevod tests/test_themes.py; delovi sa prozorom su u test_main_window).
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QLabel>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QSlider>
#include <QStyle>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>

#include "gui_support.h"
#include "icons.h"
#include "settings/config.h"
#include "themes/colors.h"
#include "themes/theme.h"
#include "themes/theme_manager.h"

using namespace aw;

namespace {

// Osnovne teme C++ verzije (bez gradijenata).
const QStringList kClassicThemes{
    QStringLiteral("Midnight"), QStringLiteral("Arctic Light"), QStringLiteral("Graphite"),
    QStringLiteral("AMOLED Black"), QStringLiteral("Everforest"), QStringLiteral("Catppuccin Mocha"),
    QStringLiteral("Nord"), QStringLiteral("Dracula"), QStringLiteral("Solarized Light"),
    QStringLiteral("Ayu Mirage")};

// Teme prenete iz PyQt6 verzije (sa gradijentima): prvo tamne, zatim svetle.
const QStringList kPortedThemes{
    QStringLiteral("Dark Modern"), QStringLiteral("Ocean"), QStringLiteral("Cyberpunk"),
    QStringLiteral("Retro Wave"), QStringLiteral("Forest"), QStringLiteral("Solarized Dark"),
    QStringLiteral("Galactic Core"), QStringLiteral("Molten Lava"), QStringLiteral("Cyber Neon"),
    QStringLiteral("Deep Ocean"), QStringLiteral("Amethyst Dream"), QStringLiteral("Midnight Obsidian"),
    QStringLiteral("Blood Moon"), QStringLiteral("Quantum Void"), QStringLiteral("Dragon Fire"),
    QStringLiteral("Nebula Storm"), QStringLiteral("Nordic Light"), QStringLiteral("Pastel Dream"),
    QStringLiteral("Mint Fresh"), QStringLiteral("Cotton Candy"), QStringLiteral("Lavender Fields"),
    QStringLiteral("Sunburst Orange"), QStringLiteral("Electric Blue"), QStringLiteral("Hot Pink Blast"),
    QStringLiteral("Lime Explosion"), QStringLiteral("Turquoise Tidal"), QStringLiteral("Coral Reef"),
    QStringLiteral("Golden Hour"), QStringLiteral("Violet Storm"), QStringLiteral("Neon Pulse"),
    QStringLiteral("Sunset Glow"), QStringLiteral("Arctic Aurora"), QStringLiteral("Champagne Sparkle")};

const QStringList kSpecThemes = kClassicThemes + kPortedThemes;

QJsonObject minimal(const QString& id = QStringLiteral("custom"), const QJsonObject& extra = {}) {
    QJsonObject colors;
    for (const QString& token : requiredTokens()) colors.insert(token, QStringLiteral("#202020"));
    colors.insert(QStringLiteral("text"), QStringLiteral("#f0f0f0"));
    colors.insert(QStringLiteral("text_muted"), QStringLiteral("#c0c0c0"));
    colors.insert(QStringLiteral("selection_text"), QStringLiteral("#ffffff"));
    colors.insert(QStringLiteral("accent"), QStringLiteral("#55aaff"));
    for (auto it = extra.begin(); it != extra.end(); ++it) colors.insert(it.key(), it.value());
    QString name = id;
    name[0] = name[0].toUpper();
    return QJsonObject{{QStringLiteral("schema"), 1}, {QStringLiteral("id"), id}, {QStringLiteral("name"), name},
                       {QStringLiteral("colors"), colors}};
}

void writeJson(const QString& path, const QJsonObject& object) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(object).toJson());
}

void writeText(const QString& path, const QByteArray& text) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(text);
}

QString expectError(const QJsonObject& document) {
    try {
        parseTheme(document);
    } catch (const ThemeError& error) {
        return error.message();
    }
    return QStringLiteral("<no error>");
}

}  // namespace

class TestThemes : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> tmp_;
    std::unique_ptr<ThemeManager> themes_;

    ThemeManager& themes() {
        if (!themes_) themes_ = std::make_unique<ThemeManager>(tmp_->filePath(QStringLiteral("assets")),
                                                               tmp_->filePath(QStringLiteral("user-themes")));
        return *themes_;
    }

private slots:
    void init() { tmp_ = std::make_unique<QTemporaryDir>(); }
    void cleanup() {
        themes_.reset();
        qApp->setStyleSheet({});
        qApp->setPalette(qApp->style()->standardPalette());
    }

    // ---- boje ---------------------------------------------------------------
    void colorMath() {
        QCOMPARE(*parseHex(QStringLiteral("#ff8000")), (Rgba{255, 128, 0, 255}));
        QCOMPARE(parseHex(QStringLiteral("#ff800080"))->a, 128);
        QCOMPARE(qRound(contrast(Rgba{0, 0, 0}, Rgba{255, 255, 255}) * 10), 210);
        QCOMPARE(contrast(Rgba{10, 20, 30}, Rgba{10, 20, 30}), 1.0);
        QCOMPARE(mix(Rgba{0, 0, 0}, Rgba{200, 100, 50}, 0.5), (Rgba{100, 50, 25}));
        const Rgba dim = ensureContrast(Rgba{60, 60, 60}, Rgba{30, 30, 30}, 4.5, Rgba{255, 255, 255});
        QVERIFY(contrast(dim, Rgba{30, 30, 30}) >= 4.5);
        QVERIFY(!parseHex(QStringLiteral("red")));
        QCOMPARE((Rgba{1, 2, 3, 4}).css(), QStringLiteral("rgba(1, 2, 3, 4)"));
        QCOMPARE((Rgba{1, 2, 255, 128}).hex(), QStringLiteral("#0102ff80"));
        // Zaokruživanje kao u Pythonu: 0.5 → 0, 2.5 → 2 (na paran broj).
        QCOMPARE(mix(Rgba{0, 0, 0}, Rgba{1, 5, 3}, 0.5), (Rgba{0, 2, 2}));
    }

    // ---- ugrađene teme ------------------------------------------------------
    void allBuiltinThemesFromTheSpec() {
        const ThemeMap themes = loadBuiltinThemes();
        QStringList names;
        for (const QString& id : builtinThemeIds()) names.append(themes.value(id)->name);
        QCOMPARE(names, kSpecThemes);
        QCOMPARE(themes.size(), kSpecThemes.size());
        QCOMPARE(kClassicThemes.size(), 10);
        QCOMPARE(kPortedThemes.size(), 33);
        for (const ThemePtr& theme : themes) {
            QStringList keys = theme->colors.keys();
            keys.sort();
            QStringList all = allTokens();
            all.sort();
            QCOMPARE(keys, all);
            QVERIFY(theme->builtin);
        }
    }

    void builtinThemeIsReadable_data() {
        QTest::addColumn<QString>("id");
        for (const QString& id : builtinThemeIds()) QTest::newRow(qUtf8Printable(id)) << id;
    }
    void builtinThemeIsReadable() {
        QFETCH(QString, id);
        QCOMPARE(loadBuiltinThemes().value(id)->contrastProblems(), QStringList());
    }

    // Izvedene boje su iste kao u Python verziji (fajl je napravljen Python kodom).
    void derivedColorsMatchPythonVersion() {
        QFile file(QStringLiteral(AW_TEST_DATA "/derived_colors.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        const QJsonObject derived = root.value(QStringLiteral("derived")).toObject();
        const QJsonObject documents = root.value(QStringLiteral("documents")).toObject();
        const ThemeMap builtin = loadBuiltinThemes();
        QCOMPARE(derived.size(), 12);
        for (auto it = derived.begin(); it != derived.end(); ++it) {
            Theme theme;
            if (builtin.contains(it.key())) {
                theme = *builtin.value(it.key());
            } else {
                theme = parseTheme(QJsonObject{{QStringLiteral("id"), it.key()}, {QStringLiteral("name"), it.key()},
                                               {QStringLiteral("colors"), documents.value(it.key())}});
            }
            const QJsonObject expected = it.value().toObject();
            QCOMPARE(theme.colors.size(), expected.size());
            for (auto c = expected.begin(); c != expected.end(); ++c) {
                QVERIFY2(theme.hex(c.key()) == c.value().toString(),
                         qUtf8Printable(it.key() + QChar(u' ') + c.key() + QStringLiteral(": ") + theme.hex(c.key()) +
                                        QStringLiteral(" != ") + c.value().toString()));
            }
        }
    }

    void lightAndDarkThemesAreMarked() {
        const ThemeMap themes = loadBuiltinThemes();
        QVERIFY(!themes.value(QStringLiteral("arctic-light"))->dark);
        QVERIFY(!themes.value(QStringLiteral("solarized-light"))->dark);
        QVERIFY(themes.value(QStringLiteral("midnight"))->dark);
        QVERIFY(themes.value(QStringLiteral("amoled-black"))->dark);
        QCOMPARE(themes.value(QStringLiteral("amoled-black"))->hex(QStringLiteral("window")), QStringLiteral("#000000"));
        // prenete teme: 16 tamnih, pa 17 svetlih
        const QStringList ids = builtinThemeIds();
        for (int i = 10; i < ids.size(); ++i) QCOMPARE(themes.value(ids.at(i))->dark, i < 26);
        QVERIFY(themes.value(QStringLiteral("galactic-core"))->dark);
        QVERIFY(!themes.value(QStringLiteral("cotton-candy"))->dark);
    }

    // ---- gradijenti ---------------------------------------------------------
    // Tema bez tokena za gradijent izgleda kao pre: ravan plejer i jednobojan progress bar.
    void gradientTokensDefaultToFlatColors() {
        const Theme theme = parseTheme(minimal());
        QCOMPARE(theme.hex(QStringLiteral("accent_alt")), theme.hex(QStringLiteral("accent")));
        QCOMPARE(theme.hex(QStringLiteral("player_top")), theme.hex(QStringLiteral("raised")));
        QCOMPARE(theme.hex(QStringLiteral("player_bottom")), theme.hex(QStringLiteral("raised")));
        QCOMPARE(theme.hex(QStringLiteral("title")), theme.hex(QStringLiteral("text")));
        const ThemeMap builtin = loadBuiltinThemes();
        for (int i = 0; i < 10; ++i) {
            const ThemePtr classic = builtin.value(builtinThemeIds().at(i));
            QCOMPARE(classic->hex(QStringLiteral("player_top")), classic->hex(QStringLiteral("raised")));
            QCOMPARE(classic->hex(QStringLiteral("accent_alt")), classic->hex(QStringLiteral("accent")));
        }
    }

    void gradientTokensCanBeSet() {
        const Theme theme = parseTheme(minimal(QStringLiteral("custom"),
                                               {{QStringLiteral("accent_alt"), QStringLiteral("#aa00ff")},
                                                {QStringLiteral("player_top"), QStringLiteral("#301050")},
                                                {QStringLiteral("player_bottom"), QStringLiteral("#101020")},
                                                {QStringLiteral("title"), QStringLiteral("#ffd0ff")}}));
        QCOMPARE(theme.hex(QStringLiteral("accent_alt")), QStringLiteral("#aa00ff"));
        QCOMPARE(theme.hex(QStringLiteral("player_top")), QStringLiteral("#301050"));
        QCOMPARE(theme.hex(QStringLiteral("player_bottom")), QStringLiteral("#101020"));
        QCOMPARE(theme.hex(QStringLiteral("title")), QStringLiteral("#ffd0ff"));
        QVERIFY(derivedTokens().contains(QStringLiteral("accent_alt")));
        QVERIFY(!tokenDescription(QStringLiteral("player_top")).isEmpty());
        // nečitljiv naslov na plejeru se prijavljuje
        const Theme bad = parseTheme(minimal(QStringLiteral("custom"), {{QStringLiteral("title"), QStringLiteral("#222222")}}));
        QVERIFY(!bad.contrastProblems().filter(QStringLiteral("title on player_top")).isEmpty());
    }

    void portedThemesHaveGradients() {
        const ThemeMap builtin = loadBuiltinThemes();
        const QStringList ids = builtinThemeIds();
        for (int i = 10; i < ids.size(); ++i) {
            const ThemePtr theme = builtin.value(ids.at(i));
            QVERIFY2(theme->hex(QStringLiteral("player_top")) != theme->hex(QStringLiteral("player_bottom")),
                     qUtf8Printable(theme->id));
            QVERIFY2(theme->hex(QStringLiteral("accent_alt")) != theme->hex(QStringLiteral("accent")),
                     qUtf8Printable(theme->id));
        }
        themes().apply(QStringLiteral("galactic-core"));
        const QString sheet = qApp->styleSheet();
        QVERIFY(sheet.contains(QStringLiteral("qlineargradient")));
        QVERIFY(sheet.contains(themes().current()->hex(QStringLiteral("player_top"))));
        QVERIFY(sheet.contains(themes().current()->hex(QStringLiteral("accent_alt"))));
    }

    // ---- učitavanje i greške ------------------------------------------------
    void derivedTokensCanBeOverridden() {
        const Theme theme = parseTheme(minimal(QStringLiteral("custom"),
                                               {{QStringLiteral("hover"), QStringLiteral("#123456")},
                                                {QStringLiteral("playing"), QStringLiteral("#ffcc00")}}));
        QCOMPARE(theme.hex(QStringLiteral("hover")), QStringLiteral("#123456"));
        QCOMPARE(theme.hex(QStringLiteral("playing")), QStringLiteral("#ffcc00"));
        QVERIFY(theme.dark);   // pozadina #202020 je tamna, iako "dark" nije zadat
    }

    void playingColorIsMadeReadableAutomatically() {
        const Theme theme = parseTheme(minimal(QStringLiteral("custom"), {{QStringLiteral("accent"), QStringLiteral("#303a48")}}));
        QVERIFY(contrast(theme.color(QStringLiteral("playing")), theme.color(QStringLiteral("surface"))) >= 4.5);
    }

    void invalidThemeIsRejectedWithAClearMessage_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("message");
        QTest::newRow("short hex") << QStringLiteral("colors.text") << QJsonValue(QStringLiteral("#fff"))
                                   << QStringLiteral("not #rrggbb");
        QTest::newRow("unknown token") << QStringLiteral("colors.background") << QJsonValue(QStringLiteral("#000000"))
                                       << QStringLiteral("unknown color token");
        QTest::newRow("bad id") << QStringLiteral("id") << QJsonValue(QStringLiteral("Bad Id"))
                                << QStringLiteral("may contain only");
        QTest::newRow("empty name") << QStringLiteral("name") << QJsonValue(QStringLiteral("   "))
                                    << QStringLiteral("must not be empty");
        QTest::newRow("schema") << QStringLiteral("schema") << QJsonValue(2) << QStringLiteral("unsupported schema");
        QTest::newRow("radius") << QStringLiteral("radius") << QJsonValue(40) << QStringLiteral("between 0 and 12");
        QTest::newRow("dark") << QStringLiteral("dark") << QJsonValue(QStringLiteral("yes"))
                              << QStringLiteral("'dark' must be a bool");
        QTest::newRow("base") << QStringLiteral("base") << QJsonValue(QStringLiteral("nope"))
                              << QStringLiteral("unknown base theme");
    }
    void invalidThemeIsRejectedWithAClearMessage() {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, message);
        QJsonObject document = minimal();
        if (key.startsWith(QStringLiteral("colors."))) {
            QJsonObject colors = document.value(QStringLiteral("colors")).toObject();
            colors.insert(key.mid(7), value);
            document.insert(QStringLiteral("colors"), colors);
        } else {
            document.insert(key, value);
        }
        const QString error = expectError(document);
        QVERIFY2(error.contains(message), qUtf8Printable(error));
    }

    void missingColorsAreListed() {
        QJsonObject document = minimal();
        QJsonObject colors = document.value(QStringLiteral("colors")).toObject();
        colors.remove(QStringLiteral("accent"));
        colors.remove(QStringLiteral("error"));
        document.insert(QStringLiteral("colors"), colors);
        QVERIFY(expectError(document).contains(QStringLiteral("missing colors: accent, error")));
    }

    void themeCanExtendABuiltinOne() {
        const QString path = tmp_->filePath(QStringLiteral("violet-nord.json"));
        writeJson(path, {{QStringLiteral("id"), QStringLiteral("violet-nord")},
                         {QStringLiteral("name"), QStringLiteral("Violet Nord")},
                         {QStringLiteral("base"), QStringLiteral("nord")},
                         {QStringLiteral("colors"), QJsonObject{{QStringLiteral("accent"), QStringLiteral("#b48ead")}}}});
        const ThemeMap builtin = loadBuiltinThemes();
        const ThemePtr nord = builtin.value(QStringLiteral("nord"));
        const Theme theme = loadThemeFile(path, &builtin);
        QCOMPARE(theme.hex(QStringLiteral("accent")), QStringLiteral("#b48ead"));
        QCOMPARE(theme.hex(QStringLiteral("window")), nord->hex(QStringLiteral("window")));
        QVERIFY(theme.dark);
        QCOMPARE(theme.radius, nord->radius);
        QVERIFY(theme.hex(QStringLiteral("accent_soft")) != nord->hex(QStringLiteral("accent_soft")));
    }

    // Tema koja nasleđuje prenetu temu nasleđuje i njen gradijent.
    void themeCanExtendAPortedOne() {
        const ThemeMap builtin = loadBuiltinThemes();
        const ThemePtr base = builtin.value(QStringLiteral("blood-moon"));
        const Theme theme = parseTheme(QJsonObject{{QStringLiteral("id"), QStringLiteral("my-moon")},
                                                   {QStringLiteral("name"), QStringLiteral("My Moon")},
                                                   {QStringLiteral("base"), QStringLiteral("blood-moon")},
                                                   {QStringLiteral("colors"), QJsonObject{}}},
                                       QStringLiteral("my-moon"), &builtin);
        QCOMPARE(theme.hex(QStringLiteral("player_top")), base->hex(QStringLiteral("player_top")));
        QCOMPARE(theme.hex(QStringLiteral("accent_alt")), base->hex(QStringLiteral("accent_alt")));
        QCOMPARE(theme.radius, base->radius);
    }

    void brokenJsonReportsLine() {
        const QString path = tmp_->filePath(QStringLiteral("broken.json"));
        writeText(path, "{\"id\": \"x\",\n \"name\": }");
        try {
            loadThemeFile(path);
            QFAIL("no error");
        } catch (const ThemeError& error) {
            QVERIFY2(error.message().contains(QStringLiteral("line 2")), qUtf8Printable(error.message()));
        }
    }

    void themeDocumentRoundTrips() {
        const ThemeMap builtin = loadBuiltinThemes();
        for (const char* id : {"nord", "galactic-core", "hot-pink-blast"}) {
            const ThemePtr theme = builtin.value(QString::fromLatin1(id));
            const Theme again = parseTheme(themeDocument(*theme), QString::fromLatin1(id), nullptr, true);
            QVERIFY2(again == *theme, id);
        }
    }

    // ---- primena ------------------------------------------------------------
    void everyBuiltinStylesheetIsValidQss() {
        test::QtWarnings warnings;
        for (const ThemePtr& theme : themes().themes()) {
            themes().apply(theme->id);
            const QString sheet = qApp->styleSheet();
            QVERIFY(!sheet.contains(QStringLiteral("${")));
            QVERIFY(sheet.contains(theme->hex(QStringLiteral("accent"))));
            // Qt prijavljuje nečitljiv stylesheet tek kad ga primeni na widget.
            QPushButton button(QStringLiteral("x"));
            QComboBox combo;
            QMenu menu;
            QTabBar tabs;
            QSlider slider;
            for (QWidget* w : std::initializer_list<QWidget*>{&button, &combo, &menu, &tabs, &slider}) w->ensurePolished();
        }
        for (const QString& m : test::QtWarnings::messages()) {
            QVERIFY2(!m.contains(QStringLiteral("style"), Qt::CaseInsensitive) &&
                         !m.contains(QStringLiteral("parse"), Qt::CaseInsensitive),
                     qUtf8Printable(m));
        }
    }

    void applyChangesPaletteAndEmits() {
        QSignalSpy spy(&themes(), &ThemeManager::themeChanged);
        const ThemePtr applied = themes().apply(QStringLiteral("nord"));
        QCOMPARE(applied->id, QStringLiteral("nord"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).value<ThemePtr>(), applied);
        const QPalette palette = QApplication::palette();
        QCOMPARE(palette.color(QPalette::Window).name(), applied->hex(QStringLiteral("window")));
        QCOMPARE(palette.color(QPalette::Highlight).name(), applied->hex(QStringLiteral("selection")));
        QCOMPARE(palette.color(QPalette::Inactive, QPalette::Highlight).name(),
                 applied->hex(QStringLiteral("selection_inactive")));
        QCOMPARE(themes().color(QStringLiteral("playing")), QColor(applied->hex(QStringLiteral("playing"))));
        themes().apply(QStringLiteral("arctic-light"));
        QCOMPARE(QApplication::palette().color(QPalette::Base).name(), QStringLiteral("#ffffff"));
    }

    void unknownThemeFallsBackToDefault() {
        QCOMPARE(themes().apply(QStringLiteral("does-not-exist"))->id, kDefaultTheme);
        QCOMPARE(themes().current()->id, kDefaultTheme);
    }

    void assetsAreWrittenAndOldOnesRemoved() {
        themes().apply(QStringLiteral("dracula"));
        QDir assets(themes().assetDir());
        const QStringList dialogFilter{QStringLiteral("dialog-*")};
        QStringList first = assets.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(first.size(), 2);   // ikone teme i ikone dijaloga
        QStringList themeDirs = first.filter(QRegularExpression(QStringLiteral("^dracula-")));
        QCOMPARE(themeDirs.size(), 1);
        QCOMPARE(assets.entryList(dialogFilter, QDir::Dirs), QStringList{first.filter(QStringLiteral("dialog-graphite-")).value(0)});
        QFile check(assets.filePath(themeDirs.at(0) + QStringLiteral("/check.svg")));
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(check.readAll()).count(themes().current()->hex(QStringLiteral("text"))), 1);
        QVERIFY(qApp->styleSheet().contains(assets.filePath(themeDirs.at(0) + QStringLiteral("/chevron_down.svg"))));
        themes().apply(QStringLiteral("arctic-light"));
        const QStringList after = assets.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(after.size(), 2);
        QCOMPARE(after.filter(QRegularExpression(QStringLiteral("^arctic-light-"))).size(), 1);
        QCOMPARE(after.filter(QStringLiteral("dialog-arctic-light-")).size(), 1);
    }

    // ---- dijalozi -------------------------------------------------------------
    // Dijalozi ne prate šarenu temu: tamna tema → Graphite, svetla → Arctic Light.
    void dialogsUseACalmThemeOfTheSameBrightness() {
        themes().apply(QStringLiteral("blood-moon"));
        QCOMPARE(themes().dialogTheme()->id, kDialogDarkTheme);
        QDialog dialog;
        QPushButton button(QStringLiteral("OK"), &dialog);
        QLabel label(QStringLiteral("Text"), &dialog);
        QLabel hint(QStringLiteral("Hint"), &dialog);
        hint.setForegroundRole(QPalette::PlaceholderText);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const ThemePtr graphite = themes().theme(kDialogDarkTheme);
        QCOMPARE(dialog.palette().color(QPalette::Window).name(), graphite->hex(QStringLiteral("window")));
        QCOMPARE(button.palette().color(QPalette::ButtonText).name(), graphite->hex(QStringLiteral("text")));
        // Natpisi nemaju pravilo u stylesheet-u: boju uzimaju iz palete, i to palete dijaloga.
        QCOMPARE(label.palette().color(QPalette::WindowText).name(), graphite->hex(QStringLiteral("text")));
        QCOMPARE(hint.palette().color(QPalette::PlaceholderText).name(), graphite->hex(QStringLiteral("text_muted")));
        // Element dodat posle prikazivanja (npr. stranica Preferences napravljena kasnije).
        auto* late = new QLabel(QStringLiteral("Later"), &dialog);
        late->show();
        QCOMPARE(late->palette().color(QPalette::WindowText).name(), graphite->hex(QStringLiteral("text")));
        QVERIFY(dialog.styleSheet().contains(graphite->hex(QStringLiteral("accent"))));
        QVERIFY(!dialog.styleSheet().contains(themes().current()->hex(QStringLiteral("player_top"))));
        // Glavni prozor i dalje ima boje izabrane teme.
        QCOMPARE(QApplication::palette().color(QPalette::Window).name(), themes().current()->hex(QStringLiteral("window")));

        // Promena teme menja i otvoreni dijalog.
        themes().apply(QStringLiteral("cotton-candy"));
        QCOMPARE(themes().dialogTheme()->id, kDialogLightTheme);
        QCOMPARE(dialog.palette().color(QPalette::Window).name(),
                 themes().theme(kDialogLightTheme)->hex(QStringLiteral("window")));
        QCOMPARE(label.palette().color(QPalette::WindowText).name(), themes().theme(kDialogLightTheme)->hex(QStringLiteral("text")));
        // Obični prozori (ne dijalozi) ostaju u boji teme.
        QWidget plain;
        plain.show();
        QVERIFY(plain.styleSheet().isEmpty());
        QCOMPARE(plain.palette().color(QPalette::Window).name(), themes().current()->hex(QStringLiteral("window")));
    }

    void userThemesAreLoadedAndBrokenOnesReported() {
        QDir folder(themes().userDir());
        QVERIFY(folder.mkpath(QStringLiteral(".")));
        writeJson(folder.filePath(QStringLiteral("sunset.json")),
                  minimal(QStringLiteral("sunset"), {{QStringLiteral("accent"), QStringLiteral("#ff8855")}}));
        writeText(folder.filePath(QStringLiteral("broken.json")), "{");
        writeJson(folder.filePath(QStringLiteral("nord-copy.json")), minimal(QStringLiteral("nord")));
        themes().reload();
        QStringList ids;
        for (const ThemePtr& t : themes().themes()) ids.append(t->id);
        const int builtinCount = static_cast<int>(builtinThemeIds().size());
        QCOMPARE(ids.mid(0, builtinCount), builtinThemeIds());
        QCOMPARE(ids.mid(builtinCount), QStringList{QStringLiteral("sunset")});
        QVERIFY(!themes().theme(QStringLiteral("sunset"))->builtin);
        QCOMPARE(themes().errors().size(), 2);
        QVERIFY(themes().errors().filter(QStringLiteral("broken.json")).size() == 1);
        QVERIFY(themes().errors().filter(QStringLiteral("already used")).size() == 1);
    }

    void editingTheActiveUserThemeAppliesItLive() {
        QDir folder(themes().userDir());
        QVERIFY(folder.mkpath(QStringLiteral(".")));
        const QString path = folder.filePath(QStringLiteral("mine.json"));
        writeJson(path, minimal(QStringLiteral("mine"), {{QStringLiteral("window"), QStringLiteral("#101010")}}));
        themes().reload();
        themes().apply(QStringLiteral("mine"));
        writeJson(path, minimal(QStringLiteral("mine"), {{QStringLiteral("window"), QStringLiteral("#303030")}}));
        themes().reload();
        QCOMPARE(themes().current()->hex(QStringLiteral("window")), QStringLiteral("#303030"));
        QCOMPARE(QApplication::palette().color(QPalette::Window).name(), QStringLiteral("#303030"));
        QFile::remove(path);
        themes().reload();
        QCOMPARE(themes().current()->id, kDefaultTheme);
    }

    void previewDoesNotChangeTheChoice() {
        themes().apply(QStringLiteral("nord"));
        const ThemePtr preview = std::make_shared<Theme>(themes().parse(minimal(QStringLiteral("draft"))));
        themes().preview(preview);
        QVERIFY(themes().previewing());
        QCOMPARE(themes().current()->id, QStringLiteral("draft"));
        QCOMPARE(themes().committed()->id, QStringLiteral("nord"));
        themes().endPreview();
        QVERIFY(!themes().previewing());
        QCOMPARE(themes().current()->id, QStringLiteral("nord"));
    }

    void userThemeCanBeSavedAndDeleted() {
        const ThemePtr saved = themes().saveUserTheme(minimal(QStringLiteral("saved")));
        QCOMPARE(saved->id, QStringLiteral("saved"));
        QVERIFY(QFile::exists(saved->source));
        themes().apply(QStringLiteral("saved"));
        themes().deleteUserTheme(QStringLiteral("saved"));
        QVERIFY(!QFile::exists(saved->source));
        QCOMPARE(themes().current()->id, kDefaultTheme);
        bool refused = false;
        try {
            themes().saveUserTheme(minimal(QStringLiteral("nord")));
        } catch (const ThemeError&) {
            refused = true;
        }
        QVERIFY(refused);
    }

    void stylesheetTemplateRules() {
        const ThemePtr nord = loadBuiltinThemes().value(QStringLiteral("nord"));
        QCOMPARE(renderStylesheet(*nord, QStringLiteral("a { b: $$1; c: ${radius}px; d: $radius_small }"), {}),
                 QStringLiteral("a { b: $1; c: %1px; d: %2 }").arg(nord->radius).arg(nord->radius - 2));
        // Providna boja tokena: ${token@procenat}.
        const Rgba text = nord->color(QStringLiteral("text"));
        QCOMPARE(renderStylesheet(*nord, QStringLiteral("a { b: ${text@40}; c: ${text@100}; }"), {}),
                 QStringLiteral("a { b: rgba(%1, %2, %3, 102); c: rgba(%1, %2, %3, 255); }").arg(text.r).arg(text.g).arg(text.b));
        for (const char* bad : {"${nope}", "${text@}", "${text@140}", "${text@4x}", "${nope@40}", "${text"}) {
            bool failed = false;
            try {
                renderStylesheet(*nord, QString::fromLatin1(bad), {});
            } catch (const ThemeError&) {
                failed = true;
            }
            QVERIFY2(failed, bad);
        }
    }

    // ---- ikone ----------------------------------------------------------------
    void iconsAreColored() {
        IconProvider icons;
        const QIcon icon = icons.icon(QStringLiteral("stop"), QColor(QStringLiteral("#ff0000")), {},
                                      QColor(QStringLiteral("#00ff00")));
        QVERIFY(!icon.isNull());
        QCOMPARE(test::iconColor(icon).name(), QStringLiteral("#ff0000"));
        QCOMPARE(test::iconColor(icon, QIcon::Selected).name(), QStringLiteral("#00ff00"));
        QVERIFY(icons.icon(QStringLiteral("does-not-exist"), Qt::red).isNull());
        QVERIFY(!appIcon().isNull());
    }

    void themeChoiceSurvivesRestart() {
        AppConfig config;
        config.appearance.theme = QStringLiteral("everforest");
        const QString path = tmp_->filePath(QStringLiteral("config.json"));
        saveConfig(path, config);
        QCOMPARE(loadConfig(path).appearance.theme, QStringLiteral("everforest"));
        const QString old = tmp_->filePath(QStringLiteral("old.json"));
        writeText(old, R"({"schema_version": 1, "playback": {"volume": 0.5}})");
        QCOMPARE(loadConfig(old).appearance.theme, QStringLiteral("midnight"));
    }
};

QTEST_MAIN(TestThemes)
#include "test_themes.moc"
