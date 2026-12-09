// cpp/gui/themes/theme_manager.cpp
#include "themes/theme_manager.h"

#include <algorithm>
#include <cmath>
#include <system_error>

#include <QApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLoggingCategory>

#include "themes/palette.h"
#include "util/atomic_write.h"

namespace aw {

Q_LOGGING_CATEGORY(lcThemes, "audiowave.gui.themes.theme_manager")

namespace {

struct Asset {
    const char* name;
    bool stroke;
    const char* body;
    const char* token;
};

// Ikone za QSS: (naziv fajla, okvir, SVG telo, token boje). Stil isti kao kod ikona aplikacije.
constexpr Asset kAssets[] = {
    {"chevron_down", true, R"(<polyline points="6 9 12 15 18 9"/>)", "text_muted"},
    {"chevron_up", true, R"(<polyline points="6 15 12 9 18 15"/>)", "text_muted"},
    {"chevron_left", true, R"(<polyline points="15 6 9 12 15 18"/>)", "text"},
    {"chevron_right", true, R"(<polyline points="9 6 15 12 9 18"/>)", "text_muted"},
    {"chevron_right_selected", true, R"(<polyline points="9 6 15 12 9 18"/>)", "selection_text"},
    {"check", true, R"(<polyline points="5 12.5 10 17.5 19 7"/>)", "text"},
    {"check_selected", true, R"(<polyline points="5 12.5 10 17.5 19 7"/>)", "selection_text"},
    {"dot", false, R"(<circle cx="12" cy="12" r="4.5"/>)", "text"},
    {"dot_selected", false, R"(<circle cx="12" cy="12" r="4.5"/>)", "selection_text"},
    {"close", true, R"(<line x1="7" y1="7" x2="17" y2="17"/><line x1="17" y1="7" x2="7" y2="17"/>)", "text_muted"},
    {"close_hover", true, R"(<line x1="7" y1="7" x2="17" y2="17"/><line x1="17" y1="7" x2="7" y2="17"/>)", "text"},
    {"float", true,
     R"(<rect x="8" y="4" width="12" height="12" rx="2"/>)"
     R"(<path d="M16 16v2a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2v-8a2 2 0 0 1 2-2h2"/>)",
     "text_muted"},
};

QString assetDocument(const Asset& asset, const QString& color) {
    const QString body = QString::fromUtf8(asset.body);
    if (asset.stroke) {
        return QStringLiteral(
                   R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="%1" )"
                   R"(stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">%2</svg>)")
            .arg(color, body);
    }
    return QStringLiteral(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="%1">%2</svg>)")
        .arg(color, body);
}

QString readResource(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw ThemeError(path + QStringLiteral(": missing from resources"));
    return QString::fromUtf8(file.readAll());
}

bool isIdentStart(QChar c) { return c == u'_' || (c.unicode() < 128 && c.isLetter()); }
bool isIdentChar(QChar c) { return isIdentStart(c) || (c.unicode() < 128 && c.isDigit()); }

}  // namespace

const QStringList& builtinThemeIds() {
    static const QStringList ids{
        // osnovne teme C++ verzije
        QStringLiteral("midnight"), QStringLiteral("arctic-light"), QStringLiteral("graphite"),
        QStringLiteral("amoled-black"), QStringLiteral("everforest"), QStringLiteral("catppuccin-mocha"),
        QStringLiteral("nord"), QStringLiteral("dracula"), QStringLiteral("solarized-light"),
        QStringLiteral("ayu-mirage"),
        // tamne teme prenete iz PyQt6 verzije
        QStringLiteral("dark-modern"), QStringLiteral("ocean"), QStringLiteral("cyberpunk"),
        QStringLiteral("retro-wave"), QStringLiteral("forest"), QStringLiteral("solarized-dark"),
        QStringLiteral("galactic-core"), QStringLiteral("molten-lava"), QStringLiteral("cyber-neon"),
        QStringLiteral("deep-ocean"), QStringLiteral("amethyst-dream"), QStringLiteral("midnight-obsidian"),
        QStringLiteral("blood-moon"), QStringLiteral("quantum-void"), QStringLiteral("dragon-fire"),
        QStringLiteral("nebula-storm"),
        // svetle teme prenete iz PyQt6 verzije
        QStringLiteral("nordic-light"), QStringLiteral("pastel-dream"), QStringLiteral("mint-fresh"),
        QStringLiteral("cotton-candy"), QStringLiteral("lavender-fields"), QStringLiteral("sunburst-orange"),
        QStringLiteral("electric-blue"), QStringLiteral("hot-pink-blast"), QStringLiteral("lime-explosion"),
        QStringLiteral("turquoise-tidal"), QStringLiteral("coral-reef"), QStringLiteral("golden-hour"),
        QStringLiteral("violet-storm"), QStringLiteral("neon-pulse"), QStringLiteral("sunset-glow"),
        QStringLiteral("arctic-aurora"), QStringLiteral("champagne-sparkle"),
    };
    return ids;
}

