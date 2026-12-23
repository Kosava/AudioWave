// cpp/gui/player/player_bar.cpp
#include "player/player_bar.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPixmap>

#include "player/track_text.h"
#include "util/time_format.h"

namespace aw {

PlayerBar::PlayerBar(PlaybackController* controller, IconProvider* icons, const Transport& transport, QWidget* parent,
                     CoverLoader* coverLoader, NameHint nameHint)
    : QFrame(parent), controller_(controller), icons_(icons), transport_(transport), coverLoader_(coverLoader),
      nameHint_(std::move(nameHint)) {
    setObjectName(QStringLiteral("playerBar"));

    coverLabel = new QLabel(this);
    coverLabel->setObjectName(QStringLiteral("coverArt"));
    coverLabel->setFixedSize(kCoverSize, kCoverSize);
    coverLabel->setAlignment(Qt::AlignCenter);
    coverLabel->hide();
    if (coverLoader_ != nullptr) connect(coverLoader_, &CoverLoader::coverReady, this, &PlayerBar::onCover);

    titleLabel = new ElidedLabel(kEmptyTitle, this);
    titleLabel->setObjectName(QStringLiteral("trackTitle"));
    QFont titleFont = font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.45);
    titleFont.setWeight(QFont::DemiBold);
    titleLabel->setFont(titleFont);

    subtitleLabel = new ElidedLabel(kEmptySubtitle, this);
    subtitleLabel->setObjectName(QStringLiteral("trackSubtitle"));   // boja iz teme (base.qss, player_text)
    QFont subtitleFont = font();
    subtitleFont.setPointSizeF(subtitleFont.pointSizeF() * 1.05);
    subtitleFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
    subtitleLabel->setFont(subtitleFont);
    titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    subtitleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);

    QFont timeFont = font();
    timeFont.setStyleHint(QFont::Monospace);
    timeFont.setFamilies(timeFont.families() << QStringLiteral("monospace"));
    timeFont.setPointSizeF(timeFont.pointSizeF() * 0.92);
    timeLabel = new QLabel(this);
    timeLabel->setObjectName(QStringLiteral("timeLabel"));
    timeLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    timeLabel->setFont(timeFont);
    totalLabel = new QLabel(this);
    totalLabel->setObjectName(QStringLiteral("totalLabel"));
    totalLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    totalLabel->setFont(timeFont);

    seekSlider = new SeekSlider(this);
    seekSlider->setObjectName(QStringLiteral("seekSlider"));

    previousButton = toolButton("previousButton", transport_.previous, QSize(18, 18), 40);
    playButton = toolButton("playButton", nullptr, QSize(24, 24), 56);
    stopButton = toolButton("stopButton", transport_.stop, QSize(16, 16), 40);
    nextButton = toolButton("nextButton", transport_.next, QSize(18, 18), 40);
    shuffleButton = toolButton("shuffleButton", transport_.shuffle, QSize(16, 16), 34);
    repeatButton = toolButton("repeatButton", transport_.repeat, QSize(16, 16), 34);
    // Play dugme nije vezano za akciju kao ostala: ima svoju boju ikone (on_accent), a akcija u
    // meniju zadržava ikonu u boji teksta. Stanje (omogućeno, opis) prati akciju.
    connect(playButton, &QToolButton::clicked, transport_.playPause, &QAction::trigger);
    connect(transport_.playPause, &QAction::changed, this, &PlayerBar::syncButtons);
    volume = new VolumeControl([this](const QString& name) { return icon(name); }, this);

    // Naslov i izvođač u sredini; omot (kad postoji) levo, a desno prazno mesto iste širine.
    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(coverLabel, 0, Qt::AlignVCenter);
    auto* text = new QVBoxLayout;
    text->setSpacing(2);
    text->addStretch(1);
    text->addWidget(titleLabel);
    text->addWidget(subtitleLabel);
    text->addStretch(1);
    head->addLayout(text, 1);
    coverBalance_ = new QWidget(this);
    coverBalance_->setFixedWidth(kCoverSize);
    coverBalance_->hide();
    head->addWidget(coverBalance_);

    auto* times = new QHBoxLayout;
    times->setContentsMargins(6, 0, 6, 0);
    times->addWidget(timeLabel);
    times->addStretch(1);
    times->addWidget(totalLabel);

    // Dugmad: Shuffle/Repeat levo, transport u sredini (play najveće), jačina desno.
    auto* modes = new QHBoxLayout;
    modes->setSpacing(6);
    modes->addWidget(shuffleButton);
    modes->addWidget(repeatButton);
    favoriteButton = new QToolButton(this);
    favoriteButton->setObjectName(QStringLiteral("favoriteTrack"));
    favoriteButton->setText(QStringLiteral("♡"));
    favoriteButton->setAutoRaise(true);
    favoriteButton->setFixedSize(34, 34);
    favoriteButton->setStyleSheet(QStringLiteral("font-size: 21px; border-radius: 17px;"));
    favoriteButton->hide();
    modes->addWidget(favoriteButton);
    modes->addStretch(1);
    auto* center = new QHBoxLayout;
    center->setSpacing(12);
    for (QToolButton* button : {previousButton, playButton, nextButton, stopButton}) {
        center->addWidget(button, 0, Qt::AlignVCenter);
    }
    auto* right = new QHBoxLayout;
    right->addStretch(1);
    right->addWidget(volume);
    auto* controls = new QGridLayout;
    controls->setContentsMargins(0, 2, 0, 0);
    controls->addLayout(modes, 0, 0);
    controls->addLayout(center, 0, 1);
    controls->addLayout(right, 0, 2);
    controls->setColumnStretch(0, 1);
    controls->setColumnStretch(2, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(4);
    layout->addLayout(head);
    layout->addSpacing(6);
    layout->addWidget(seekSlider);
    layout->addLayout(times);
    layout->addLayout(controls);

    connect(seekSlider, &SeekSlider::seekRequested, controller_, &PlaybackController::seek);
    connect(seekSlider, &SeekSlider::seekPreview, this, &PlayerBar::showTime);
    connect(volume, &VolumeControl::volumeChanged, controller_, &PlaybackController::setVolume);
    connect(volume, &VolumeControl::muteToggled, controller_, &PlaybackController::setMuted);

    connect(controller_, &PlaybackController::stateChanged, this, &PlayerBar::onState);
    connect(controller_, &PlaybackController::positionChanged, this, &PlayerBar::onPosition);
    connect(controller_, &PlaybackController::durationChanged, this, &PlayerBar::onDuration);
    connect(controller_, &PlaybackController::trackChanged, this, &PlayerBar::onTrack);
    connect(controller_, &PlaybackController::streamTitleChanged, this, [this] {
        if (coverUri_.isEmpty()) onCover({}, {});
        showTrackText();
    });
    connect(controller_, &PlaybackController::volumeChanged, volume, &VolumeControl::setVolume);
    connect(controller_, &PlaybackController::mutedChanged, volume, &VolumeControl::setMuted);
    seekSlider->setLevelSource([this] { return controller_->outputLevel(); });

    volume->setVolume(controller_->volume());
    volume->setMuted(controller_->muted());
    refreshIcons();
    showTime(controller_->position());
}

