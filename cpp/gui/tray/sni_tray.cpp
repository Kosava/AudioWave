// cpp/gui/tray/sni_tray.cpp
#include "tray/sni_tray.h"

#include <cstdlib>

#include <unistd.h>

#include <QBuffer>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLoggingCategory>
#include <QtEndian>

namespace aw {

Q_LOGGING_CATEGORY(lcSni, "audiowave.gui.sni_tray")

namespace {

const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kIntrospectable = QStringLiteral("org.freedesktop.DBus.Introspectable");
const QString kUnknownMethod = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
const QString kUnknownProperty = QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty");
const QString kInvalidArgs = QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs");
const QString kAppIconName = QStringLiteral("audiowave");
constexpr int kIconSizes[] = {16, 22, 24, 32, 48, 64};

const QSet<QString>& qtHosts() {
    static const QSet<QString> hosts{QStringLiteral("plasmashell"), QStringLiteral("lxqt-panel"),
                                     QStringLiteral("ukui-panel"),  QStringLiteral("dde-dock"),
                                     QStringLiteral("latte-dock"),  QStringLiteral("cutefish-statusbar"),
                                     QStringLiteral("cutefish-dock")};
    return hosts;
}

const QSet<QString>& gtkHosts() {
    static const QSet<QString> hosts{QStringLiteral("waybar"), QStringLiteral("swaybar"), QStringLiteral("sfwbar"),
                                     QStringLiteral("xfce4-panel")};
    return hosts;
}

// Interpreteri: ime panela je tada u argv[1] (npr. „python3 /usr/bin/nwg-panel“).
bool isInterpreter(QString name) {
    while (!name.isEmpty() && (name.back().isDigit() || name.back() == u'.')) name.chop(1);
    static const QSet<QString> names{QStringLiteral("python"), QStringLiteral("python3"), QStringLiteral("gjs"),
                                     QStringLiteral("node"),   QStringLiteral("perl"),    QStringLiteral("ruby"),
                                     QStringLiteral("sh"),     QStringLiteral("bash")};
    return names.contains(name);
}

// QVariant iz poruke: osnovni tip direktno, a nizovi i strukture kao QDBusArgument.
template <class T>
T argumentAs(const QVariant& value) {
    if (value.canConvert<QDBusArgument>() && value.userType() == qMetaTypeId<QDBusArgument>()) {
        return qdbus_cast<T>(value.value<QDBusArgument>());
    }
    return value.value<T>();
}

QVariantMap filtered(const QVariantMap& props, const QStringList& names) {
    if (names.isEmpty()) return props;
    QVariantMap out;
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        if (names.contains(it.key())) out.insert(it.key(), it.value());
    }
    return out;
}

bool reply(const QDBusConnection& bus, const QDBusMessage& message, const QVariantList& values = {}) {
    if (!message.isReplyRequired()) return true;
    return bus.send(message.createReply(values));
}

bool replyError(const QDBusConnection& bus, const QDBusMessage& message, const QString& name, const QString& text) {
    if (!message.isReplyRequired()) return true;
    return bus.send(message.createErrorReply(name, text));
}

// org.freedesktop.DBus.Properties nad mapom svojstava jednog interfejsa.
bool propertiesCall(const QDBusConnection& bus, const QDBusMessage& message, const QString& iface,
                    const QVariantMap& props) {
    const QString member = message.member();
    const QVariantList args = message.arguments();
    if (member == u"Get" && args.size() == 2) {
        const QString name = args.at(1).toString();
        if (args.at(0).toString() != iface || !props.contains(name)) {
            return replyError(bus, message, kUnknownProperty, args.at(0).toString() + u'.' + name);
        }
        return reply(bus, message, {QVariant::fromValue(QDBusVariant(props.value(name)))});
    }
    if (member == u"GetAll" && args.size() == 1) {
        return reply(bus, message, {args.at(0).toString() == iface ? props : QVariantMap()});
    }
    if (member == u"Set") {
        return replyError(bus, message, QStringLiteral("org.freedesktop.DBus.Error.PropertyReadOnly"),
                          QStringLiteral("Properties are read-only"));
    }
    return replyError(bus, message, kUnknownMethod, member);
}

// /StatusNotifierItem: sve pozive prosleđuje ikoni.
class SniItemObject : public QDBusVirtualObject {
public:
    SniItemObject(SniTray* tray) : QDBusVirtualObject(tray), tray_(tray) {}
    QString introspect(const QString&) const override { return sniIntrospection(); }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection&) override { return tray_->handleItem(message); }

private:
    SniTray* tray_;
};

}  // namespace

