// cpp/plugins/builtin/mini-player/mini_player.cpp
#include "mini-player/mini_player.h"

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegion>
#include <QScreen>
#include <QVBoxLayout>
#include <QWindow>

#if defined(AW_HAVE_XCB) && QT_CONFIG(xcb)
#include <cstdlib>

#include <QtGui/qguiapplication_platform.h>
#include <xcb/xcb.h>
#define AW_CHECK_X11_COMPOSITOR 1
#endif

#include "main_window.h"
#include "player/track_text.h"
#include "util/time_format.h"

namespace aw::builtin {

namespace {

constexpr int kCoverSize = 72;
constexpr int kRadius = 24;
constexpr int kSeekHeight = 26;

QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

QString shapeName(SeekSlider::Shape shape) {
    switch (shape) {
        case SeekSlider::Shape::Line: return QStringLiteral("line");
        case SeekSlider::Shape::Bars: return QStringLiteral("bars");
        case SeekSlider::Shape::Mirror: break;
    }
    return QStringLiteral("mirror");
}

// Omot zaobljenih ivica; bez omota — nota na podlozi u boji teme.
QPixmap roundedCover(const QImage& image, const MiniColors& colors, qreal ratio) {
    const int px = static_cast<int>(kCoverSize * ratio);
    QPixmap pixmap(px, px);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, px, px), 16 * ratio, 16 * ratio);
    painter.setClipPath(clip);
    if (image.isNull()) {
        painter.fillRect(QRectF(0, 0, px, px), colors.raised);
        // Dve osmine sa gredom.
        const qreal u = px / 72.0;
        QColor note = colors.muted;
        note.setAlpha(170);
        painter.setPen(Qt::NoPen);
        painter.setBrush(note);
        painter.drawEllipse(QPointF(28 * u, 48 * u), 7 * u, 5.5 * u);
        painter.drawEllipse(QPointF(48 * u, 44 * u), 7 * u, 5.5 * u);
        painter.drawRect(QRectF(33.5 * u, 22 * u, 2.6 * u, 26 * u));
        painter.drawRect(QRectF(53.5 * u, 18 * u, 2.6 * u, 26 * u));
        QPainterPath beam;
        beam.moveTo(33.5 * u, 22 * u);
        beam.lineTo(56.1 * u, 18 * u);
        beam.lineTo(56.1 * u, 24 * u);
        beam.lineTo(33.5 * u, 28 * u);
        beam.closeSubpath();
        painter.drawPath(beam);
    } else {
        // Popuni kvadrat (isecanje viška), kao object-fit: cover.
        const QImage scaled = image.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        painter.drawImage(QPoint((px - scaled.width()) / 2, (px - scaled.height()) / 2), scaled);
    }
    painter.end();
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

// Da li radna površina iscrtava providne prozore (kompozitor). Na Waylandu, Windowsu i macOS-u
// uvek; na X11 samo kad radi kompozitor (picom, xcompmgr, kompozitor u KWin/Xfwm…), što se vidi po
// vlasniku selekcije _NET_WM_CM_S<ekran>.
bool desktopIsComposited() {
#ifdef AW_CHECK_X11_COMPOSITOR
    if (QGuiApplication::platformName() != u"xcb") return true;
    auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
    xcb_connection_t* connection = x11 != nullptr ? x11->connection() : nullptr;
    if (connection == nullptr) return true;
    int screen = 0;
    const QByteArray display = qgetenv("DISPLAY");
    const qsizetype dot = display.lastIndexOf('.');
    if (dot > display.lastIndexOf(':')) screen = display.mid(dot + 1).toInt();
    const QByteArray name = QByteArrayLiteral("_NET_WM_CM_S") + QByteArray::number(screen);
    xcb_intern_atom_reply_t* atom = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, static_cast<uint16_t>(name.size()), name.constData()), nullptr);
    if (atom == nullptr) return true;
    xcb_get_selection_owner_reply_t* owner =
        xcb_get_selection_owner_reply(connection, xcb_get_selection_owner(connection, atom->atom), nullptr);
    const bool composited = owner != nullptr && owner->owner != XCB_NONE;
    std::free(owner);
    std::free(atom);
    return composited;
#else
    return true;
#endif
}

}  // namespace

// ======================================================================
// MarqueeLabel
// ======================================================================

MarqueeLabel::MarqueeLabel(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    timer_.setInterval(kStepMs);
    connect(&timer_, &QTimer::timeout, this, &MarqueeLabel::step);
}

