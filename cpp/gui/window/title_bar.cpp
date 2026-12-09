// cpp/gui/window/title_bar.cpp
#include "window/title_bar.h"

#include <algorithm>

#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace aw {

namespace {

// Filter na nivou aplikacije (tasteri idu prozoru, ne traci): samo prosleđuje traci.
class KeyWatcher : public QObject {
public:
    using Handler = std::function<bool(QObject*, QEvent*)>;
    KeyWatcher(Handler handler, QObject* parent) : QObject(parent), handler_(std::move(handler)) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override { return handler_(watched, event); }

private:
    Handler handler_;
};

bool popupOpen() {
    return QApplication::activePopupWidget() != nullptr;
}

}  // namespace

TitleBar::TitleBar(QMainWindow* window, QMenuBar* menus, IconFactory icons, QWidget* parent)
    : QWidget(parent), window_(window), source_(menus), icons_(std::move(icons)) {
    setObjectName(QStringLiteral("titleBar"));
    setAttribute(Qt::WA_StyledBackground);

    caption = new QWidget(this);
    caption->setObjectName(QStringLiteral("titleBarCaption"));
    caption->setAttribute(Qt::WA_StyledBackground);

    menuButton = button("titleBarMenu", QStringLiteral("Menu (Alt shows the menu bar)"));
    connect(menuButton, &QToolButton::clicked, this,
            [this] { popupMainMenu(menuButton->mapToGlobal(QPoint(0, menuButton->height() + 2))); });

    logo = new QLabel(caption);
    logo->setObjectName(QStringLiteral("titleBarLogo"));
    logo->setScaledContents(true);
    logo->setCursor(Qt::PointingHandCursor);
    logo->setAttribute(Qt::WA_Hover);   // blago osvetljenje pod mišem: vidi se da je ikonica dugme
    logo->setToolTip(QStringLiteral("Menu"));
    logo->installEventFilter(this);   // klik na ikonicu otvara glavni meni

    menuRow = new QWidget(this);
    menuRow->setObjectName(QStringLiteral("titleBarMenuRow"));
    menuRow->setAttribute(Qt::WA_StyledBackground);
    auto* menuLayout = new QHBoxLayout(menuRow);
    menuLayout->setContentsMargins(4, 0, 4, 0);
    menuLayout->setSpacing(0);

    menuBar = new QMenuBar(this);
    menuBar->setObjectName(QStringLiteral("titleBarMenus"));
    menuBar->setNativeMenuBar(false);
    menuBar->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);

    mainMenu_ = new QMenu(this);
    mainMenu_->setObjectName(QStringLiteral("titleBarMainMenu"));
    connect(mainMenu_, &QMenu::aboutToShow, this, &TitleBar::fillMainMenu);

    title = new ElidedLabel(window->windowTitle(), caption);
    title->setObjectName(QStringLiteral("titleBarTitle"));
    title->setAlignment(Qt::AlignCenter);
    title->setAttribute(Qt::WA_TransparentForMouseEvents);   // prevlačenje naslova pomera prozor
    QFont titleFont = title->font();
    titleFont.setWeight(QFont::DemiBold);
    titleFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
    title->setFont(titleFont);

    minimizeButton = button("titleBarMinimize", QStringLiteral("Minimize"));
    maximizeButton = button("titleBarMaximize", QStringLiteral("Maximize"));
    closeButton = button("titleBarClose", QStringLiteral("Close"));
    connect(minimizeButton, &QToolButton::clicked, window_, &QWidget::showMinimized);
    connect(maximizeButton, &QToolButton::clicked, this, &TitleBar::toggleMaximize);
    connect(closeButton, &QToolButton::clicked, window_, &QWidget::close);

    captionLayout_ = new QHBoxLayout(caption);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(caption);
    outer->addWidget(menuRow);

    connect(window_, &QWidget::windowTitleChanged, title, &ElidedLabel::setFullText);
    window_->installEventFilter(this);
    source_->installEventFilter(this);
    caption->installEventFilter(this);
    menuRow->installEventFilter(this);
    syncMenus();
    relayout();
    setActive(window_->isActiveWindow());
}

TitleBar::~TitleBar() {
    watchKeys(false);
}

TitleBar::Style TitleBar::styleFromName(const QString& name) {
    return name == u"modern" ? Style::Modern : Style::Classic;
}

QToolButton* TitleBar::button(const char* name, const QString& tip) {
    auto* b = new QToolButton(caption);
    b->setObjectName(QString::fromLatin1(name));
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setToolTip(tip);
    return b;
}

void TitleBar::setStyle(Style style) {
    if (style == style_) return;
    style_ = style;
    relayout();
}