// ---- D-Bus tipovi -------------------------------------------------------------------------

QDBusArgument& operator<<(QDBusArgument& argument, const SniPixmap& value) {
    argument.beginStructure();
    argument << value.width << value.height << value.data;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, SniPixmap& value) {
    argument.beginStructure();
    argument >> value.width >> value.height >> value.data;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const SniToolTip& value) {
    argument.beginStructure();
    argument << value.iconName << value.pixmaps << value.title << value.body;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, SniToolTip& value) {
    argument.beginStructure();
    argument >> value.iconName >> value.pixmaps >> value.title >> value.body;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuItem& value) {
    argument.beginStructure();
    argument << value.id << value.properties;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuItem& value) {
    argument.beginStructure();
    argument >> value.id >> value.properties;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuLayout& value) {
    argument.beginStructure();
    argument << value.id << value.properties;
    argument.beginArray(QMetaType::fromType<QDBusVariant>());
    for (const DBusMenuLayout& child : value.children) argument << QDBusVariant(QVariant::fromValue(child));
    argument.endArray();
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuLayout& value) {
    argument.beginStructure();
    argument >> value.id >> value.properties;
    argument.beginArray();
    value.children.clear();
    while (!argument.atEnd()) {
        QDBusVariant child;
        argument >> child;
        value.children.append(argumentAs<DBusMenuLayout>(child.variant()));
    }
    argument.endArray();
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuEvent& value) {
    argument.beginStructure();
    argument << value.id << value.eventId << value.data << value.timestamp;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuEvent& value) {
    argument.beginStructure();
    argument >> value.id >> value.eventId >> value.data >> value.timestamp;
    argument.endStructure();
    return argument;
}

void registerTrayDBusTypes() {
    static const bool done = [] {
        qDBusRegisterMetaType<SniPixmap>();
        qDBusRegisterMetaType<SniPixmaps>();
        qDBusRegisterMetaType<SniToolTip>();
        qDBusRegisterMetaType<DBusMenuItem>();
        qDBusRegisterMetaType<DBusMenuItems>();
        qDBusRegisterMetaType<DBusMenuLayout>();
        qDBusRegisterMetaType<DBusMenuEvent>();
        qDBusRegisterMetaType<DBusMenuEvents>();
        return true;
    }();
    Q_UNUSED(done);
}

// ---- pomoćne funkcije -------------------------------------------------------------------------

SniPixmaps iconPixmaps(const QIcon& icon) {
    SniPixmaps pixmaps;
    for (int size : kIconSizes) {
        const QImage image = icon.pixmap(QSize(size, size)).toImage().convertToFormat(QImage::Format_ARGB32);
        if (image.isNull()) continue;
        QByteArray data(image.width() * image.height() * 4, Qt::Uninitialized);
        auto* out = reinterpret_cast<uchar*>(data.data());
        for (int y = 0; y < image.height(); ++y) {
            const auto* line = reinterpret_cast<const quint32*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                qToBigEndian(line[x], out);   // 0xAARRGGBB → A, R, G, B
                out += 4;
            }
        }
        pixmaps.append({image.width(), image.height(), data});
    }
    return pixmaps;
}

QByteArray pngBytes(const QIcon& icon, int size) {
    if (icon.isNull()) return {};
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    icon.pixmap(QSize(size, size)).toImage().save(&buffer, "PNG");
    return data;
}

QString menuLabel(const QString& text) {
    QString out;
    out.reserve(text.size() + 2);
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == u'&') {
            if (i + 1 < text.size() && text.at(i + 1) == u'&') {
                out.append(u'&');
                ++i;
                continue;
            }
            out.append(u'_');
        } else if (ch == u'_') {
            out.append(QStringLiteral("__"));
        } else {
            out.append(ch);
        }
    }
    return out;
}

