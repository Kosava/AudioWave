// cpp/gui/themes/theme.cpp
#include "themes/theme.h"

#include <algorithm>

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>

namespace aw {

namespace {

const QHash<QString, QString>& descriptions() {
    static const QHash<QString, QString> map{
        {QStringLiteral("window"), QStringLiteral("Window background, menu bar and status bar")},
        {QStringLiteral("surface"), QStringLiteral("Lists (playlist, Up Next) and text fields")},
        {QStringLiteral("surface_alt"), QStringLiteral("Every other row in lists")},
        {QStringLiteral("raised"), QStringLiteral("Player bar, column headers, menus and buttons")},
        {QStringLiteral("border"), QStringLiteral("Borders and separators")},
        {QStringLiteral("text"), QStringLiteral("Main text and icons")},
        {QStringLiteral("text_muted"), QStringLiteral("Secondary text: subtitles, times, headers")},
        {QStringLiteral("accent"), QStringLiteral("Highlights: progress bar, focus, active tab")},
        {QStringLiteral("selection"), QStringLiteral("Background of selected rows")},
        {QStringLiteral("selection_text"), QStringLiteral("Text of selected rows")},
        {QStringLiteral("error"), QStringLiteral("Errors")},
        {QStringLiteral("warning"), QStringLiteral("Warnings")},
        {QStringLiteral("success"), QStringLiteral("Success messages")},
        {QStringLiteral("hover"), QStringLiteral("Element under the mouse")},
        {QStringLiteral("pressed"), QStringLiteral("Pressed element")},
        {QStringLiteral("accent_soft"), QStringLiteral("Buttons that are switched on (Shuffle, Repeat)")},
        {QStringLiteral("text_disabled"), QStringLiteral("Disabled controls")},
        {QStringLiteral("groove"), QStringLiteral("Empty part of the progress bar and volume slider")},
        {QStringLiteral("scrollbar"), QStringLiteral("Scroll bar handle")},
        {QStringLiteral("scrollbar_hover"), QStringLiteral("Scroll bar handle under the mouse")},
        {QStringLiteral("tooltip"), QStringLiteral("Tooltip background")},
        {QStringLiteral("playing"), QStringLiteral("The playing track in the playlist")},
        {QStringLiteral("selection_inactive"), QStringLiteral("Selection when the window is not focused")},
        {QStringLiteral("accent_alt"), QStringLiteral("Second color of the progress bar and slider gradient")},
        {QStringLiteral("player_top"), QStringLiteral("Player background, first color of the gradient")},
        {QStringLiteral("player_bottom"), QStringLiteral("Player background, second color of the gradient")},
        {QStringLiteral("title"), QStringLiteral("Track title in the player")},
        {QStringLiteral("player_text"), QStringLiteral("Text, icons and seek bar on the player")},
        {QStringLiteral("on_accent"), QStringLiteral("Icon on the play button")},
        {QStringLiteral("radio"), QStringLiteral("Radio playlist tab and LIVE badge")},
    };
    return map;
}

// Python repr() za kratke vrednosti u porukama o greškama.
QString repr(const QJsonValue& value) {
    if (value.isString()) return QChar(u'\'') + value.toString() + QChar(u'\'');
    if (value.isBool()) return value.toBool() ? QStringLiteral("True") : QStringLiteral("False");
    if (value.isDouble()) {
        const double d = value.toDouble();
        return d == static_cast<double>(static_cast<qint64>(d)) ? QString::number(static_cast<qint64>(d))
                                                                 : QString::number(d);
    }
    if (value.isNull() || value.isUndefined()) return QStringLiteral("None");
    return value.isArray() ? QStringLiteral("[…]") : QStringLiteral("{…}");
}

bool isInteger(const QJsonValue& value) {
    if (!value.isDouble()) return false;
    const double d = value.toDouble();
    return d == static_cast<double>(static_cast<qint64>(d));
}

Rgba accentSoft(const Rgba& raised, const Rgba& accent, const Rgba& text, bool dark) {
    // Blag ton naglaska; kod svetlih naglasaka manje mešanja, da tekst na njemu ostane čitljiv.
    double amount = dark ? 0.30 : 0.22;
    Rgba candidate = mix(raised, accent, amount);
    while (contrast(text, candidate) < 4.6 && amount > 0.08) {
        amount -= 0.02;
        candidate = mix(raised, accent, amount);
    }
    return candidate;
}

Rgba groove(const Rgba& raised, const Rgba& accent, const Rgba& text, bool dark) {
    // Prazan deo progress bara: vidljiv na plejeru, a popunjen deo jasno odvojen od njega.
    double amount = dark ? 0.20 : 0.16;
    Rgba candidate = mix(raised, text, amount);
    while (contrast(accent, candidate) < 3.1 && amount > 0.10) {
        amount -= 0.01;
        candidate = mix(raised, text, amount);
    }
    return candidate;
}

}  // namespace

const QStringList& requiredTokens() {
    static const QStringList tokens{
        QStringLiteral("window"),         // pozadina prozora, menija trake i statusne trake
        QStringLiteral("surface"),        // pozadina lista (plejlista, Up Next) i polja za unos
        QStringLiteral("surface_alt"),    // naizmenični redovi liste
        QStringLiteral("raised"),         // plejer, zaglavlja kolona, meniji, dugmad
        QStringLiteral("border"),         // ivice i razdvajači
        QStringLiteral("text"),           // osnovni tekst i ikone
        QStringLiteral("text_muted"),     // sporedni tekst: podnaslov, vreme, zaglavlja
        QStringLiteral("accent"),         // naglasak: progress bar, fokus, aktivan tab
        QStringLiteral("selection"),      // pozadina selektovanih redova
        QStringLiteral("selection_text"), // tekst selektovanih redova
        QStringLiteral("error"),
        QStringLiteral("warning"),
        QStringLiteral("success"),
    };
    return tokens;
}

const QStringList& derivedTokens() {
    static const QStringList tokens{
        QStringLiteral("hover"),              // pozadina elementa ispod miša
        QStringLiteral("pressed"),            // pozadina pritisnutog elementa
        QStringLiteral("accent_soft"),        // uključena dugmad (Shuffle, Repeat)
        QStringLiteral("text_disabled"),
        QStringLiteral("groove"),             // prazan deo progress bara i klizača jačine
        QStringLiteral("scrollbar"),          // ručica skrol trake
        QStringLiteral("scrollbar_hover"),
        QStringLiteral("tooltip"),            // pozadina oblačića
        QStringLiteral("playing"),            // tekst i ikona pesme koja svira
        QStringLiteral("selection_inactive"), // selekcija kad prozor nije u fokusu
        // Gradijenti (izgled iz PyQt6 verzije); bez zadate vrednosti tema ostaje ravna.
        QStringLiteral("accent_alt"),         // druga boja gradijenta progress bara i klizača
        QStringLiteral("player_top"),         // pozadina plejera, prva boja gradijenta
        QStringLiteral("player_bottom"),      // pozadina plejera, druga boja gradijenta
        QStringLiteral("title"),              // naslov pesme u plejeru
        QStringLiteral("player_text"),        // tekst, ikone i progress bar na plejeru
        QStringLiteral("on_accent"),          // ikona na play dugmetu (preko naglaska)
        QStringLiteral("radio"),              // tab radio plejliste i oznaka LIVE
    };
    return tokens;
}

const QStringList& allTokens() {
    static const QStringList tokens = requiredTokens() + derivedTokens();
    return tokens;
}

QString tokenDescription(const QString& token) { return descriptions().value(token); }

const QList<ContrastRule>& contrastRules() {
    static const QList<ContrastRule> rules = [] {
        QList<ContrastRule> list;
        for (const char* bg : {"window", "surface", "surface_alt", "raised", "hover", "pressed", "accent_soft",
                               "tooltip"}) {
            list.append({QStringLiteral("text"), QString::fromLatin1(bg), 4.5, QStringLiteral("text")});
        }
        for (const char* bg : {"window", "surface", "raised"}) {
            list.append({QStringLiteral("text_muted"), QString::fromLatin1(bg), 4.5, QStringLiteral("secondary text")});
        }
        auto add = [&list](const char* fg, const char* bg, double minimum, const char* purpose) {
            list.append({QString::fromLatin1(fg), QString::fromLatin1(bg), minimum, QString::fromLatin1(purpose)});
        };
        add("selection_text", "selection", 4.5, "selected rows");
        add("selection_text", "selection_inactive", 4.5, "selected rows, window not focused");
        add("playing", "surface", 4.5, "playing track");
        add("playing", "surface_alt", 4.5, "playing track");
        add("accent", "groove", 3.0, "progress bar");
        add("accent", "raised", 3.0, "focus and active tab");
        add("accent", "surface", 3.0, "focus frame");
        add("error", "surface", 3.0, "error text and icons");
        add("warning", "surface", 3.0, "warning text and icons");
        add("text_disabled", "surface", 2.0, "disabled controls stay visible");
        add("groove", "raised", 1.3, "empty progress bar is visible");
        add("selection", "surface", 1.25, "selection differs from background");
        // Plejer sa gradijentom: tekst i ikone na njemu su čitljivi na obe boje gradijenta.
        for (const char* bg : {"player_top", "player_bottom"}) {
            add("player_text", bg, 4.5, "player text, icons and seek bar");
            add("title", bg, 4.5, "track title");
        }
        add("on_accent", "accent", 3.0, "play button icon");
        add("radio", "surface", 3.0, "radio tab and LIVE badge");
        return list;
    }();
    return rules;
}

QStringList Theme::contrastProblems() const {
    QStringList problems;
    for (const ContrastRule& rule : contrastRules()) {
        const Rgba background = colors.value(rule.background);
        const Rgba foreground = flatten(colors.value(rule.foreground), background);
        const double ratio = contrast(foreground, background);
        if (ratio < rule.minimum) {
            problems.append(QStringLiteral("%1 on %2: %3 < %4 (%5)")
                                .arg(rule.foreground, rule.background, QString::number(ratio, 'f', 2),
                                     QString::number(rule.minimum), rule.purpose));
        }
    }
    return problems;
}

QHash<QString, Rgba> deriveColors(const QMap<QString, QString>& authored, bool dark) {
    QHash<QString, Rgba> c;
    for (auto it = authored.cbegin(); it != authored.cend(); ++it) {
        c.insert(it.key(), parseHex(it.value()).value_or(Rgba{}));
    }
    auto pick = [&c](const char* name, const Rgba& value) {
        const QString key = QString::fromLatin1(name);
        return c.contains(key) ? c.value(key) : value;
    };
    const Rgba text = c.value(QStringLiteral("text"));
    const Rgba surface = c.value(QStringLiteral("surface"));
    const Rgba raised = c.value(QStringLiteral("raised"));
    const Rgba window = c.value(QStringLiteral("window"));
    const Rgba accent = c.value(QStringLiteral("accent"));
    const double tint = dark ? 0.08 : 0.06;

    QHash<QString, Rgba> result = c;
    result.insert(QStringLiteral("hover"), pick("hover", mix(surface, text, tint)));
    result.insert(QStringLiteral("pressed"), pick("pressed", mix(surface, text, tint * 2)));
    result.insert(QStringLiteral("accent_soft"), pick("accent_soft", accentSoft(raised, accent, text, dark)));
    result.insert(QStringLiteral("text_disabled"), pick("text_disabled", mix(window, text, 0.42)));
    result.insert(QStringLiteral("groove"), pick("groove", groove(raised, accent, text, dark)));
    result.insert(QStringLiteral("scrollbar"), pick("scrollbar", mix(surface, text, dark ? 0.22 : 0.20)));
    result.insert(QStringLiteral("scrollbar_hover"), pick("scrollbar_hover", mix(surface, text, dark ? 0.36 : 0.34)));
    result.insert(QStringLiteral("tooltip"), pick("tooltip", raised));
    result.insert(QStringLiteral("selection_inactive"),
                  pick("selection_inactive", mix(c.value(QStringLiteral("selection")), surface, 0.25)));
    if (c.contains(QStringLiteral("playing"))) {
        result.insert(QStringLiteral("playing"), c.value(QStringLiteral("playing")));
    } else {
        // Naglasak kao boja pesme koja svira, ali uvek čitljiv na oba tona redova.
        Rgba playing = accent;
        for (const Rgba& background : {surface, c.value(QStringLiteral("surface_alt"))}) {
            playing = ensureContrast(playing, background, 4.5, text);
        }
        result.insert(QStringLiteral("playing"), playing);
    }
    // Gradijenti: bez zadate vrednosti plejer je ravan (raised), a progress bar jednobojan (accent),
    // pa teme napravljene pre ovih tokena izgledaju isto kao do sada.
    const Rgba accentAlt = pick("accent_alt", accent);
    result.insert(QStringLiteral("accent_alt"), accentAlt);
    result.insert(QStringLiteral("player_top"), pick("player_top", raised));
    result.insert(QStringLiteral("player_bottom"), pick("player_bottom", raised));
    const Rgba playerText = pick("player_text", text);
    result.insert(QStringLiteral("player_text"), playerText);
    result.insert(QStringLiteral("title"), pick("title", playerText));
    // Ikona na play dugmetu (gradijent accent_alt → accent): bela ili skoro crna, šta se bolje vidi.
    const Rgba white{255, 255, 255, 255};
    const Rgba ink{17, 17, 17, 255};
    const auto worst = [&](const Rgba& c) { return std::min(contrast(c, accent), contrast(c, accentAlt)); };
    result.insert(QStringLiteral("on_accent"), pick("on_accent", worst(white) >= worst(ink) ? white : ink));
    // Radio plejlista (tab, oznaka LIVE): podrazumevano boja upozorenja, topla i drugačija od naglaska.
    result.insert(QStringLiteral("radio"), pick("radio", c.value(QStringLiteral("warning"))));
    return result;
}

Theme parseTheme(const QJsonValue& document, const QString& where, const ThemeMap* bases, bool builtin,
                 const QString& source) {
    if (!document.isObject()) throw ThemeError(where + QStringLiteral(": expected a JSON object"));
    const QJsonObject object = document.toObject();

    const QJsonValue schema = object.value(QStringLiteral("schema"));
    if (!schema.isUndefined() && !(isInteger(schema) && schema.toInteger() == kThemeSchema) &&
        !(schema.isBool() && schema.toBool())) {
        throw ThemeError(QStringLiteral("%1: unsupported schema %2 (expected %3)")
                             .arg(where, repr(schema)).arg(kThemeSchema));
    }
    auto requireString = [&](const char* key) {
        const QJsonValue value = object.value(QString::fromLatin1(key));
        if (!value.isString()) {
            throw ThemeError(QStringLiteral("%1: '%2' must be a str").arg(where, QString::fromLatin1(key)));
        }
        return value.toString();
    };

    const QString id = requireString("id");
    static const QRegularExpression idPattern(QStringLiteral("^[a-z0-9][a-z0-9_-]{0,63}$"));
    if (!idPattern.match(id).hasMatch()) {
        throw ThemeError(QStringLiteral("%1: id '%2' may contain only a-z, 0-9, '-' and '_'").arg(where, id));
    }
    const QString name = requireString("name").trimmed();
    if (name.isEmpty()) throw ThemeError(where + QStringLiteral(": 'name' must not be empty"));

    QMap<QString, QString> authored;
    std::optional<bool> dark;
    int radius = 6;
    const QJsonValue baseId = object.value(QStringLiteral("base"));
    if (!baseId.isUndefined() && !baseId.isNull()) {
        ThemePtr base;
        if (baseId.isString() && bases != nullptr) base = bases->value(baseId.toString());
        if (!base) throw ThemeError(QStringLiteral("%1: unknown base theme %2").arg(where, repr(baseId)));
        authored = base->authored;
        dark = base->dark;
        radius = base->radius;
    }

    const QJsonValue colorsValue = object.value(QStringLiteral("colors"));
    if (!colorsValue.isUndefined() && !colorsValue.isObject()) {
        throw ThemeError(where + QStringLiteral(": 'colors' must be an object"));
    }
    const QJsonObject colors = colorsValue.toObject();
    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it) {
        if (!allTokens().contains(it.key())) {
            throw ThemeError(QStringLiteral("%1: unknown color token '%2'").arg(where, it.key()));
        }
        if (!it.value().isString() || !isHexColor(it.value().toString())) {
            throw ThemeError(QStringLiteral("%1: color '%2' = %3 is not #rrggbb or #rrggbbaa")
                                 .arg(where, it.key(), repr(it.value())));
        }
        authored.insert(it.key(), it.value().toString());
    }
    QStringList missing;
    for (const QString& token : requiredTokens()) {
        if (!authored.contains(token)) missing.append(token);
    }
    if (!missing.isEmpty()) {
        throw ThemeError(QStringLiteral("%1: missing colors: %2").arg(where, missing.join(QStringLiteral(", "))));
    }