void MarqueeLabel::setText(const QString& text) {
    if (text == text_) return;
    text_ = text;
    setToolTip(text);
    setAccessibleName(text);
    restart();
}

int MarqueeLabel::textWidth() const { return fontMetrics().horizontalAdvance(text_); }

QSize MarqueeLabel::sizeHint() const { return {std::min(textWidth(), 400), fontMetrics().height()}; }
QSize MarqueeLabel::minimumSizeHint() const { return {20, fontMetrics().height()}; }

void MarqueeLabel::restart() {
    offset_ = 0.0;
    pause_ = kPauseMs;
    // Klizi samo tekst koji ne staje, i samo dok se vidi (skriven prozor ne troši procesor).
    if (isVisible() && textWidth() > width()) {
        if (!timer_.isActive()) timer_.start();
    } else {
        timer_.stop();
    }
    update();
}

void MarqueeLabel::step() {
    if (pause_ > 0) {
        pause_ -= kStepMs;
        return;
    }
    offset_ += 1.0;   // ~30 piksela u sekundi
    const int gap = fontMetrics().horizontalAdvance(QStringLiteral("      "));
    if (offset_ >= textWidth() + gap) {
        offset_ = 0.0;
        pause_ = kPauseMs;
    }
    update();
}

void MarqueeLabel::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setPen(palette().color(QPalette::WindowText));
    const QRect r = rect();
    const int flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    if (!timer_.isActive()) {
        painter.drawText(r, flags, fontMetrics().elidedText(text_, Qt::ElideRight, r.width()));
        return;
    }
    const int gap = fontMetrics().horizontalAdvance(QStringLiteral("      "));
    const int x = -static_cast<int>(offset_);
    painter.drawText(QRect(x, 0, textWidth(), r.height()), flags, text_);
    painter.drawText(QRect(x + textWidth() + gap, 0, textWidth(), r.height()), flags, text_);
    // Meki krajevi: tekst nestaje na ivicama umesto da je odsečen.
    const QColor bg = palette().color(QPalette::Window);
    QLinearGradient left(0, 0, 12, 0);
    left.setColorAt(0, bg);
    left.setColorAt(1, withAlpha(bg, 0));
    QLinearGradient right(r.width() - 12, 0, r.width(), 0);
    right.setColorAt(0, withAlpha(bg, 0));
    right.setColorAt(1, bg);
    if (offset_ > 0) painter.fillRect(QRect(0, 0, 12, r.height()), left);
    painter.fillRect(QRect(r.width() - 12, 0, 12, r.height()), right);
}

void MarqueeLabel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    restart();
}

void MarqueeLabel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    restart();
}

void MarqueeLabel::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    timer_.stop();
}

// ======================================================================
// PlayButton
// ======================================================================

PlayButton::PlayButton(QWidget* parent) : QToolButton(parent) {
    setFixedSize(46, 46);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setPlaying(false);
}