QStringList processNames(qint64 pid, const QString& proc) {
    QStringList names;
    auto add = [&names](const QString& raw) {
        QString name = QFileInfo(raw.trimmed()).fileName();
        for (const char* ext : {".py", ".js", ".sh"}) {
            if (name.endsWith(QLatin1StringView(ext))) name.chop(static_cast<qsizetype>(qstrlen(ext)));
        }
        if (!name.isEmpty() && !names.contains(name)) names.append(name);
    };
    QFile comm(QStringLiteral("%1/%2/comm").arg(proc).arg(pid));
    if (comm.open(QIODevice::ReadOnly)) add(QString::fromUtf8(comm.readAll()));
    QStringList argv;
    QFile cmdline(QStringLiteral("%1/%2/cmdline").arg(proc).arg(pid));
    if (cmdline.open(QIODevice::ReadOnly)) {
        for (const QByteArray& part : cmdline.readAll().split('\0')) {
            if (!part.isEmpty()) argv.append(QString::fromUtf8(part));
        }
    }
    if (!argv.isEmpty()) {
        add(argv.first());
        // „python3.13“, „python3“ → interpreter; ime panela je prvi argument koji nije opcija
        if (isInterpreter(QFileInfo(argv.first()).fileName())) {
            for (qsizetype i = 1; i < argv.size(); ++i) {
                if (!argv.at(i).startsWith(u'-')) {
                    add(argv.at(i));
                    break;
                }
            }
        }
    }
    return names;
}

QString classifyHost(const QStringList& names) {
    auto matches = [](const QString& name, const QSet<QString>& hosts) {
        if (hosts.contains(name)) return true;
        // comm je skraćen na 15 znakova („cutefish-status“), pa se gleda i početak imena
        if (name.size() == 15) {
            for (const QString& host : hosts) {
                if (host.startsWith(name)) return true;
            }
        }
        return false;
    };
    for (const QString& raw : names) {
        const QString name = raw.toLower();
        if (matches(name, qtHosts())) return kHostQt;
        if (matches(name, gtkHosts())) return kHostGtk;
    }
    return {};
}

QString scrollModeFromEnv() {
    const QString value = qEnvironmentVariable("AUDIOWAVE_TRAY_SCROLL").trimmed().toLower();
    if (value.isEmpty()) return QStringLiteral("auto");
    static const QStringList modes{QStringLiteral("auto"), QStringLiteral("invert"), QStringLiteral("up"),
                                   QStringLiteral("down")};
    if (!modes.contains(value)) {
        qCWarning(lcSni, "tray: AUDIOWAVE_TRAY_SCROLL='%s' is not one of auto, invert, up, down; using auto",
                  qUtf8Printable(value));
        return QStringLiteral("auto");
    }
    return value;
}

QString sniIntrospection() {
    return QStringLiteral(R"XML(  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="WindowId" type="i" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconPixmap" type="a(iiay)" access="read"/>
    <property name="IconThemePath" type="s" access="read"/>
    <property name="OverlayIconName" type="s" access="read"/>
    <property name="OverlayIconPixmap" type="a(iiay)" access="read"/>
    <property name="AttentionIconName" type="s" access="read"/>
    <property name="AttentionIconPixmap" type="a(iiay)" access="read"/>
    <property name="AttentionMovieName" type="s" access="read"/>
    <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <method name="ContextMenu"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
    <method name="Activate"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
    <method name="SecondaryActivate"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
    <method name="Scroll"><arg name="delta" type="i" direction="in"/><arg name="orientation" type="s" direction="in"/></method>
    <method name="ProvideXdgActivationToken"><arg name="token" type="s" direction="in"/></method>
    <signal name="NewTitle"/><signal name="NewIcon"/><signal name="NewAttentionIcon"/>
    <signal name="NewOverlayIcon"/><signal name="NewToolTip"/><signal name="NewMenu"/>
    <signal name="NewStatus"><arg name="status" type="s"/></signal>
  </interface>
  <interface name="com.canonical.dbusmenu">
    <property name="Version" type="u" access="read"/>
    <property name="TextDirection" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconThemePath" type="as" access="read"/>
    <method name="GetLayout"><arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="as" direction="in"/>
      <arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/></method>
    <method name="GetGroupProperties"><arg type="ai" direction="in"/><arg type="as" direction="in"/>
      <arg type="a(ia{sv})" direction="out"/></method>
    <method name="GetProperty"><arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
    <method name="Event"><arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/>
      <arg type="u" direction="in"/></method>
    <method name="EventGroup"><arg type="a(isvu)" direction="in"/><arg type="ai" direction="out"/></method>
    <method name="AboutToShow"><arg type="i" direction="in"/><arg type="b" direction="out"/></method>
    <method name="AboutToShowGroup"><arg type="ai" direction="in"/><arg type="ai" direction="out"/>
      <arg type="ai" direction="out"/></method>
    <signal name="ItemsPropertiesUpdated"><arg type="a(ia{sv})"/><arg type="a(ias)"/></signal>
    <signal name="LayoutUpdated"><arg type="u"/><arg type="i"/></signal>
    <signal name="ItemActivationRequested"><arg type="i"/><arg type="u"/></signal>
  </interface>
  <interface name="org.freedesktop.DBus.Properties">
    <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
    <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
    <method name="Set"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/></method>
  </interface>
)XML");
}