QColor PlayerBar::iconColor() const {
    return iconColor_.isValid() ? iconColor_ : palette().color(QPalette::ButtonText);
}

QIcon PlayerBar::icon(const QString& name) const { return icons_->icon(name, iconColor()); }

QIcon PlayerBar::menuIcon(const QString& name) const {
    return icons_->icon(name, palette().color(QPalette::ButtonText));
}

QToolButton* PlayerBar::toolButton(const char* name, QAction* action, const QSize& iconSize, int size) {
    auto* button = new QToolButton(this);
    button->setObjectName(QString::fromLatin1(name));
    if (action != nullptr) {
        button->setCheckable(action->isCheckable());
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::changed, this, &PlayerBar::syncButtons);
    }
    button->setAutoRaise(true);
    button->setIconSize(iconSize);
    button->setFixedSize(size, size);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    return button;
}

QString PlayerBar::buttonIconName(const QToolButton* button) const {
    if (button == playButton) {
        const PlaybackState state = controller_->state();
        return state == PlaybackState::Playing || state == PlaybackState::Opening ? QStringLiteral("pause")
                                                                                  : QStringLiteral("play");
    }
    if (button == repeatButton) return repeatMode_ == u"track" ? QStringLiteral("repeat-one") : QStringLiteral("repeat");
    if (button == previousButton) return QStringLiteral("previous");
    if (button == nextButton) return QStringLiteral("next");
    if (button == stopButton) return QStringLiteral("stop");
    return QStringLiteral("shuffle");
}