void PlayButton::setPlaying(bool playing) {
    playing_ = playing;
    setAccessibleName(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
    setToolTip(playing ? QStringLiteral("Pause (Space)") : QStringLiteral("Play (Space)"));
    update();
}

void PlayButton::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor accent = palette().color(QPalette::Link);
    const QPointF c = QRectF(rect()).center();
    // Sjaj, jači kad je miš iznad dugmeta.
    QRadialGradient glow(c, 23);
    glow.setColorAt(0.6, withAlpha(accent, underMouse() ? 120 : 70));
    glow.setColorAt(1.0, withAlpha(accent, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(glow);
    painter.drawEllipse(c, 23, 23);
    painter.setBrush(isDown() ? accent.darker(115) : accent);
    painter.drawEllipse(c, 19, 19);
    painter.setBrush(palette().color(QPalette::Window).darker(140));
    if (playing_) {
        painter.drawRoundedRect(QRectF(c.x() - 6, c.y() - 7, 4, 14), 1, 1);
        painter.drawRoundedRect(QRectF(c.x() + 2, c.y() - 7, 4, 14), 1, 1);
    } else {
        QPainterPath triangle;
        triangle.moveTo(c.x() - 4.5, c.y() - 7.5);
        triangle.lineTo(c.x() + 7.5, c.y());
        triangle.lineTo(c.x() - 4.5, c.y() + 7.5);
        triangle.closeSubpath();
        painter.drawPath(triangle);
    }
}

// ======================================================================
// MiniPlayerWindow
// ======================================================================

MiniPlayerWindow::MiniPlayerWindow(MainWindow* main, plugin::Context& ctx)
    : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint), main_(main), ctx_(ctx) {
    setObjectName(QStringLiteral("miniPlayer"));
    setWindowTitle(QStringLiteral("AudioWave Mini"));
    setWindowIcon(QIcon(QStringLiteral(":/audiowave.svg")));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_Hover);
    setFixedSize(kMiniWidth + 2 * kMiniShadow, kMiniHeight + 2 * kMiniShadow);
    setMouseTracking(true);

    cover = new QLabel(this);
    cover->setObjectName(QStringLiteral("miniCover"));
    cover->setFixedSize(kCoverSize, kCoverSize);

    title = new MarqueeLabel(this);
    title->setObjectName(QStringLiteral("miniTitle"));
    QFont titleFont = font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.05);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    subtitle = new QLabel(this);
    subtitle->setObjectName(QStringLiteral("miniSubtitle"));
    QFont small = font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    subtitle->setFont(small);
    subtitle->setMinimumWidth(20);
    time = new QLabel(this);
    time->setObjectName(QStringLiteral("miniTime"));
    QFont timeFont = small;
    timeFont.setStyleHint(QFont::Monospace);
    timeFont.setFamilies(timeFont.families() << QStringLiteral("monospace"));
    time->setFont(timeFont);
    time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    seek = new SeekSlider(this);
    seek->setObjectName(QStringLiteral("miniSeek"));
    seek->setLook(SeekSlider::Look::Waveform);
    seek->setShape(SeekSlider::Shape::Bars);
    seek->setFixedHeight(kSeekHeight);
    PlaybackController* controller = main_->controller();
    seek->setLevelSource([controller] { return controller->outputLevel(); });

    controls = new QWidget(this);
    controls->setObjectName(QStringLiteral("miniControls"));
    const auto smallButton = [this](const char* name, QAction* action, const QString& icon) {
        auto* button = new QToolButton(controls);
        button->setObjectName(QString::fromLatin1(name));
        button->setAutoRaise(true);
        button->setFixedSize(32, 44);
        button->setIconSize(QSize(18, 18));
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(action->toolTip().isEmpty() ? action->text().remove(u'&') : action->toolTip());
        button->setAccessibleName(action->text().remove(u'&'));
        button->setProperty("iconName", icon);
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::changed, button, [button, action] { button->setEnabled(action->isEnabled()); });
        button->setEnabled(action->isEnabled());
        return button;
    };
    previous = smallButton("miniPrevious", main_->transport.previous, QStringLiteral("previous"));
    play = new PlayButton(controls);
    play->setObjectName(QStringLiteral("miniPlay"));
    connect(play, &QToolButton::clicked, main_->transport.playPause, &QAction::trigger);
    next = smallButton("miniNext", main_->transport.next, QStringLiteral("next"));
    auto* buttons = new QHBoxLayout(controls);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(4);
    buttons->addWidget(previous);
    buttons->addWidget(play);
    buttons->addWidget(next);

    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    top->addWidget(title, 1);
    top->addWidget(time);
    auto* middle = new QVBoxLayout;
    middle->setSpacing(3);
    middle->addStretch(1);
    middle->addLayout(top);
    middle->addWidget(subtitle);
    middle->addSpacing(2);
    middle->addWidget(seek);
    middle->addStretch(1);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(kMiniShadow + 12, kMiniShadow + 10, kMiniShadow + 16, kMiniShadow + 10);
    layout->setSpacing(14);
    layout->addWidget(cover, 0, Qt::AlignVCenter);
    layout->addLayout(middle, 1);
    layout->addWidget(controls, 0, Qt::AlignVCenter);

    hideTimer_.setSingleShot(true);
    hideTimer_.setInterval(kMiniHideDelayMs);
    connect(&hideTimer_, &QTimer::timeout, this, [this] { showControls(false); });

    // Reprodukcija.
    connect(controller, &PlaybackController::trackChanged, this, &MiniPlayerWindow::onTrack);
    connect(controller, &PlaybackController::stateChanged, this, &MiniPlayerWindow::onState);
    connect(controller, &PlaybackController::positionChanged, this, &MiniPlayerWindow::onPosition);
    connect(controller, &PlaybackController::durationChanged, this, [this, controller](qint64 ms) {
        seek->setDuration(ms, controller->seekable());
        showTime(controller->position());
    });
    connect(controller, &PlaybackController::streamTitleChanged, this, [this] { showText(); });
    connect(seek, &SeekSlider::seekRequested, controller, &PlaybackController::seek);
    connect(seek, &SeekSlider::seekPreview, this, &MiniPlayerWindow::showTime);
    if (CoverLoader* covers = main_->covers()) {
        connect(covers, &CoverLoader::coverReady, this, [this](const QString& uri, const QImage& image) {
            if (info_ && uri == info_->uri) showCover(image);
        });
    }
    if (WaveformService* waves = main_->waveforms()) {
        const auto take = [this](const Waveform& w) {
            if (info_ && w.uri == info_->uri) seek->setWaveform(w);
        };
        connect(waves, &WaveformService::waveformReady, this, take);
        connect(waves, &WaveformService::waveformProgress, this, take);
    }

    if (controller->track()) onTrack(*controller->track());
    else showText();
    onState(controller->state());
    onPosition(controller->position());
}