// ======================================================================
// DBusMenuExporter
// ======================================================================

DBusMenuExporter::DBusMenuExporter(QDBusConnection bus, QMenu* menu, std::function<bool()> beforeShow, QObject* parent)
    : QDBusVirtualObject(parent), bus_(std::move(bus)), menu_(menu), beforeShow_(std::move(beforeShow)) {
    update_.setSingleShot(true);
    update_.setInterval(0);
    connect(&update_, &QTimer::timeout, this, &DBusMenuExporter::emitLayout);
    watchActions();
}

QList<QAction*> DBusMenuExporter::actions() const { return menu_ ? menu_->actions() : QList<QAction*>(); }

void DBusMenuExporter::watchActions() {
    for (QAction* action : actions()) {
        if (watched_.contains(action)) continue;
        watched_.insert(action);
        connect(action, &QAction::changed, &update_, qOverload<>(&QTimer::start));
        connect(action, &QObject::destroyed, this, [this, action] { watched_.remove(action); });
    }
}

void DBusMenuExporter::emitLayout() {
    ++revision_;
    QDBusMessage signal = QDBusMessage::createSignal(kSniMenuPath, kDBusMenuIface, QStringLiteral("LayoutUpdated"));
    signal << revision_ << 0;
    bus_.send(signal);
}

QVariantMap DBusMenuExporter::itemProperties(int itemId, bool* ok) {
    if (ok != nullptr) *ok = true;
    if (itemId == 0) return {{QStringLiteral("children-display"), QStringLiteral("submenu")}};
    const QList<QAction*> all = actions();
    if (itemId < 1 || itemId > all.size()) {
        if (ok != nullptr) *ok = false;
        return {};
    }
    QAction* action = all.at(itemId - 1);
    if (action->isSeparator()) {
        return {{QStringLiteral("type"), QStringLiteral("separator")}, {QStringLiteral("visible"), action->isVisible()}};
    }
    QVariantMap props{{QStringLiteral("label"), menuLabel(action->text())},
                      {QStringLiteral("enabled"), action->isEnabled()},
                      {QStringLiteral("visible"), action->isVisible()}};
    if (action->isCheckable()) {
        props.insert(QStringLiteral("toggle-type"), QStringLiteral("checkmark"));
        props.insert(QStringLiteral("toggle-state"), action->isChecked() ? 1 : 0);
    }
    const QIcon icon = action->icon();
    if (!icon.isNull()) {
        auto cached = icons_.find(itemId);
        if (cached == icons_.end() || cached->first != icon.cacheKey()) {
            cached = icons_.insert(itemId, {icon.cacheKey(), pngBytes(icon)});
        }
        if (!cached->second.isEmpty()) props.insert(QStringLiteral("icon-data"), cached->second);
    }
    return props;
}

DBusMenuLayout DBusMenuExporter::layout(int itemId, int depth, const QStringList& names) {
    DBusMenuLayout item;
    item.id = itemId;
    item.properties = filtered(itemProperties(itemId), names);
    if (itemId == 0 && depth != 0) {
        const int count = static_cast<int>(actions().size());
        for (int i = 1; i <= count; ++i) item.children.append(layout(i, depth - 1, names));
    }
    return item;
}