void PlayerBar::syncButtons() {
    const std::pair<QToolButton*, QAction*> pairs[] = {
        {previousButton, transport_.previous}, {playButton, transport_.playPause}, {stopButton, transport_.stop},
        {nextButton, transport_.next},         {shuffleButton, transport_.shuffle}, {repeatButton, transport_.repeat}};
    for (const auto& [button, action] : pairs) {
        if (button == nullptr || action == nullptr) continue;
        button->setEnabled(action->isEnabled());
        button->setToolTip(action->toolTip());
        if (action->isCheckable()) button->setChecked(action->isChecked());
        const QColor color = button == playButton && playIconColor_.isValid() ? playIconColor_ : iconColor();
        button->setIcon(icons_->icon(buttonIconName(button), color));
    }
}

void PlayerBar::applyTheme(const Theme* theme) {
    if (theme == nullptr) {
        iconColor_ = {};
        playIconColor_ = {};
        seekSlider->setColors(std::nullopt);
        volume->slider->setColors(std::nullopt);
        refreshIcons();
        return;
    }
    const auto token = [theme](const char* name) { return theme->color(QString::fromLatin1(name)); };
    const Rgba text = token("player_text");
    const Rgba top = token("player_top");
    const Rgba bottom = token("player_bottom");
    const Rgba accent = token("accent");
    const Rgba alt = token("accent_alt");
    iconColor_ = text.toQColor();
    playIconColor_ = token("on_accent").toQColor();
    const auto readable = [&](const Rgba& c) { return contrast(c, top) >= 3.0 && contrast(c, bottom) >= 3.0; };
    const auto alpha = [](const Rgba& c, int a) {
        QColor color = c.toQColor();
        color.setAlpha(a);
        return color;
    };
    SeekColors seek;
    if (readable(accent)) {
        // Naglasak se vidi na plejeru: odsvirani deo u bojama teme (kao u PyQt6 verziji).
        seek.fillTo = accent.toQColor();
        seek.fillFrom = (readable(alt) ? alt : accent).toQColor();
    } else {
        // Jak gradijent iste boje kao naglasak: traka u boji teksta plejera, blago obojena.
        seek.fillTo = text.toQColor();
        seek.fillFrom = mix(text, alt, 0.35).toQColor();
    }
    seek.track = alpha(text, 55);
    seek.knob = text.toQColor();
    seek.knobFrom = alt.toQColor();
    seek.knobTo = accent.toQColor();
    seek.glow = seek.fillTo;
    seekSlider->setColors(seek);
    volume->slider->setColors(VolumeColors{seek.fillFrom, seek.fillTo, alpha(text, 45), seek.fillTo});
    refreshIcons();
}

void PlayerBar::refreshIcons() {
    transport_.stop->setIcon(menuIcon(QStringLiteral("stop")));
    transport_.previous->setIcon(menuIcon(QStringLiteral("previous")));
    transport_.next->setIcon(menuIcon(QStringLiteral("next")));
    transport_.shuffle->setIcon(menuIcon(QStringLiteral("shuffle")));
    updateModes(transport_.shuffle->isChecked(), repeatMode_);
    onState(controller_->state());
    volume->refreshIcons();
    syncButtons();
}

void PlayerBar::updateModes(bool shuffle, const QString& repeat) {
    repeatMode_ = repeat;
    transport_.shuffle->setChecked(shuffle);
    transport_.shuffle->setToolTip(shuffle ? QStringLiteral("Shuffle: on (S)") : QStringLiteral("Shuffle: off (S)"));
    QAction* action = transport_.repeat;
    action->setChecked(repeat != u"off");
    action->setIcon(menuIcon(repeat == u"track" ? QStringLiteral("repeat-one") : QStringLiteral("repeat")));
    QString label = QStringLiteral("Repeat");
    if (repeat == u"off") label = QStringLiteral("Repeat: off");
    if (repeat == u"playlist") label = QStringLiteral("Repeat: playlist");
    if (repeat == u"track") label = QStringLiteral("Repeat: track");
    action->setToolTip(label + QStringLiteral(" (R)"));
}

void PlayerBar::showTime(qint64 position) {
    timeLabel->setText(formatMs(position));
    const bool live = info_ && info_->durationMs <= 0 && info_->uri.contains(QStringLiteral("://"));
    totalLabel->setText(duration_ > 0 ? formatMs(duration_) : live ? QStringLiteral("LIVE") : kUnknownTime);
}

void PlayerBar::onState(PlaybackState state) {
    const bool busy = state == PlaybackState::Playing || state == PlaybackState::Opening;
    QAction* action = transport_.playPause;
    action->setIcon(menuIcon(busy ? QStringLiteral("pause") : QStringLiteral("play")));
    action->setText(busy ? QStringLiteral("Pause") : QStringLiteral("Play"));
    action->setToolTip(busy ? QStringLiteral("Pause (Space)") : QStringLiteral("Play (Space)"));
    seekSlider->setDuration(duration_, controller_->seekable());
    seekSlider->setPlaying(state == PlaybackState::Playing);
    volume->setPlaying(state == PlaybackState::Playing);
    syncButtons();
    if (state == PlaybackState::Stopped) {
        seekSlider->setLive(false);
        seekSlider->setWaveform(std::nullopt);
    }
}