MiniPlayerWindow::~MiniPlayerWindow() = default;

void MiniPlayerWindow::applyColors(const MiniColors& colors) {
    colors_ = colors;
    QPalette pal = palette();
    pal.setColor(QPalette::Window, colors.surface);
    pal.setColor(QPalette::WindowText, colors.text);
    pal.setColor(QPalette::Text, colors.text);
    pal.setColor(QPalette::ButtonText, colors.text);
    pal.setColor(QPalette::Link, colors.accent);
    pal.setColor(QPalette::PlaceholderText, colors.muted);
    setPalette(pal);
    QPalette mutedPal = pal;
    mutedPal.setColor(QPalette::WindowText, colors.muted);
    subtitle->setPalette(mutedPal);
    time->setPalette(mutedPal);
    // Stil aplikacije ne sme da menja ove delove (kapsulu crtamo sami).
    const QString css = QStringLiteral("QLabel{background:transparent;color:%1;}").arg(colors.muted.name());
    subtitle->setStyleSheet(css);
    time->setStyleSheet(css);
    cover->setStyleSheet(QStringLiteral("QLabel{background:transparent;}"));
    for (QToolButton* b : {previous, next}) {
        b->setIcon(ctx_.icon(b->property("iconName").toString()));
        b->setStyleSheet(QStringLiteral("QToolButton{background:transparent;border:0;border-radius:8px;}"
                                        "QToolButton:hover{background:%1;}")
                             .arg(withAlpha(colors.text, 30).name(QColor::HexArgb)));
    }
    showCover(coverImage_);
    update();
}

void MiniPlayerWindow::setShape(SeekSlider::Shape shape) { seek->setShape(shape); }

void MiniPlayerWindow::setAlwaysOnTop(bool on) {
    if (on == onTop_ && windowFlags().testFlag(Qt::WindowStaysOnTopHint) == on) return;
    onTop_ = on;
    const bool visible = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, on);   // X11; na Wayland-u odlučuje kompozitor (pravilo za labwc)
    if (visible) show();
}

bool MiniPlayerWindow::controlsShown() const { return controls->isVisibleTo(this); }

void MiniPlayerWindow::showControls(bool show) {
    // Ništa ne svira: dugmad ostaju (da se može pustiti muzika).
    if (!show && (!info_ || main_->controller()->state() == PlaybackState::Stopped)) show = true;
    if (show == controlsShown()) return;
    controls->setVisible(show);
}

void MiniPlayerWindow::updateControls() {
    hideTimer_.stop();
    if (hovered_) showControls(true);
    else hideTimer_.start();
}

// ---- reprodukcija ---------------------------------------------------------------------------

void MiniPlayerWindow::onTrack(const EngineTrackInfo& info) {
    const bool changed = !info_ || info_->uri != info.uri;
    info_ = info;
    seek->setDuration(info.durationMs, info.seekable);
    seek->setLive(info.durationMs <= 0 && isUrl(info.uri));
    if (changed) {
        seek->setWaveform(std::nullopt);
        coverImage_ = QImage();
        showCover(coverImage_);
        if (!isUrl(info.uri) && main_->covers()) main_->covers()->request(info.uri);
        requestWaveform();
    }
    showText();
    showTime(0);
}

void MiniPlayerWindow::requestWaveform() {
    WaveformService* waves = main_->waveforms();
    if (!waves || !info_ || isUrl(info_->uri)) return;
    if (const auto hit = waves->cached(info_->uri)) {
        seek->setWaveform(hit);
        return;
    }
    waves->request(info_->uri);
}