void DBusMenuExporter::trigger(int itemId) {
    const QList<QAction*> all = actions();
    if (itemId < 1 || itemId > all.size()) return;
    QPointer<QAction> action = all.at(itemId - 1);
    if (action->isEnabled() && !action->isSeparator()) {
        QTimer::singleShot(0, this, [action] {   // posle odgovora panelu (Quit gasi aplikaciju)
            if (action) action->trigger();
        });
    }
}

QString DBusMenuExporter::introspect(const QString&) const { return sniIntrospection(); }

bool DBusMenuExporter::handleMessage(const QDBusMessage& message, const QDBusConnection& connection) {
    const QString iface = message.interface();
    const QString member = message.member();
    const QVariantList args = message.arguments();
    if (iface == kProps) {
        return propertiesCall(connection, message, kDBusMenuIface,
                              {{QStringLiteral("Version"), 3u},
                               {QStringLiteral("TextDirection"), QStringLiteral("ltr")},
                               {QStringLiteral("Status"), QStringLiteral("normal")},
                               {QStringLiteral("IconThemePath"), QStringList()}});
    }
    if (iface == kIntrospectable) {
        return reply(connection, message, {QStringLiteral("<node>\n") + sniIntrospection() + QStringLiteral("</node>\n")});
    }
    watchActions();
    const int count = static_cast<int>(actions().size());
    if (member == u"GetLayout" && args.size() == 3) {
        const int parent = args.at(0).toInt();
        if (parent != 0 && (parent < 1 || parent > count)) {
            return replyError(connection, message, kInvalidArgs, QStringLiteral("No menu item %1").arg(parent));
        }
        const DBusMenuLayout tree = layout(parent, args.at(1).toInt(), args.at(2).toStringList());
        return reply(connection, message, {revision_, QVariant::fromValue(tree)});
    }
    if (member == u"GetGroupProperties" && args.size() == 2) {
        QList<int> ids = argumentAs<QList<int>>(args.at(0));
        const QStringList names = args.at(1).toStringList();
        if (ids.isEmpty()) {
            for (int i = 0; i <= count; ++i) ids.append(i);
        }
        DBusMenuItems out;
        for (int id : ids) {
            bool ok = false;
            const QVariantMap props = itemProperties(id, &ok);
            if (ok) out.append({id, filtered(props, names)});
        }
        return reply(connection, message, {QVariant::fromValue(out)});
    }
    if (member == u"GetProperty" && args.size() == 2) {
        bool ok = false;
        const QVariantMap props = itemProperties(args.at(0).toInt(), &ok);
        const QString name = args.at(1).toString();
        if (!ok || !props.contains(name)) {
            return replyError(connection, message, kInvalidArgs,
                              QStringLiteral("Item %1 has no property %2").arg(args.at(0).toInt()).arg(name));
        }
        return reply(connection, message, {QVariant::fromValue(QDBusVariant(props.value(name)))});
    }
    if (member == u"Event" && args.size() == 4) {
        const int id = args.at(0).toInt();
        const QString event = args.at(1).toString();
        if (event == u"clicked") {
            trigger(id);
        } else if (event == u"opened" && id == 0 && beforeShow_ && beforeShow_()) {
            update_.start();
        }
        return reply(connection, message);
    }
    if (member == u"EventGroup" && args.size() == 1) {
        const DBusMenuEvents events = argumentAs<DBusMenuEvents>(args.at(0));
        QList<int> errors;
        for (const DBusMenuEvent& event : events) {
            if (event.id < 0 || event.id > count) {
                errors.append(event.id);
            } else if (event.eventId == u"clicked") {
                trigger(event.id);
            }
        }
        return reply(connection, message, {QVariant::fromValue(errors)});
    }
    if (member == u"AboutToShow" && args.size() == 1) {
        const bool changed = args.at(0).toInt() == 0 && beforeShow_ && beforeShow_();
        if (changed) ++revision_;
        return reply(connection, message, {changed});
    }
    if (member == u"AboutToShowGroup" && args.size() == 1) {
        const QList<int> ids = argumentAs<QList<int>>(args.at(0));
        const bool changed = ids.contains(0) && beforeShow_ && beforeShow_();
        if (changed) ++revision_;
        return reply(connection, message,
                     {QVariant::fromValue(changed ? QList<int>{0} : QList<int>()), QVariant::fromValue(QList<int>())});
    }
    return replyError(connection, message, kUnknownMethod, iface + u'.' + member);
}

