// cpp/gui/dialogs/about_dialog.cpp
#include "dialogs/about_dialog.h"

#include <QDesktopServices>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QVBoxLayout>

namespace aw {

namespace {

constexpr int kIconPx = 80;

QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

}  // namespace

// ======================================================================
// AboutHeader
// ======================================================================

AboutHeader::AboutHeader(QIcon icon, QColor from, QColor to, QColor ink, QString version, QWidget* parent)
    : QWidget(parent), icon_(std::move(icon)), from_(std::move(from)), to_(std::move(to)), ink_(std::move(ink)),
      version_(std::move(version)) {
    setObjectName(QStringLiteral("aboutHeader"));
    setMinimumHeight(sizeHint().height());
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void AboutHeader::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Dijagonalni gradijent (kao „x1:0, y1:0, x2:1, y2:1“ u PyQt6 verziji) i tanka linija ispod.
    QLinearGradient gradient(0, 0, width(), height());
    gradient.setColorAt(0.0, from_);
    gradient.setColorAt(1.0, to_.darker(118));   // malo dublje u donjem desnom uglu, i kad su boje iste
    painter.fillRect(rect(), gradient);
    painter.fillRect(QRect(0, height() - 2, width(), 2), from_.lighter(125));

    // Blagi sjaj iza ikonice, da ikonica u istim bojama ne „nestane“ u pozadini.
    const QPoint center(width() / 2, 28 + kIconPx / 2);
    QRadialGradient glow(center, kIconPx * 0.85);
    glow.setColorAt(0.0, withAlpha(Qt::white, 70));
    glow.setColorAt(1.0, withAlpha(Qt::white, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(center, kIconPx, kIconPx);
    icon_.paint(&painter, QRect(center.x() - kIconPx / 2, 28, kIconPx, kIconPx));

    const QColor ink = ink_;
    QFont nameFont = font();
    nameFont.setPixelSize(24);
    nameFont.setBold(true);
    nameFont.setLetterSpacing(QFont::AbsoluteSpacing, 2);
    painter.setFont(nameFont);
    painter.setPen(ink);
    const int nameTop = 28 + kIconPx + 10;
    const int nameHeight = QFontMetrics(nameFont).height();
    painter.drawText(QRect(0, nameTop, width(), nameHeight), Qt::AlignCenter, QString::fromUtf16(about::kAppName));

    QFont versionFont = font();
    versionFont.setPixelSize(13);
    painter.setFont(versionFont);
    painter.setPen(withAlpha(ink, 205));
    painter.drawText(QRect(0, nameTop + nameHeight + 2, width(), QFontMetrics(versionFont).height()), Qt::AlignCenter,
                     QStringLiteral("Version %1").arg(version_));
}

// ======================================================================
// AboutDialog
// ======================================================================

AboutDialog::AboutDialog(const AboutInfo& info, QWidget* parent, UrlOpener openUrl)
    : QDialog(parent), openUrl_(std::move(openUrl)) {
    if (!openUrl_) openUrl_ = [](const QUrl& url) { QDesktopServices::openUrl(url); };
    setObjectName(QStringLiteral("aboutDialog"));
    setWindowTitle(QStringLiteral("About %1").arg(QString::fromUtf16(about::kAppName)));
    setWindowIcon(info.icon);
    setFixedSize(420, 560);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    header = new AboutHeader(info.icon, info.from, info.to, info.ink, info.version, this);
    layout->addWidget(header);

    auto* content = new QWidget(this);
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(30, 18, 30, 12);
    contentLayout->setSpacing(14);

    description = new QLabel(QString::fromUtf16(about::kDescription), content);
    description->setObjectName(QStringLiteral("descLabel"));
    description->setAlignment(Qt::AlignCenter);
    description->setWordWrap(true);
    contentLayout->addWidget(description);

    // Autor, licenca i autorska prava u uokvirenom polju.
    auto* infoFrame = new QFrame(content);
    infoFrame->setObjectName(QStringLiteral("infoFrame"));
    infoFrame->setFrameShape(QFrame::StyledPanel);
    auto* form = new QFormLayout(infoFrame);
    form->setContentsMargins(15, 12, 15, 12);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(8);
    auto value = [infoFrame](const QString& text) {
        auto* label = new QLabel(text, infoFrame);
        QFont font = label->font();
        font.setWeight(QFont::DemiBold);
        label->setFont(font);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return label;
    };
    authorValue = value(QString::fromUtf16(about::kAuthor));
    licenseValue = value(QString::fromUtf16(about::kLicense));
    copyrightValue = value(QString::fromUtf16(about::kCopyright));
    form->addRow(QStringLiteral("Author:"), authorValue);
    form->addRow(QStringLiteral("License:"), licenseValue);
    form->addRow(QStringLiteral("Copyright:"), copyrightValue);
    contentLayout->addWidget(infoFrame);

    // Linkovi.
    auto* links = new QHBoxLayout;
    links->setSpacing(12);
    githubButton = linkButton(QStringLiteral("GitHub"), QString::fromUtf16(about::kAuthorGithub));
    projectButton = linkButton(QStringLiteral("Project Page"), QString::fromUtf16(about::kProjectUrl));
    links->addWidget(githubButton);
    links->addWidget(projectButton);
    contentLayout->addLayout(links);

    // ☕ Buy Me a Coffee: narandžasto-žuti gradijent kao u PyQt6 verziji (isti u svakoj temi).
    coffeeButton = linkButton(QStringLiteral("☕  Buy Me a Coffee"), QString::fromUtf16(about::kCoffeeUrl));
    coffeeButton->setObjectName(QStringLiteral("coffeeButton"));
    coffeeButton->setToolTip(QStringLiteral("Support the development"));
    coffeeButton->setStyleSheet(QStringLiteral(
        "QPushButton#coffeeButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #FF813F, stop:1 #FFBD39);"
        " border: none; border-radius: 6px; color: white; padding: 10px 24px; font-weight: 600; }"
        "QPushButton#coffeeButton:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #FF9155, stop:1 #FFCA55); }"
        "QPushButton#coffeeButton:pressed { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #E67329, stop:1 #E6A823); }"));
    contentLayout->addWidget(coffeeButton);
    contentLayout->addStretch(1);

    // Tehnologije (i izlaz zvuka, koji je ranije bio u „About“ poruci).
    QString tech = QStringLiteral("Built with C++20 • Qt %1 • FFmpeg • TagLib • miniaudio").arg(QString::fromLatin1(qVersion()));
    if (!info.backend.isEmpty()) tech += QStringLiteral("\nAudio output: %1").arg(info.backend);
    techLabel = new QLabel(tech, content);
    techLabel->setObjectName(QStringLiteral("techLabel"));
    techLabel->setAlignment(Qt::AlignCenter);
    techLabel->setForegroundRole(QPalette::PlaceholderText);
    QFont small = techLabel->font();
    small.setPointSizeF(small.pointSizeF() * 0.88);
    techLabel->setFont(small);
    contentLayout->addWidget(techLabel);
    layout->addWidget(content, 1);

    // Dno: dugme Close na sredini.
    auto* footer = new QFrame(this);
    footer->setObjectName(QStringLiteral("aboutFooter"));
    footer->setFrameShape(QFrame::NoFrame);
    auto* footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(20, 10, 20, 16);
    closeButton = new QPushButton(QStringLiteral("Close"), footer);
    closeButton->setDefault(true);
    closeButton->setMinimumWidth(110);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    footerLayout->addStretch(1);
    footerLayout->addWidget(closeButton);
    footerLayout->addStretch(1);
    layout->addWidget(footer);
    closeButton->setFocus();   // ne GitHub (prvo dugme), da Enter samo zatvori prozor
}

QPushButton* AboutDialog::linkButton(const QString& text, const QString& url) {
    auto* button = new QPushButton(text, this);
    button->setCursor(Qt::PointingHandCursor);
    button->setToolTip(url);
    button->setAutoDefault(false);
    button->setProperty("url", url);
    connect(button, &QPushButton::clicked, this, [this, url] { openUrl_(QUrl(url)); });
    return button;
}

}  // namespace aw