void MiniPlayerWindow::onState(PlaybackState state) {
    play->setPlaying(state == PlaybackState::Playing || state == PlaybackState::Opening);
    seek->setPlaying(state == PlaybackState::Playing);
    PlaybackController* controller = main_->controller();
    seek->setDuration(controller->duration(), controller->seekable());
    if (state == PlaybackState::Stopped) {
        info_.reset();
        seek->setLive(false);
        seek->setWaveform(std::nullopt);
        coverImage_ = QImage();
        showCover(coverImage_);
        showText();
        showTime(0);
    }
    updateControls();
}

void MiniPlayerWindow::onPosition(qint64 ms) {
    seek->setPosition(ms);
    if (!seek->dragging()) showTime(ms);
}

void MiniPlayerWindow::showText() {
    if (!info_) {
        title->setText(kEmptyTitle);
        subtitle->setText(QStringLiteral("Double-click to open the playlist"));
        return;
    }
    const QString stream = main_->controller()->streamTitle();
    const QString hint = main_->trackNameHint(info_->uri);
    title->setText(displayTitle(*info_, stream, hint));
    const QString sub = displaySubtitle(*info_, stream, hint);
    subtitle->setText(subtitle->fontMetrics().elidedText(sub, Qt::ElideRight, std::max(subtitle->width(), 120)));
    subtitle->setToolTip(sub);
}

void MiniPlayerWindow::showTime(qint64 position) {
    if (!info_) {
        time->clear();
        return;
    }
    // Trajanje stiže od kontrolera posle podataka o pesmi; do tada važi ono iz engine-a.
    const qint64 duration = std::max(main_->controller()->duration(), info_->durationMs);
    if (duration <= 0) {
        time->setText(isUrl(info_->uri) ? QStringLiteral("LIVE") : formatMs(position));
        return;
    }
    time->setText(formatMs(position) + QStringLiteral(" / ") + formatMs(duration));
}

void MiniPlayerWindow::showCover(const QImage& image) {
    coverImage_ = image;
    if (!colors_.surface.isValid()) return;
    cover->setPixmap(roundedCover(image, colors_, devicePixelRatioF()));
}

// ---- crtanje i miš ----------------------------------------------------------------------------

QRectF MiniPlayerWindow::capsuleRect() const {
    return QRectF(rect()).adjusted(kMiniShadow, kMiniShadow, -kMiniShadow, -kMiniShadow);
}

void MiniPlayerWindow::updateWindowShape() {
    composited_ = desktopIsComposited();
    if (composited_) {
        clearMask();
    } else {
        // Bez kompozitora prostor za senku bio bi crn: prozor se iseca po obliku kapsule.
        QPainterPath shape;
        shape.addRoundedRect(capsuleRect(), kRadius, kRadius);
        setMask(QRegion(shape.toFillPolygon().toPolygon()));
    }
    update();
}

void MiniPlayerWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateWindowShape();   // pri svakom prikazivanju: kompozitor je možda u međuvremenu pokrenut ili ugašen
}

void MiniPlayerWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!composited_) updateWindowShape();
}

void MiniPlayerWindow::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF capsule = capsuleRect();
    painter.setPen(Qt::NoPen);
    if (composited_) {
        // Meka senka: nekoliko sve većih, sve providnijih zaobljenih pravougaonika, malo naniže.
        for (int i = kMiniShadow; i >= 1; i -= 2) {
            const double t = static_cast<double>(i) / kMiniShadow;
            painter.setBrush(QColor(0, 0, 0, static_cast<int>(26 * (1.0 - t) * (1.0 - t) + 2)));
            painter.drawRoundedRect(capsule.adjusted(-i, -i + 4, i, i + 4), kRadius + i, kRadius + i);
        }
    } else {
        // Isečen prozor: ivica maske je oštra, pa se ceo prozor popuni bojom kapsule
        // (inače bi meka ivica kapsule prelazila u crno).
        painter.fillRect(rect(), colors_.surface);
    }
    painter.setBrush(colors_.surface);
    QColor edge = colors_.border;
    if (hovered_) edge = QColor::fromRgbF((edge.redF() + colors_.accent.redF()) / 2, (edge.greenF() + colors_.accent.greenF()) / 2,
                                          (edge.blueF() + colors_.accent.blueF()) / 2);
    painter.setPen(QPen(edge, 1.0));
    painter.drawRoundedRect(capsule.adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
}

void MiniPlayerWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    // Pomeranje prepuštamo kompozitoru (radi i na Wayland-u); bez njega pomeramo sami.
    if (windowHandle() && windowHandle()->startSystemMove()) {
        event->accept();
        return;
    }
    dragFrom_ = event->globalPosition().toPoint() - frameGeometry().topLeft();
    event->accept();
}

void MiniPlayerWindow::mouseMoveEvent(QMouseEvent* event) {
    if (dragFrom_ && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - *dragFrom_);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void MiniPlayerWindow::mouseReleaseEvent(QMouseEvent* event) {
    dragFrom_.reset();
    QWidget::mouseReleaseEvent(event);
}

void MiniPlayerWindow::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit restoreRequested();
        event->accept();
    }
}

void MiniPlayerWindow::wheelEvent(QWheelEvent* event) {
    // Točkić: jačina zvuka, korak kao u Preferences (Volume step), i za fine točkiće/touchpad.
    const double notches = event->angleDelta().y() / 120.0 + wheelRemainder_;
    const int whole = static_cast<int>(notches);
    wheelRemainder_ = notches - whole;
    if (whole != 0) {
        const int step = main_->config() ? main_->config()->playback.volumeStep : 5;
        PlaybackController* c = main_->controller();
        c->setVolume(std::clamp(c->volume() + whole * step / 100.0, 0.0, 1.0));
    }
    event->accept();
}

void MiniPlayerWindow::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    menu.addAction(QStringLiteral("Show Main Window"), this, &MiniPlayerWindow::restoreRequested);
    menu.addSeparator();
    QMenu* shapes = menu.addMenu(QStringLiteral("Waveform"));
    auto* group = new QActionGroup(shapes);
    const std::pair<SeekSlider::Shape, QString> choices[] = {{SeekSlider::Shape::Bars, QStringLiteral("Bars")},
                                                             {SeekSlider::Shape::Mirror, QStringLiteral("Mirror")},
                                                             {SeekSlider::Shape::Line, QStringLiteral("Line")}};
    for (const auto& [shape, text] : choices) {
        QAction* a = shapes->addAction(text);
        a->setCheckable(true);
        a->setChecked(seek->shape() == shape);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, s = shape] { emit shapeChosen(s); });
    }
    QAction* top = menu.addAction(QStringLiteral("Always on Top"));
    top->setCheckable(true);
    top->setChecked(onTop_);
    connect(top, &QAction::toggled, this, &MiniPlayerWindow::alwaysOnTopChosen);
    menu.addSeparator();
    menu.addAction(QStringLiteral("Close Mini Player"), this, &MiniPlayerWindow::closeRequested);
    menu.addAction(QStringLiteral("Quit AudioWave"), main_, &MainWindow::quitApp);
    menu.exec(event->globalPos());
}

void MiniPlayerWindow::enterEvent(QEnterEvent* event) {
    hovered_ = true;
    updateControls();
    update();
    QWidget::enterEvent(event);
}

void MiniPlayerWindow::leaveEvent(QEvent* event) {
    hovered_ = false;
    updateControls();
    update();
    QWidget::leaveEvent(event);
}

void MiniPlayerWindow::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
        case Qt::Key_Escape: emit restoreRequested(); break;
        case Qt::Key_Space: main_->transport.playPause->trigger(); break;
        case Qt::Key_Left: main_->controller()->seekRelative(-PlaybackController::kSeekStepMs); break;
        case Qt::Key_Right: main_->controller()->seekRelative(PlaybackController::kSeekStepMs); break;
        default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

void MiniPlayerWindow::moveEvent(QMoveEvent* event) {
    QWidget::moveEvent(event);
    emit moved(pos());
}

// ======================================================================
// MiniPlayerPlugin
// ======================================================================

QString MiniPlayerPlugin::labwcRule() {
    return QStringLiteral(
        "<windowRules>\n"
        "  <windowRule title=\"AudioWave Mini\" serverDecoration=\"no\" skipTaskbar=\"yes\" skipWindowSwitcher=\"yes\">\n"
        "    <action name=\"ToggleAlwaysOnTop\"/>\n"
        "  </windowRule>\n"
        "</windowRules>");
}