// ======================================================================
// SniTray
// ======================================================================

SniTray* SniTray::create(const QIcon& icon, const QList<QAction*>& actions, QWidget* window,
                         WindowVisibleFn isWindowVisible, QObject* parent, const QDBusConnection& bus, QString* why) {
    auto fail = [why](const QString& text) -> SniTray* {
        if (why != nullptr) *why = text;
        return nullptr;
    };
    if (!bus.isConnected()) return fail(QStringLiteral("no D-Bus session bus"));
    QDBusConnectionInterface* iface = bus.interface();
    if (iface == nullptr || !iface->isServiceRegistered(kSniWatcher).value()) {
        return fail(QStringLiteral("no StatusNotifierWatcher on the session bus"));
    }
    QDBusMessage get = QDBusMessage::createMethodCall(kSniWatcher, kSniWatcherPath, kProps, QStringLiteral("Get"));
    get << kSniWatcher << QStringLiteral("IsStatusNotifierHostRegistered");
    const QDBusMessage answer = bus.call(get, QDBus::Block, kHostLookupMs);
    // Stariji watcher-i nemaju svojstvo; tada verujemo da host postoji.
    if (answer.type() == QDBusMessage::ReplyMessage && !answer.arguments().isEmpty() &&
        !answer.arguments().first().value<QDBusVariant>().variant().toBool()) {
        return fail(QStringLiteral("no panel shows StatusNotifierItem icons"));
    }
    registerTrayDBusTypes();
    auto* tray = new SniTray(icon, actions, window, std::move(isWindowVisible), parent, bus);
    if (!tray->bus_.registerVirtualObject(kSniItemPath, tray->itemObject_) ||
        !tray->bus_.registerVirtualObject(kSniMenuPath, tray->menuExporter)) {
        const QString error = tray->bus_.lastError().message();
        delete tray;
        return fail(QStringLiteral("cannot publish the icon objects: %1").arg(error));
    }
    return tray;
}

SniTray::SniTray(const QIcon& icon_, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
                 QObject* parent, const QDBusConnection& bus)
    : TrayBase(icon_, actions, window, std::move(isWindowVisible), parent),
      bus_(bus),
      service_(QStringLiteral("org.kde.StatusNotifierItem-%1-1").arg(::getpid())),
      pixmaps_(iconPixmaps(icon_)),
      iconName_(QIcon::hasThemeIcon(kAppIconName) ? kAppIconName : QString()) {
    scrollMode = scrollModeFromEnv();
    itemObject_ = new SniItemObject(this);
    menuExporter = new DBusMenuExporter(bus_, menu, [this] { return updateToggleText(); }, this);
    // Panel restartovan (watcher dobio novog vlasnika): prijavi se ponovo.
    auto* watcher = new QDBusServiceWatcher(kSniWatcher, bus_, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        if (!ownsName_) return;
        registered_ = false;
        QTimer::singleShot(0, this, &SniTray::registerWithWatcher);
    });
    setTrack({}, {}, QStringLiteral("Stopped"));
}

SniTray::~SniTray() {
    if (ownsName_) bus_.unregisterService(service_);
    bus_.unregisterObject(kSniItemPath);
    bus_.unregisterObject(kSniMenuPath);
}

void SniTray::setVisible(bool visible) {
    wanted_ = visible;
    if (visible && !ownsName_) {
        ownsName_ = true;
        if (!bus_.registerService(service_)) {
            qCWarning(lcSni, "tray: cannot own %s: %s", qUtf8Printable(service_), qUtf8Printable(bus_.lastError().message()));
        }
        registerWithWatcher();
    } else if (!visible && ownsName_) {
        ownsName_ = false;
        registered_ = false;
        bus_.unregisterService(service_);
    }
}