void TitleBar::setMenuBarAlwaysVisible(bool visible) {
    if (visible == menuBarAlways_) return;
    menuBarAlways_ = visible;
    relayout();
}

void TitleBar::setMenuButtonVisible(bool visible) {
    if (visible == menuButtonVisible_) return;
    menuButtonVisible_ = visible;
    relayout();
}

bool TitleBar::hidesMenuRow() const {
    return style_ == Style::Classic && !menuBarAlways_;
}

bool TitleBar::menuRowShown() const {
    return style_ == Style::Classic && (menuBarAlways_ || revealed_);
}

void TitleBar::revealMenuRow() {
    if (!hidesMenuRow() || revealed_) return;
    revealed_ = true;
    menuRow->setMaximumHeight(QWIDGETSIZE_MAX);
    // Raspored odmah, da meni otvoren sa Alt+slovo iskoči ispod svog naslova, a ne ispod trake.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
}

void TitleBar::collapseMenuRow() {
    altDown_ = false;
    if (!hidesMenuRow() || !revealed_) return;
    revealed_ = false;
    menuRow->setMaximumHeight(0);   // ne hide(): prečice iz menija moraju da rade i dok se red ne vidi
}

void TitleBar::relayout() {
    const bool classic = style_ == Style::Classic;
    // Raspored reda sa naslovom (dugmad i logo ostaju isti objekti, samo se premeštaju).
    while (captionLayout_->count() > 0) delete captionLayout_->takeAt(0);
    auto* menuLayout = static_cast<QHBoxLayout*>(menuRow->layout());
    while (menuLayout->count() > 0) delete menuLayout->takeAt(0);

    const int logoSize = classic ? 18 : 22;
    logo->setFixedSize(logoSize, logoSize);
    const QSize buttonSize = classic ? QSize(26, 22) : QSize(34, 26);
    for (QToolButton* b : {menuButton, minimizeButton, maximizeButton, closeButton}) {
        b->setFixedSize(buttonSize);
        b->setIconSize(classic ? QSize(14, 14) : QSize(16, 16));
    }

    if (classic) {
        constexpr int kSpacing = 4;
        captionLayout_->setContentsMargins(6, 0, 6, 0);
        captionLayout_->setSpacing(kSpacing);
        // Levo ☰ (ako nije isključeno u podešavanjima) i ikonica; klik na ikonicu otvara meni i bez ☰.
        int left = logoSize;
        int leftItems = 1;
        if (menuButtonVisible_) {
            captionLayout_->addWidget(menuButton, 0, Qt::AlignVCenter);
            left += buttonSize.width();
            ++leftItems;
        }
        captionLayout_->addWidget(logo, 0, Qt::AlignVCenter);
        // Prazno mesto: levo i desno (tri dugmeta) zauzimaju isto, pa je naslov tačno u sredini.
        // (Razmak se računa samo između pravih elemenata, ne i oko praznog mesta.)
        const int balance = 3 * buttonSize.width() + 2 * kSpacing - left - (leftItems - 1) * kSpacing;
        captionLayout_->addSpacing(std::max(balance, 0));
        captionLayout_->addWidget(title, 1);
        captionLayout_->addWidget(minimizeButton, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(maximizeButton, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(closeButton, 0, Qt::AlignVCenter);
        caption->setFixedHeight(kCaptionHeight);
        menuButton->setVisible(menuButtonVisible_);
        menuBar->setParent(menuRow);
        menuLayout->addWidget(menuBar, 0, Qt::AlignVCenter);
        menuLayout->addStretch(1);
        menuRow->setMaximumHeight(menuBarAlways_ || revealed_ ? QWIDGETSIZE_MAX : 0);
        menuRow->show();
        menuBar->show();
    } else {
        revealed_ = false;
        captionLayout_->setContentsMargins(10, 0, 6, 0);
        captionLayout_->setSpacing(6);
        menuButton->hide();   // meniji su već u redu sa naslovom
        menuBar->setParent(caption);
        captionLayout_->addWidget(logo, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(menuBar, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(title, 1);
        captionLayout_->addWidget(minimizeButton, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(maximizeButton, 0, Qt::AlignVCenter);
        captionLayout_->addWidget(closeButton, 0, Qt::AlignVCenter);
        caption->setFixedHeight(kHeight);
        menuRow->hide();
        menuBar->show();
    }
    watchKeys(hidesMenuRow());
    if (!logoIcon_.isNull()) setLogo(logoIcon_);
    repolish();
    refreshIcons();
    updateGeometry();
}

void TitleBar::setActive(bool active) {
    active_ = active;
    repolish();
    refreshIcons();
}

void TitleBar::repolish() {
    // Stil (base.qss) bira boje po svojstvima: classic/modern i aktivan/neaktivan prozor.
    const bool classic = style_ == Style::Classic;
    for (QWidget* w : {static_cast<QWidget*>(this), caption, menuRow}) {
        w->setProperty("classic", classic);
        w->setProperty("active", active_);
    }
    for (QWidget* w : {static_cast<QWidget*>(this), caption, menuRow, static_cast<QWidget*>(title),
                       static_cast<QWidget*>(menuButton), static_cast<QWidget*>(minimizeButton),
                       static_cast<QWidget*>(maximizeButton), static_cast<QWidget*>(closeButton)}) {
        w->style()->unpolish(w);
        w->style()->polish(w);
        w->update();
    }
}

void TitleBar::setCaptionColors(const QColor& active, const QColor& inactive) {
    activeColor_ = active;
    inactiveColor_ = inactive;
    refreshIcons();
}

QColor TitleBar::captionColor() const {
    if (style_ == Style::Classic && !active_ && inactiveColor_.isValid()) return inactiveColor_;
    return activeColor_;
}

void TitleBar::setLogo(const QIcon& icon) {
    logoIcon_ = icon;
    logo->setPixmap(icon.pixmap(logo->size() * devicePixelRatioF()));
}

void TitleBar::refreshIcons() {
    if (!icons_) return;
    const QColor color = captionColor();
    menuButton->setIcon(icons_(QStringLiteral("menu"), color));
    minimizeButton->setIcon(icons_(QStringLiteral("window-minimize"), color));
    closeButton->setIcon(icons_(QStringLiteral("window-close"), color));
    syncMaximize();
}

void TitleBar::syncMenus() {
    // Isti meniji kao u traci menija prozora (i oni koje pluginovi dodaju kasnije).
    menuBar->clear();
    for (QAction* action : source_->actions()) {
        menuBar->addAction(action);
        if (QMenu* menu = action->menu()) {
            connect(menu, &QMenu::aboutToHide, this, &TitleBar::menuClosed, Qt::UniqueConnection);
        }
    }
}

void TitleBar::fillMainMenu() {
    // Svaki put iznova: pluginovi i podešavanja menjaju menije (npr. meni Plugins se pojavi kasnije).
    mainMenu_->clear();
    for (QAction* action : source_->actions()) mainMenu_->addAction(action);
}

void TitleBar::popupMainMenu(const QPoint& globalPos) {
    mainMenu_->popup(globalPos);
}

void TitleBar::menuClosed() {
    // Meni iz reda (otvoren preko Alt-a ili klikom dok je red bio prikazan) je zatvoren: red se
    // sakrije, osim ako je već otvoren sledeći meni (prelazak mišem sa File na Edit).
    if (!hidesMenuRow() || !revealed_) return;
    QTimer::singleShot(0, this, [this] {
        if (!popupOpen()) collapseMenuRow();
    });
}

void TitleBar::syncMaximize() {
    const bool maximized = window_->isMaximized();
    maximizeButton->setToolTip(maximized ? QStringLiteral("Restore") : QStringLiteral("Maximize"));
    if (icons_) {
        maximizeButton->setIcon(
            icons_(maximized ? QStringLiteral("window-restore") : QStringLiteral("window-maximize"), captionColor()));
    }
}

void TitleBar::toggleMaximize() {
    if (window_->isMaximized()) {
        window_->showNormal();
    } else {
        window_->showMaximized();
    }
}

// ---- Alt i red sa menijima -------------------------------------------------------------------

void TitleBar::watchKeys(bool on) {
    if (on == (keyWatcher_ != nullptr)) return;
    if (on) {
        keyWatcher_ = new KeyWatcher([this](QObject* w, QEvent* e) { return handleKey(w, e); }, this);
        qApp->installEventFilter(keyWatcher_);
    } else {
        qApp->removeEventFilter(keyWatcher_);
        delete keyWatcher_;
        keyWatcher_ = nullptr;
    }
}

bool TitleBar::isMnemonic(const QKeyEvent* event) const {
    const Qt::KeyboardModifiers mods =
        event->modifiers() & (Qt::AltModifier | Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier);
    const QKeyCombination pressed(mods, static_cast<Qt::Key>(event->key()));
    for (QAction* action : menuBar->actions()) {
        if (!action->isVisible() || action->menu() == nullptr) continue;
        const QKeySequence mnemonic = QKeySequence::mnemonic(action->text());
        if (!mnemonic.isEmpty() && mnemonic[0] == pressed) return true;
    }
    return false;
}

bool TitleBar::handleKey(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride &&
        type != QEvent::MouseButtonPress) {
        return false;
    }
    if (!watched->isWidgetType() || !isVisible() || !hidesMenuRow()) return false;
    auto* widget = static_cast<QWidget*>(watched);
    if (widget->window() != window_) return false;   // otvoren meni, dijalog, drugi prozor

    if (type == QEvent::MouseButtonPress) {
        // Klik bilo gde van reda sa menijima sakrije red koji je pokazan tasterom Alt.
        if (revealed_ && !popupOpen() && widget != menuRow && !menuRow->isAncestorOf(widget)) collapseMenuRow();
        return false;
    }

    auto* key = static_cast<QKeyEvent*>(event);
    if (key->isAutoRepeat()) return false;
    if (type == QEvent::ShortcutOverride) {
        // Alt + slovo menija (Alt+F): red se pokaže pre nego što traka menija otvori taj meni.
        if (key->key() != Qt::Key_Alt && (key->modifiers() & Qt::AltModifier)) {
            altUsed_ = true;
            if (isMnemonic(key)) revealMenuRow();
        }
        return false;
    }
    if (type == QEvent::KeyPress) {
        const bool otherModifiers = key->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier);
        if (key->key() == Qt::Key_Alt && !otherModifiers) {
            altDown_ = true;
            altUsed_ = false;
            altWasRevealed_ = revealed_;
            altTimer_.start();
        } else if (key->key() == Qt::Key_Escape && revealed_ && !popupOpen()) {
            collapseMenuRow();
        } else if (altDown_) {
            altUsed_ = true;
        }
        return false;
    }
    // KeyRelease
    if (key->key() == Qt::Key_Alt && altDown_) {
        altDown_ = false;
        // Kratak „tap“ Alt-a (bez drugog tastera): pokaži red, odnosno sakrij ga ako se već video.
        if (!altUsed_ && altTimer_.isValid() && altTimer_.elapsed() < kAltTapMs) {
            if (altWasRevealed_) {
                collapseMenuRow();
            } else {
                revealMenuRow();
            }
        }
    }
    return false;
}

// ---- miš ------------------------------------------------------------------------------------

bool TitleBar::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if (watched == source_ && (type == QEvent::ActionAdded || type == QEvent::ActionRemoved)) {
        syncMenus();
    } else if (watched == window_ && type == QEvent::WindowStateChange) {
        syncMaximize();
    } else if (watched == window_ && type == QEvent::ActivationChange) {
        setActive(window_->isActiveWindow());
        if (!window_->isActiveWindow() && !popupOpen()) collapseMenuRow();
    } else if (watched == logo && type == QEvent::MouseButtonPress) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            popupMainMenu(caption->mapToGlobal(QPoint(logo->x(), caption->height())));
            return true;
        }
    } else if ((watched == caption || watched == menuRow) && event->isPointerEvent()) {
        // Prazna mesta u redovima trake pomeraju prozor kao i sama traka.
        auto* mouse = static_cast<QMouseEvent*>(event);
        switch (type) {
            case QEvent::MouseButtonPress: mousePressEvent(mouse); return mouse->isAccepted();
            case QEvent::MouseMove: mouseMoveEvent(mouse); return mouse->isAccepted();
            case QEvent::MouseButtonRelease: mouseReleaseEvent(mouse); return false;
            case QEvent::MouseButtonDblClick:
                if (watched == caption) {
                    mouseDoubleClickEvent(mouse);
                    return mouse->isAccepted();
                }
                break;
            default: break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TitleBar::contextMenuEvent(QContextMenuEvent* event) {
    // Desni klik bilo gde na traci: isti glavni meni kao ☰.
    popupMainMenu(event->globalPos());
    event->accept();
}

void TitleBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    // Pomeranje prepuštamo sistemu (radi i na Wayland-u); bez njega pomeramo sami.
    QWindow* handle = window_->windowHandle();
    if (handle != nullptr && handle->startSystemMove()) {
        event->accept();
        return;
    }
    dragFrom_ = event->globalPosition().toPoint() - window_->frameGeometry().topLeft();
    event->accept();
}

void TitleBar::mouseMoveEvent(QMouseEvent* event) {
    if (dragFrom_ && (event->buttons() & Qt::LeftButton) && !window_->isMaximized()) {
        window_->move(event->globalPosition().toPoint() - *dragFrom_);
        event->accept();
        return;
    }
    event->ignore();
}

void TitleBar::mouseReleaseEvent(QMouseEvent* event) {
    dragFrom_.reset();
    event->ignore();
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        toggleMaximize();
        event->accept();
        return;
    }
    event->ignore();
}

}  // namespace aw