MiniColors MiniPlayerPlugin::colors() const {
    const QPalette pal = main_->palette();
    const auto pick = [this](const char* token, const QColor& fallback) {
        const QColor c = ctx_->color(QString::fromLatin1(token));
        return c.isValid() ? c : fallback;
    };
    MiniColors c;
    c.surface = pick("surface", pal.color(QPalette::Window));
    c.border = pick("border", pal.color(QPalette::Mid));
    c.text = pick("text", pal.color(QPalette::WindowText));
    c.muted = pick("text_muted", pal.color(QPalette::PlaceholderText));
    c.accent = pick("accent", pal.color(QPalette::Link));
    c.raised = pick("raised", pal.color(QPalette::Button));
    return c;
}

void MiniPlayerPlugin::restyle() {
    if (window_) window_->applyColors(colors());
}

void MiniPlayerPlugin::save() {
    try {
        ctx_->settings().save();
    } catch (const std::exception& error) {
        qCWarning(ctx_->log(), "cannot save the mini player settings: %s", error.what());
    }
}

void MiniPlayerPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    main_ = qobject_cast<MainWindow*>(ctx.window());
    if (!main_) throw plugin::PluginError(QStringLiteral("the mini player needs the AudioWave window"));
    plugin::ActionOptions options;
    options.shortcut = QStringLiteral("Ctrl+M");
    options.checkable = true;
    options.icon = QStringLiteral("now-playing");
    action_ = ctx.addAction(QStringLiteral("Mini Player"), ctx.guard([this] { toggle(); }), options);
    action_->setToolTip(QStringLiteral("Small player that stays on the desktop (Ctrl+M)"));
    // Stavka i u meniju View, uz ostale prikaze.
    for (QAction* top : main_->menuBar()->actions()) {
        if (top->menu() && top->text() == u"&View") {
            top->menu()->addSeparator();
            top->menu()->addAction(action_);
        }
    }
    ctx.onThemeChanged(ctx.guard([this](const plugin::ThemeInfo&) { restyle(); }));
    // Bio je otvoren pri izlasku: otvara se ponovo.
    if (ctx.settings().boolValue(QStringLiteral("open"), false)) ctx.singleShot(0, ctx.guard([this] { open(); }));
}

void MiniPlayerPlugin::deactivate() {
    // Izlaz iz programa (ili isključen plugin): „open“ ostaje kakav je, pa se pri sledećem
    // pokretanju mini plejer otvara ako je bio otvoren. Veliki prozor se vraća samo ako je program
    // i dalje tu (plugin isključen u Plugin Manager-u).
    if (window_) window_->hide();
    if (hidMain_ && !QCoreApplication::closingDown() && main_ && !main_->isVisible()) main_->showWindow();
    hidMain_ = false;
    save();
    delete window_.data();
}

void MiniPlayerPlugin::open() {
    if (!window_) {
        window_ = new MiniPlayerWindow(main_, *ctx_);
        plugin::Settings& s = ctx_->settings();
        window_->setShape(SeekSlider::shapeFromName(s.stringValue(QStringLiteral("shape"), QStringLiteral("bars"))));
        window_->setAlwaysOnTop(s.boolValue(QStringLiteral("on_top"), true));
        window_->seek->setFilePulse(main_->config() && main_->config()->appearance.seekBarPulse);
        QObject::connect(window_, &MiniPlayerWindow::restoreRequested, ctx_->qobject(), ctx_->guard([this] { close(); }));
        QObject::connect(window_, &MiniPlayerWindow::closeRequested, ctx_->qobject(), ctx_->guard([this] { close(); }));
        QObject::connect(window_, &MiniPlayerWindow::shapeChosen, ctx_->qobject(),
                         ctx_->guard([this](SeekSlider::Shape shape) {
                             window_->setShape(shape);
                             ctx_->settings().setValue(QStringLiteral("shape"), shapeName(shape));
                             save();
                         }));
        QObject::connect(window_, &MiniPlayerWindow::alwaysOnTopChosen, ctx_->qobject(), ctx_->guard([this](bool on) {
                             window_->setAlwaysOnTop(on);
                             ctx_->settings().setValue(QStringLiteral("on_top"), on);
                             save();
                         }));
        QObject::connect(window_, &MiniPlayerWindow::moved, ctx_->qobject(), ctx_->guard([this](const QPoint& p) {
                             ctx_->settings().setValue(QStringLiteral("x"), p.x());
                             ctx_->settings().setValue(QStringLiteral("y"), p.y());
                         }));
        restyle();
        // Sačuvano mesto, ako je još na nekom ekranu; inače donji desni ugao (X11; na Wayland-u bira kompozitor).
        const QPoint saved(ctx_->settings().intValue(QStringLiteral("x"), -100000),
                           ctx_->settings().intValue(QStringLiteral("y"), -100000));
        QScreen* screen = QGuiApplication::screenAt(saved + QPoint(40, 40));
        if (screen != nullptr) {
            window_->move(saved);
        } else if (QScreen* primary = QGuiApplication::primaryScreen()) {
            const QRect area = primary->availableGeometry();
            window_->move(area.right() - window_->width() - 8, area.bottom() - window_->height() - 8);
        }
    }
    if (main_->config()) window_->seek->setFilePulse(main_->config()->appearance.seekBarPulse);
    window_->show();
    window_->raise();
    if (ctx_->settings().boolValue(QStringLiteral("hide_main"), true) && main_->isVisible()) {
        main_->hide();
        hidMain_ = true;
    }
    if (action_) action_->setChecked(true);
    ctx_->settings().setValue(QStringLiteral("open"), true);
    save();
}