void SniTray::registerWithWatcher() {
    if (!ownsName_) return;
    QDBusMessage call = QDBusMessage::createMethodCall(kSniWatcher, kSniWatcherPath, kSniWatcher,
                                                       QStringLiteral("RegisterStatusNotifierItem"));
    call << service_;
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (w->isError()) {
            qCWarning(lcSni, "tray: watcher refused the icon: %s", qUtf8Printable(w->error().message()));
            return;
        }
        registered_ = true;
        qCInfo(lcSni, "tray: StatusNotifierItem %s registered", qUtf8Printable(service_));
    });
}

void SniTray::sendSignal(const QString& name) {
    if (ownsName_) bus_.send(QDBusMessage::createSignal(kSniItemPath, kSniItemIface, name));
}

void SniTray::tooltipChanged() { sendSignal(QStringLiteral("NewToolTip")); }

void SniTray::iconChanged() {
    pixmaps_ = iconPixmaps(icon);
    sendSignal(QStringLiteral("NewIcon"));
}

SniToolTip SniTray::toolTip() const {
    QStringList lines;
    for (const QString& line : tooltipBody()) {
        if (!line.isEmpty()) lines.append(line.toHtmlEscaped());
    }
    return SniToolTip{iconName_, {}, tooltipTitle, lines.join(QStringLiteral("<br/>"))};
}

QVariantMap SniTray::itemProperties() const {
    return {
        {QStringLiteral("Category"), QStringLiteral("ApplicationStatus")},
        {QStringLiteral("Id"), kAppIconName},
        {QStringLiteral("Title"), QStringLiteral("AudioWave")},
        {QStringLiteral("Status"), QStringLiteral("Active")},
        {QStringLiteral("WindowId"), 0},
        {QStringLiteral("IconName"), iconName_},
        {QStringLiteral("IconPixmap"), QVariant::fromValue(pixmaps_)},
        {QStringLiteral("IconThemePath"), QString()},
        {QStringLiteral("OverlayIconName"), QString()},
        {QStringLiteral("OverlayIconPixmap"), QVariant::fromValue(SniPixmaps())},
        {QStringLiteral("AttentionIconName"), QString()},
        {QStringLiteral("AttentionIconPixmap"), QVariant::fromValue(SniPixmaps())},
        {QStringLiteral("AttentionMovieName"), QString()},
        {QStringLiteral("ToolTip"), QVariant::fromValue(toolTip())},
        {QStringLiteral("ItemIsMenu"), false},
        {QStringLiteral("Menu"), QVariant::fromValue(QDBusObjectPath(kSniMenuPath))},
    };
}

void SniTray::notify(const QString& title, const QString& message) {
    if (!isVisible()) return;
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"),
                                                       QStringLiteral("/org/freedesktop/Notifications"),
                                                       QStringLiteral("org.freedesktop.Notifications"),
                                                       QStringLiteral("Notify"));
    call << QStringLiteral("AudioWave") << 0u << iconName_ << title << message << QStringList() << QVariantMap()
         << 4000;
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (w->isError()) qCDebug(lcSni, "notification failed: %s", qUtf8Printable(w->error().message()));
    });
}

// ---- pozivi panela -------------------------------------------------------------------------

bool SniTray::handleItem(const QDBusMessage& message) {
    const QString iface = message.interface();
    const QString member = message.member();
    const QVariantList args = message.arguments();
    if (iface == kProps) return propertiesCall(bus_, message, kSniItemIface, itemProperties());
    if (iface == kIntrospectable) {
        return reply(bus_, message, {QStringLiteral("<node>\n") + sniIntrospection() + QStringLiteral("</node>\n")});
    }
    if (member == u"Activate") {
        QTimer::singleShot(0, this, &TrayBase::toggleWindow);
    } else if (member == u"SecondaryActivate") {
        QTimer::singleShot(0, this, &TrayBase::playPauseRequested);
    } else if (member == u"Scroll" && args.size() == 2) {
        onScroll(message.service(), args.at(0).toInt(), args.at(1).toString());
    } else if (member == u"ContextMenu" && args.size() == 2) {
        const int x = args.at(0).toInt();
        const int y = args.at(1).toInt();
        QTimer::singleShot(0, this, [this, x, y] { popup(x, y); });
    } else if (member == u"ProvideXdgActivationToken" && args.size() == 1) {
        activationToken = args.at(0).toString();
    } else {
        return replyError(bus_, message, kUnknownMethod, iface + u'.' + member);
    }
    return reply(bus_, message);
}

