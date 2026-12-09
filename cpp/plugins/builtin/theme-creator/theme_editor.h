// cpp/plugins/builtin/theme-creator/theme_editor.h
// Prozor uređivača tema.
//
// - „Start from“ bira temu od koje se kreće; korisnička tema se tako i menja (isti fajl).
// - Osnovne boje se uvek zadaju; „Fine-tuning“ boje su podrazumevano automatske (izvode se iz
//   osnovnih, kao u svakoj temi) i mogu se zadati ručno.
// - Svaka izmena se posle kratke pauze prikazuje u celoj aplikaciji (Live preview), a provera
//   čitljivosti odmah javlja teško čitljive parove boja.
// - Cancel ili zatvaranje prozora vraća temu koja je bila izabrana.
#pragma once

#include <functional>

#include <QDialog>
#include <QJsonObject>
#include <QMap>

#include <audiowave/plugin_api.h>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSpinBox;
class QTimer;

namespace aw::builtin {

inline constexpr int kThemePreviewDelayMs = 150;

QString tokenLabel(const QString& token);
// „My  Nord! (v2)“ → "my-nord-v2"
QString themeSlug(const QString& name);

// Jedna boja: dugme sa uzorkom (otvara izbor boje), #rrggbb polje i, za izvedene, „Auto“.
class ColorRow : public QWidget {
    Q_OBJECT

public:
    ColorRow(QString token, const QString& description, bool optional, QWidget* parent = nullptr);

    bool isAuto() const;
    QString value() const { return value_; }
    // Postavlja boju bez signala (učitavanje teme, prikaz izvedene boje). `autoState`: -1 = bez promene.
    void setValue(const QString& value, int autoState = -1);
    // Korisnička izmena (ili automatska popravka): boja postaje zadata i emituje se `changed`.
    void setManual(const QString& value);
    void choose();

    QString token;
    QPushButton* swatch;
    QLineEdit* edit;
    QCheckBox* autoBox = nullptr;

signals:
    void changed();

private:
    void typed(const QString& text);
    void paint();

    QString value_ = QStringLiteral("#000000");
};

class ThemeEditor : public QDialog {
    Q_OBJECT

public:
    using Confirm = std::function<bool(const QString& title, const QString& text)>;

    explicit ThemeEditor(plugin::Themes& themes, QWidget* parent = nullptr, Confirm confirm = {});

    void load(const QString& themeId);
    QString themeId() const;
    QJsonObject document() const;
    void refreshCheck();
    void applyPreview();
    // Pomera boje koje su teško čitljive dok ne prođu proveru; vraća broj promenjenih boja.
    int fixContrast();
    bool save();
    bool deleteTheme();
    // Baca std::runtime_error ako upis ne uspe.
    void exportTo(const QString& path) const;
    void done(int result) override;

    const QList<plugin::ContrastProblem>& problems() const { return problems_; }
    QString error() const { return error_; }

    QComboBox* base;
    QLineEdit* name;
    QCheckBox* dark;
    QSpinBox* radius;
    QMap<QString, ColorRow*> rows;
    QLabel* summary;
    QListWidget* problemList;
    QPushButton* fixButton;
    QCheckBox* live;
    QPushButton* exportButton;
    QPushButton* deleteButton;
    QPushButton* cancelButton;
    QPushButton* saveButton;
    Confirm confirm;
    std::function<void(const QString&)> warn;   // poruka o grešci (testovi je zamenjuju)

signals:
    void saved(const QString& themeId);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    QGroupBox* group(const QString& title, const QStringList& tokens, bool optional);
    void fillBases();
    void changed();
    void liveToggled(bool on);
    void focusProblem(QListWidgetItem* item);
    void exportDialog();

    plugin::Themes& themes_;
    bool loading_ = false;
    QString editingId_;   // korisnička tema koja se menja ("" = nova tema)
    QList<plugin::ContrastProblem> problems_;
    QString error_;
    QTimer* preview_;
};

}  // namespace aw::builtin