ThemeMap loadBuiltinThemes() {
    ThemeMap themes;
    for (const QString& id : builtinThemeIds()) {
        const QString path = QStringLiteral(":/themes/%1.json").arg(id);
        auto theme = std::make_shared<Theme>(loadThemeFile(path, nullptr, true));
        theme->source.clear();
        if (theme->id != id) throw ThemeError(QStringLiteral("%1.json: id is '%2'").arg(id, theme->id));
        themes.insert(id, theme);
    }
    return themes;
}

QString renderStylesheet(const Theme& theme, const QString& templateText, const QHash<QString, QString>& assets) {
    QHash<QString, QString> values;
    for (auto it = theme.colors.cbegin(); it != theme.colors.cend(); ++it) values.insert(it.key(), it.value().css());
    values.insert(QStringLiteral("radius"), QString::number(theme.radius));
    values.insert(QStringLiteral("radius_small"), QString::number(std::max(theme.radius - 2, 0)));
    for (auto it = assets.cbegin(); it != assets.cend(); ++it) values.insert(QStringLiteral("icon_") + it.key(), it.value());

    QString out;
    out.reserve(templateText.size() + templateText.size() / 4);
    const qsizetype n = templateText.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar ch = templateText.at(i);
        if (ch != u'$') {
            out.append(ch);
            continue;
        }
        if (i + 1 < n && templateText.at(i + 1) == u'$') {   // $$ → $
            out.append(u'$');
            ++i;
            continue;
        }
        const bool braced = i + 1 < n && templateText.at(i + 1) == u'{';
        qsizetype start = i + (braced ? 2 : 1);
        qsizetype end = start;
        if (end < n && isIdentStart(templateText.at(end))) {
            ++end;
            while (end < n && isIdentChar(templateText.at(end))) ++end;
        }
        if (end == start || (braced && end >= n)) {
            const int line = static_cast<int>(templateText.left(i).count(u'\n')) + 1;
            throw ThemeError(QStringLiteral("base.qss: invalid placeholder in line %1").arg(line));
        }
        const QString key = templateText.mid(start, end - start);
        if (braced && templateText.at(end) == u'@') {
            // ${token@40}: boja tokena sa 40 % neprozirnosti (providna dugmad i trake na plejeru).
            qsizetype digitsEnd = end + 1;
            while (digitsEnd < n && templateText.at(digitsEnd).isDigit()) ++digitsEnd;
            bool ok = false;
            const int percent = templateText.mid(end + 1, digitsEnd - end - 1).toInt(&ok);
            if (!ok || percent < 0 || percent > 100 || digitsEnd >= n || templateText.at(digitsEnd) != u'}') {
                const int line = static_cast<int>(templateText.left(i).count(u'\n')) + 1;
                throw ThemeError(QStringLiteral("base.qss: invalid placeholder in line %1").arg(line));
            }
            if (!theme.colors.contains(key)) throw ThemeError(QStringLiteral("base.qss: unknown placeholder '%1'").arg(key));
            Rgba color = theme.colors.value(key);
            color.a = static_cast<int>(std::lround(color.a * percent / 100.0));
            out.append(QStringLiteral("rgba(%1, %2, %3, %4)").arg(color.r).arg(color.g).arg(color.b).arg(color.a));
            i = digitsEnd;
            continue;
        }
        if (braced && templateText.at(end) != u'}') {
            const int line = static_cast<int>(templateText.left(i).count(u'\n')) + 1;
            throw ThemeError(QStringLiteral("base.qss: invalid placeholder in line %1").arg(line));
        }
        if (!values.contains(key)) throw ThemeError(QStringLiteral("base.qss: unknown placeholder '%1'").arg(key));
        out.append(values.value(key));
        i = braced ? end : end - 1;
    }
    return out;
}