void PlayerBar::applySeekBar(const AppearanceSettings& settings, WaveformService* waveforms) {
    if (waveforms != waveforms_) {
        if (waveforms_) disconnect(waveforms_, nullptr, this, nullptr);
        waveforms_ = waveforms;
        if (waveforms_) {
            connect(waveforms_, &WaveformService::waveformReady, this, &PlayerBar::onWaveform);
            connect(waveforms_, &WaveformService::waveformProgress, this, &PlayerBar::onWaveform);
        }
    }
    const SeekSlider::Look look = SeekSlider::lookFromName(settings.seekBar);
    const bool changed = look != seekSlider->look();
    seekSlider->setLook(look);
    seekSlider->setShape(SeekSlider::shapeFromName(settings.waveformStyle));
    seekSlider->setFilePulse(settings.seekBarPulse);
    if (changed) requestWaveform();
}

void PlayerBar::requestWaveform() {
    if (!waveforms_) return;
    // Klasičan izgled: progress bar ne traži talas (mini plejer ga može tražiti sam).
    if (seekSlider->look() != SeekSlider::Look::Waveform || !info_ || seekSlider->live()) return;
    if (seekSlider->waveform() && seekSlider->waveform()->uri == info_->uri && seekSlider->waveform()->progress >= 1.0) {
        return;
    }
    seekSlider->setWaveform(std::nullopt);
    waveforms_->request(info_->uri);
}

void PlayerBar::onWaveform(const Waveform& waveform) {
    if (!info_ || waveform.uri != info_->uri) return;   // talas pesme koja više ne svira
    seekSlider->setWaveform(waveform);
}

void PlayerBar::onPosition(qint64 ms) {
    seekSlider->setPosition(ms);
    if (!seekSlider->dragging()) showTime(ms);
}

void PlayerBar::onDuration(qint64 ms) {
    duration_ = ms;
    seekSlider->setDuration(ms, controller_->seekable());
    showTime(controller_->position());
}

void PlayerBar::showTrackText() {
    if (!info_) {
        titleLabel->setFullText(kEmptyTitle);
        subtitleLabel->setFullText(kEmptySubtitle);
        return;
    }
    const QString streamTitle = controller_->streamTitle();
    const QString hint = nameHint_ ? nameHint_(info_->uri) : QString();
    titleLabel->setFullText(displayTitle(*info_, streamTitle, hint));
    subtitleLabel->setFullText(displaySubtitle(*info_, streamTitle, hint));
}

void PlayerBar::onCover(const QString& uri, const QImage& image) {
    if (uri != coverUri_) return;   // stigao omot pesme koja više ne svira
    if (image.isNull()) {
        coverLabel->hide();
        coverBalance_->hide();
        return;
    }
    const qreal ratio = devicePixelRatioF();
    QPixmap pixmap = QPixmap::fromImage(image).scaled(static_cast<int>(kCoverSize * ratio),
                                                      static_cast<int>(kCoverSize * ratio), Qt::KeepAspectRatio,
                                                      Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(ratio);
    coverLabel->setPixmap(pixmap);
    coverLabel->setToolTip(uri);
    coverLabel->show();
    coverBalance_->show();
}

void PlayerBar::onTrack(const EngineTrackInfo& info) {
    if (coverUri_ != info.uri) {
        coverUri_ = info.uri.contains(QStringLiteral("://")) ? QString() : info.uri;
        if (coverUri_.isEmpty()) {
            coverLabel->hide();
            coverBalance_->hide();
        } else if (coverLoader_ != nullptr) {
            onCover(coverUri_, {});
            coverLoader_->request(coverUri_);
        }
    }
    info_ = info;
    showTrackText();
    duration_ = info.durationMs;
    seekSlider->setDuration(info.durationMs, info.seekable);
    // Radio (beskrajan stream) nema talas, samo puls; fajl dobija talas iz servisa.
    seekSlider->setLive(info.durationMs <= 0 && info.uri.contains(QStringLiteral("://")));
    if (!seekSlider->waveform() || seekSlider->waveform()->uri != info.uri) seekSlider->setWaveform(std::nullopt);
    requestWaveform();
    showTime(0);
}

}  // namespace aw