    if (object.contains(QStringLiteral("dark"))) {
        const QJsonValue value = object.value(QStringLiteral("dark"));
        if (!value.isBool()) throw ThemeError(where + QStringLiteral(": 'dark' must be a bool"));
        dark = value.toBool();
    }
    if (!dark) dark = luminance(*parseHex(authored.value(QStringLiteral("window")))) < 0.3;
    if (object.contains(QStringLiteral("radius"))) {
        const QJsonValue value = object.value(QStringLiteral("radius"));
        if (!isInteger(value)) throw ThemeError(where + QStringLiteral(": 'radius' must be a int"));
        radius = static_cast<int>(value.toInteger());
        if (radius < 0 || radius > 12) throw ThemeError(where + QStringLiteral(": 'radius' must be between 0 and 12"));
    }

    Theme theme;
    theme.id = id;
    theme.name = name;
    theme.dark = *dark;
    theme.colors = deriveColors(authored, *dark);
    theme.authored = authored;
    theme.radius = radius;
    theme.builtin = builtin;
    theme.source = source;
    return theme;
}

Theme loadThemeFile(const QString& path, const ThemeMap* bases, bool builtin) {
    const QString fileName = QFileInfo(path).fileName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw ThemeError(QStringLiteral("%1: cannot read (%2)").arg(fileName, file.errorString()));
    }
    const QByteArray data = file.read(4 * 1024 * 1024);
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        const int line = static_cast<int>(data.left(error.offset).count('\n')) + 1;
        throw ThemeError(QStringLiteral("%1: invalid JSON at line %2: %3").arg(fileName).arg(line).arg(error.errorString()));
    }
    const QJsonValue root = document.isObject() ? QJsonValue(document.object()) : QJsonValue(document.array());
    return parseTheme(root, fileName, bases, builtin, path);
}

QJsonObject themeDocument(const Theme& theme) {
    QJsonObject colors;
    for (auto it = theme.authored.cbegin(); it != theme.authored.cend(); ++it) colors.insert(it.key(), it.value());
    return QJsonObject{{QStringLiteral("schema"), kThemeSchema},
                       {QStringLiteral("id"), theme.id},
                       {QStringLiteral("name"), theme.name},
                       {QStringLiteral("dark"), theme.dark},
                       {QStringLiteral("radius"), theme.radius},
                       {QStringLiteral("colors"), colors}};
}

}  // namespace aw