ThemeManager::ThemeManager(QString assetDir, QString userDir, QObject* parent)
    : QObject(parent), assetDir_(std::move(assetDir)), userDir_(std::move(userDir)) {
    template_ = readResource(QStringLiteral(":/themes/base.qss"));
    builtin_ = loadBuiltinThemes();
    reload(false);
    if (QCoreApplication::instance() != nullptr) QCoreApplication::instance()->installEventFilter(this);
}

QList<ThemePtr> ThemeManager::themes() const {
    QList<ThemePtr> list;
    for (const QString& id : builtinThemeIds()) list.append(builtin_.value(id));
    QList<ThemePtr> users = user_.values();
    std::sort(users.begin(), users.end(), [](const ThemePtr& a, const ThemePtr& b) {
        const int order = QString::compare(a->name.toCaseFolded(), b->name.toCaseFolded());
        return order != 0 ? order < 0 : a->id < b->id;
    });
    list.append(users);
    return list;
}

ThemePtr ThemeManager::theme(const QString& id) const {
    if (ThemePtr found = builtin_.value(id)) return found;
    return user_.value(id);
}

void ThemeManager::reload(bool reapply) {
    user_.clear();
    errors_.clear();
    if (!userDir_.isEmpty() && QFileInfo(userDir_).isDir()) {
        QDir dir(userDir_);
        const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        for (const QString& name : files) {
            Theme theme;
            try {
                theme = loadThemeFile(dir.filePath(name), &builtin_);
            } catch (const ThemeError& error) {
                errors_.append(error.message());
                qCWarning(lcThemes, "theme skipped: %s", qUtf8Printable(error.message()));
                continue;
            }
            if (builtin_.contains(theme.id) || user_.contains(theme.id)) {
                const QString message = QStringLiteral("%1: theme id '%2' is already used").arg(name, theme.id);
                errors_.append(message);
                qCWarning(lcThemes, "theme skipped: %s", qUtf8Printable(message));
                continue;
            }
            for (const QString& problem : theme.contrastProblems()) {
                qCInfo(lcThemes, "theme %s: low contrast: %s", qUtf8Printable(theme.id), qUtf8Printable(problem));
            }
            const QString id = theme.id;   // ključ pre premeštanja (redosled argumenata nije određen)
            user_.insert(id, std::make_shared<Theme>(std::move(theme)));
        }
    }
    const ThemePtr current = committed_;
    if (reapply && current && !current->builtin) {
        const ThemePtr fresh = user_.value(current->id);
        if (previewing()) {   // uređivač tema prikazuje pregled: samo zapamti novu verziju
            committed_ = fresh ? fresh : builtin_.value(kDefaultTheme);
        } else if (!fresh) {
            qCWarning(lcThemes, "active theme '%s' was removed; using %s", qUtf8Printable(current->id),
                      qUtf8Printable(kDefaultTheme));
            apply(kDefaultTheme);
        } else if (*fresh != *current) {
            apply(fresh->id);
        }
    }
}

ThemePtr ThemeManager::apply(const QString& id) {
    ThemePtr chosen = theme(id);
    if (!chosen) {
        qCWarning(lcThemes, "unknown theme '%s'; using %s", qUtf8Printable(id), qUtf8Printable(kDefaultTheme));
        chosen = builtin_.value(kDefaultTheme);
    }
    committed_ = chosen;
    show(chosen);
    qCInfo(lcThemes, "theme: %s", qUtf8Printable(chosen->name));
    return chosen;
}