void SniTray::popup(int x, int y) {
    updateToggleText();
    if (menu) menu->popup(QPoint(x, y));
}

// ---- točkić miša ------------------------------------------------------------------------------

void SniTray::onScroll(const QString& sender, int delta, const QString& orientation) {
    // Jednom po vezi panela: saznaj koji je to panel, pa primeni.
    if (sender.isEmpty() || scrollHosts.contains(sender) || !bus_.isConnected()) {
        scroll(delta, orientation, scrollHosts.value(sender));
        return;
    }
    auto& waiting = scrollWaiting_[sender];
    waiting.append({delta, orientation});
    if (waiting.size() == 1) lookupHost(sender);   // prvi točkić ovog panela: pitaj magistralu ko je
}

void SniTray::lookupHost(const QString& sender) {
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                       QStringLiteral("org.freedesktop.DBus"),
                                                       QStringLiteral("GetConnectionUnixProcessID"));
    call << sender;
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, sender](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (w->isError()) {
            hostFound(sender, {}, QStringLiteral("? (%1)").arg(w->error().name()), 0);
            return;
        }
        const qint64 pid = QDBusPendingReply<uint>(*w).value();
        const QStringList names = lookupProcessNames ? lookupProcessNames(pid) : QStringList();
        // u logu ime panela, ne interpretera („waybar“, a ne „python3“)
        QString label = names.isEmpty() ? QStringLiteral("?") : names.first();
        for (const QString& name : names) {
            if (!isInterpreter(name)) {
                label = name;
                break;
            }
        }
        hostFound(sender, classifyHost(names), label, pid);
    });
    QTimer::singleShot(kHostLookupMs, this, [this, sender] { hostFound(sender, {}, QStringLiteral("? (no answer)"), 0); });
}

void SniTray::hostFound(const QString& sender, const QString& kind, const QString& name, qint64 pid) {
    if (scrollHosts.contains(sender)) return;   // već rešeno (kasni odgovor ili tajmer)
    scrollHosts.insert(sender, kind);
    const QString how = kind == kHostQt    ? QStringLiteral("Qt panel, positive = up")
                        : kind == kHostGtk ? QStringLiteral("GTK panel, positive = down")
                                           : QStringLiteral("unknown panel, direction guessed from delta size");
    const QString override_ = scrollMode == u"auto" ? QString() : QStringLiteral("; AUDIOWAVE_TRAY_SCROLL=") + scrollMode;
    qCInfo(lcSni, "tray: mouse wheel from %s (pid %s): %s%s", qUtf8Printable(name),
           pid ? qUtf8Printable(QString::number(pid)) : "?", qUtf8Printable(how), qUtf8Printable(override_));
    const auto waiting = scrollWaiting_.take(sender);
    for (const auto& [delta, orientation] : waiting) scroll(delta, orientation, kind);
}

void SniTray::scroll(int delta, const QString& orientation, const QString& host) {
    scrollEvents.append({delta, orientation});
    if (orientation.toLower() != u"vertical" || delta == 0) return;
    const QString kind = !host.isEmpty() ? host : (std::abs(delta) < kSmallDelta ? kHostGtk : kHostQt);
    bool positiveUp = kind == kHostQt;
    if (scrollMode == u"invert") {
        positiveUp = !positiveUp;
    } else if (scrollMode == u"up" || scrollMode == u"down") {
        positiveUp = scrollMode == u"up";
    }
    const int louder = positiveUp ? delta : -delta;
    int steps = 0;
    if (kind == kHostQt) {   // angleDelta: sabiraj do punog zuba (touchpad)
        wheel_ += louder;
        steps = wheel_ / kWheelStep;   // ka nuli, kao int() u Pythonu
        wheel_ -= steps * kWheelStep;
    } else {   // jedan poziv = jedan korak
        steps = louder > 0 ? 1 : -1;
        wheel_ = 0;
    }
    if (steps != 0) emit volumeScrolled(steps);
}

}  // namespace aw