void MiniPlayerPlugin::close() {
    if (window_) window_->hide();
    if (action_) action_->setChecked(false);
    if (hidMain_ || !main_->isVisible()) main_->showWindow();
    hidMain_ = false;
    if (ctx_) {
        ctx_->settings().setValue(QStringLiteral("open"), false);
        save();
    }
}

void MiniPlayerPlugin::toggle() {
    if (isOpen()) close();
    else open();
}

QWidget* MiniPlayerPlugin::createSettingsWidget(QWidget* parent) {
    auto* widget = new QWidget(parent);
    auto* form = new QFormLayout(widget);
    plugin::Settings& s = ctx_->settings();
    auto* shape = new QComboBox(widget);
    shape->setObjectName(QStringLiteral("shape"));
    shape->addItem(QStringLiteral("Bars"), QStringLiteral("bars"));
    shape->addItem(QStringLiteral("Mirror"), QStringLiteral("mirror"));
    shape->addItem(QStringLiteral("Line"), QStringLiteral("line"));
    shape->setCurrentIndex(std::max(shape->findData(s.stringValue(QStringLiteral("shape"), QStringLiteral("bars"))), 0));
    QObject::connect(shape, &QComboBox::activated, widget, [this, shape] {
        const QString name = shape->currentData().toString();
        ctx_->settings().setValue(QStringLiteral("shape"), name);
        if (window_) window_->setShape(SeekSlider::shapeFromName(name));
        save();
    });
    form->addRow(QStringLiteral("Waveform:"), shape);
    auto* hide = new QCheckBox(QStringLiteral("Hide the main window while the mini player is open"), widget);
    hide->setObjectName(QStringLiteral("hide_main"));
    hide->setChecked(s.boolValue(QStringLiteral("hide_main"), true));
    QObject::connect(hide, &QCheckBox::toggled, widget, [this](bool on) {
        ctx_->settings().setValue(QStringLiteral("hide_main"), on);
        save();
    });
    form->addRow(hide);
    auto* top = new QCheckBox(QStringLiteral("Always on top (X11; on Wayland see below)"), widget);
    top->setObjectName(QStringLiteral("on_top"));
    top->setChecked(s.boolValue(QStringLiteral("on_top"), true));
    QObject::connect(top, &QCheckBox::toggled, widget, [this](bool on) {
        ctx_->settings().setValue(QStringLiteral("on_top"), on);
        if (window_) window_->setAlwaysOnTop(on);
        save();
    });
    form->addRow(top);
    auto* note = new QLabel(QStringLiteral("On Wayland the compositor decides which window stays on top and where a "
                                           "window opens. For labwc, add this to ~/.config/labwc/rc.xml (inside "
                                           "<labwc_config>) and run labwc --reconfigure:"),
                            widget);
    note->setWordWrap(true);
    form->addRow(note);
    auto* rule = new QPlainTextEdit(labwcRule(), widget);
    rule->setObjectName(QStringLiteral("labwcRule"));
    rule->setReadOnly(true);
    QFont mono = rule->font();
    mono.setStyleHint(QFont::Monospace);
    mono.setFamilies(mono.families() << QStringLiteral("monospace"));
    rule->setFont(mono);
    rule->setFixedHeight(rule->fontMetrics().lineSpacing() * 6 + 12);
    form->addRow(rule);
    auto* copy = new QPushButton(QStringLiteral("Copy"), widget);
    QObject::connect(copy, &QPushButton::clicked, widget, [] { QGuiApplication::clipboard()->setText(labwcRule()); });
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(copy);
    form->addRow(row);
    return widget;
}

}  // namespace aw::builtin