void ThemeManager::preview(const ThemePtr& theme) {
    if (theme) show(theme);
}

void ThemeManager::endPreview() {
    if (previewing()) show(committed_ ? committed_ : builtin_.value(kDefaultTheme));
}

void ThemeManager::show(const ThemePtr& theme) {
    const QHash<QString, QString> assets = writeAssets(*theme);
    styleSheet_ = renderStylesheet(*theme, template_, assets);

    // Dijalozi: mirna tema iste svetline (vidi theme_manager.h).
    dialogTheme_ = builtin_.value(theme->dark ? kDialogDarkTheme : kDialogLightTheme);
    const QHash<QString, QString> dialogAssets = writeAssets(*dialogTheme_, QStringLiteral("dialog-"));
    dialogStyleSheet_ = renderStylesheet(*dialogTheme_, template_, dialogAssets);
    dialogPalette_ = buildPalette(*dialogTheme_);
    dialogKey_ = QString::fromLatin1(QCryptographicHash::hash(dialogStyleSheet_.toUtf8(), QCryptographicHash::Sha1).toHex());
    QStringList keep;
    if (!assets.isEmpty()) keep.append(QFileInfo(assets.cbegin().value()).absolutePath());
    if (!dialogAssets.isEmpty()) keep.append(QFileInfo(dialogAssets.cbegin().value()).absolutePath());
    removeStaleAssets(keep);

    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
        app->setPalette(buildPalette(*theme));
        app->setStyleSheet(styleSheet_);
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (qobject_cast<QDialog*>(widget) != nullptr) styleDialog(widget);
        }
    }
    current_ = theme;
    emit themeChanged(theme);
}

namespace {

// Paleta dijaloga za element unutar njega. Qt elementima u prozoru sa sopstvenim stylesheet-om
// daje paletu aplikacije (šarena tema), pa se paleta dijaloga postavlja svakom elementu posebno.
// Elementi koji su sami izabrali paletu (WA_SetPalette, a ne mi) se ne diraju.
void applyDialogPalette(QWidget* widget, const QPalette& palette) {
    if (widget->testAttribute(Qt::WA_SetPalette) && !widget->property("awDialogPalette").toBool()) return;
    widget->setPalette(palette);
    widget->setProperty("awDialogPalette", true);
}

}  // namespace

void ThemeManager::styleDialog(QWidget* dialog) const {
    if (dialog == nullptr || dialogStyleSheet_.isEmpty()) return;
    if (dialog->property("awDialogTheme").toString() == dialogKey_) return;
    dialog->setProperty("awDialogTheme", dialogKey_);
    dialog->setPalette(dialogPalette_);
    dialog->setStyleSheet(dialogStyleSheet_);
    const QList<QWidget*> children = dialog->findChildren<QWidget*>();
    for (QWidget* child : children) {
        if (!child->isWindow()) applyDialogPalette(child, dialogPalette_);
    }
}

bool ThemeManager::eventFilter(QObject* watched, QEvent* event) {
    // Svaki dijalog (i iz pluginova, i QMessageBox/QFileDialog) dobija temu dijaloga pre prikazivanja;
    // elementi koji se u njemu naprave kasnije dobijaju paletu dijaloga pri prvom prikazivanju.
    if (!watched->isWidgetType()) return QObject::eventFilter(watched, event);
    auto* widget = static_cast<QWidget*>(watched);
    if (event->type() == QEvent::Show && widget->isWindow() && qobject_cast<QDialog*>(widget) != nullptr) {
        styleDialog(widget);
    } else if (event->type() == QEvent::Polish && !widget->isWindow() && !dialogKey_.isEmpty()) {
        QWidget* window = widget->window();
        if (window != widget && window->property("awDialogTheme").toString() == dialogKey_) {
            applyDialogPalette(widget, dialogPalette_);
        }
    }
    return QObject::eventFilter(watched, event);
}

Theme ThemeManager::parse(const QJsonValue& document, const QString& where) const {
    return parseTheme(document, where, &builtin_);
}

ThemePtr ThemeManager::saveUserTheme(const QJsonValue& document) {
    if (userDir_.isEmpty()) throw ThemeError(QStringLiteral("no themes folder is configured"));
    const Theme parsed = parse(document);
    if (builtin_.contains(parsed.id)) {
        throw ThemeError(QStringLiteral("'%1' is a built-in theme; choose another name").arg(parsed.id));
    }
    const ThemePtr existing = user_.value(parsed.id);
    const QString target = existing && !existing->source.isEmpty()
                               ? existing->source
                               : QDir(userDir_).filePath(parsed.id + QStringLiteral(".json"));
    QDir().mkpath(userDir_);
    const QByteArray json = QJsonDocument(themeDocument(parsed)).toJson(QJsonDocument::Indented);
    try {
        atomicWriteBytes(target, json);
    } catch (const std::system_error& error) {
        throw ThemeError(QStringLiteral("cannot write %1: %2").arg(target, QString::fromLocal8Bit(error.what())));
    }
    reload(false);
    const ThemePtr saved = user_.value(parsed.id);
    if (!saved) {
        throw ThemeError(errors_.isEmpty() ? QStringLiteral("the saved theme could not be loaded again")
                                           : errors_.join(QStringLiteral("; ")));
    }
    return saved;
}

void ThemeManager::deleteUserTheme(const QString& id) {
    const ThemePtr found = user_.value(id);
    if (!found) throw ThemeError(QStringLiteral("'%1' is not a user theme").arg(id));
    if (!found->source.isEmpty()) QFile::remove(found->source);
    const bool wasActive = committed_ && committed_->id == id;
    reload(false);
    if (wasActive) apply(kDefaultTheme);
}

QColor ThemeManager::color(const QString& token) const {
    const ThemePtr theme = current_ ? current_ : builtin_.value(kDefaultTheme);
    return theme->color(token).toQColor();
}

QHash<QString, QString> ThemeManager::writeAssets(const Theme& theme, const QString& prefix) {
    // Naziv foldera sadrži otisak boja, pa izmenjena tema dobija nove fajlove (QSS kešira slike po putanji).
    QList<std::pair<QString, QString>> documents;
    QByteArray all;
    for (const Asset& asset : kAssets) {
        const QString color = theme.color(QString::fromLatin1(asset.token)).hex().left(7);
        const QString document = assetDocument(asset, color);
        documents.append({QString::fromLatin1(asset.name), document});
        all += document.toUtf8();
    }
    const QString digest =
        QString::fromLatin1(QCryptographicHash::hash(all, QCryptographicHash::Sha1).toHex().left(10));
    const QString directory = QDir(assetDir_).filePath(prefix + theme.id + QChar(u'-') + digest);
    QHash<QString, QString> paths;
    for (const auto& [name, document] : documents) {
        paths.insert(name, directory + QChar(u'/') + name + QStringLiteral(".svg"));
    }
    try {
        if (!QFileInfo(directory).isDir()) {
            if (!QDir().mkpath(directory)) {
                throw std::system_error(std::make_error_code(std::errc::permission_denied));
            }
            for (const auto& [name, document] : documents) atomicWriteText(paths.value(name), document);
        }
    } catch (const std::system_error& error) {
        qCCritical(lcThemes, "theme icons cannot be written to %s: %s", qUtf8Printable(directory), error.what());
    }
    return paths;
}

void ThemeManager::removeStaleAssets(const QStringList& keep) {
    QStringList kept;
    for (const QString& path : keep) kept.append(QFileInfo(path).absoluteFilePath());
    QDir dir(assetDir_);
    const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& info : entries) {
        if (!kept.contains(info.absoluteFilePath())) QDir(info.absoluteFilePath()).removeRecursively();
    }
}

}  // namespace aw
