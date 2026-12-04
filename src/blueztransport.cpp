#include "blueztransport.h"
#include "models.h"
#include "platform.h"

#include <QGuiApplication>

#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

namespace blue {

namespace {

constexpr const char *kBluezService = "org.bluez";
constexpr const char *kObexService = "org.bluez.obex";
constexpr const char *kObexClientPath = "/org/bluez/obex";
constexpr const char *kObexClientIface = "org.bluez.obex.Client1";
constexpr const char *kObexMapIface = "org.bluez.obex.MessageAccess1";
constexpr const char *kObexMsgIface = "org.bluez.obex.Message1";
constexpr const char *kObexPbapIface = "org.bluez.obex.PhonebookAccess1";
constexpr const char *kObexTransferIface = "org.bluez.obex.Transfer1";
constexpr const char *kObjectManagerIface = "org.freedesktop.DBus.ObjectManager";
constexpr const char *kPropertiesIface = "org.freedesktop.DBus.Properties";

constexpr const char *kAncsNotifUuid = "9fbf120d-6301-42d9-8c58-25e699a21dbd";
constexpr const char *kAncsControlUuid = "69d1d8f3-45e1-49a8-9821-9bbdfdaad9d9";
constexpr const char *kAncsDataUuid = "22eac6e9-24d6-4bb5-be44-b36ace7c7bfb";

// obexd (outside any sandbox) reads and writes these files, so they must live
// in a directory both sides can see.
QString secureTempDir() {
    return platform::sharedRuntimeDir();
}

bool isMacLikeAlias(const QString &alias, const QString &address) {
    if (alias.isEmpty())
        return true;
    QString a = alias;
    a.replace('-', ':');
    return a.compare(address, Qt::CaseInsensitive) == 0;
}

bool looksLikeAppleDevice(const QVariantMap &props) {
    const QString name = props.value("Name").toString() + " " + props.value("Alias").toString();
    if (name.contains("iPhone", Qt::CaseInsensitive) || name.contains("iPad", Qt::CaseInsensitive))
        return true;
    // A phone renamed to e.g. "Max lur" still reports the phone device class.
    if (props.value("Icon").toString() == QLatin1String("phone"))
        return true;
    const QStringList uuids = props.value("UUIDs").toStringList();
    for (const QString &u : uuids) {
        const QString lower = u.toLower();
        if (lower.startsWith("7905f431-") || lower.startsWith("00001132-") || lower.startsWith("0000112f-"))
            return true;
    }
    return false;
}

} // namespace

BluezTransport::BluezTransport(QObject *parent)
    : Transport(parent) {
    qDBusRegisterMetaType<DBusInterfaceMap>();
    qDBusRegisterMetaType<DBusManagedObjectMap>();
    qDBusRegisterMetaType<DBusMessageListMap>();
    qDBusRegisterMetaType<DBusManufacturerData>();

    m_obexWatcher.setConnection(QDBusConnection::sessionBus());
    m_obexWatcher.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    m_obexWatcher.addWatchedService(kObexService);
    connect(&m_obexWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &newOwner) {
                const bool available = !newOwner.isEmpty();
                if (!available) {
                    closeMapSession();
                    closePbapSession();
                }
                m_status.obexAvailable = available;
                updateDiagnostic();
                emit statusChanged();
                if (available && m_started)
                    ensureProfiles();
            });

    m_reconnectTimer.setInterval(5000);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &BluezTransport::onReconnectTick);

    // Safety net: MAP event reports can be dropped (iOS, BlueZ, sleep), so
    // re-list the inbox regularly while connected.
    m_inboxPollTimer.setInterval(120000);
    connect(&m_inboxPollTimer, &QTimer::timeout, this, [this] { startInboxBackfill(true); });

    m_catchupTimer.setSingleShot(true);
    connect(&m_catchupTimer, &QTimer::timeout, this, [this] { startInboxBackfill(true); });

    // Sends issued while MAP is briefly reconnecting wait here instead of failing.
    m_sendWaitTimer.setSingleShot(true);
    m_sendWaitTimer.setInterval(45000);
    connect(&m_sendWaitTimer, &QTimer::timeout, this, [this] {
        if (!m_status.mapConnected)
            failQueuedSends(tr("iPhone Messages (MAP) did not reconnect in time."));
    });

    m_sendTimeout.setSingleShot(true);
    m_sendTimeout.setInterval(30000);
    connect(&m_sendTimeout, &QTimer::timeout, this, [this] {
        finishActiveSend(QStringLiteral("failed"), tr("Timed out waiting for iPhone to accept message."));
    });

    m_pbapGraceTimer.setSingleShot(true);
    m_pbapGraceTimer.setInterval(250);
    connect(&m_pbapGraceTimer, &QTimer::timeout, this, [this] {
        if (!m_pbapPullInFlight)
            return;
        if (QFileInfo::exists(m_pbapTempFile))
            finishPbapPull(true, {});
        else
            finishPbapPull(false, tr("Contacts transfer vanished before file appeared."));
    });

    // Give MAP a brief head start on initial connect before automatic PBAP sync
    // occupies the phone, matching iOS Bluetooth behavior.
    m_mapContactGraceTimer.setSingleShot(true);
    m_mapContactGraceTimer.setInterval(12000);
    connect(&m_mapContactGraceTimer, &QTimer::timeout, this, [this] {
        if (m_started && m_status.pbapConnected && !m_initialContactsSynced && !m_pbapPullInFlight)
            startPbapSelect();
    });

    m_deviceListDebounce.setSingleShot(true);
    m_deviceListDebounce.setInterval(250);
    connect(&m_deviceListDebounce, &QTimer::timeout, this, &BluezTransport::rebuildDeviceList);
}

BluezTransport::~BluezTransport() {
    stop();
}

QString BluezTransport::newPrivateBusName(const QString &prefix) {
    return QStringLiteral("%1-%2").arg(prefix).arg(++m_busGen);
}

QString BluezTransport::handleFromMapPath(const QString &objPath) {
    const int slash = objPath.lastIndexOf('/');
    return slash >= 0 ? objPath.mid(slash + 1) : objPath;
}

QString BluezTransport::devicePathForAddress(const QString &address) const {
    const QString upper = address.toUpper();
    for (auto it = m_deviceByPath.begin(); it != m_deviceByPath.end(); ++it) {
        if (it.value().address.toUpper() == upper)
            return it.key();
    }
    return {};
}

void BluezTransport::start() {
    if (m_started)
        return;
    m_started = true;

    auto sys = QDBusConnection::systemBus();
    m_status.bluetoothAvailable = sys.isConnected() &&
                                  sys.interface() &&
                                  sys.interface()->isServiceRegistered(kBluezService);

    if (m_status.bluetoothAvailable) {
        sys.connect(kBluezService, "/", kObjectManagerIface, "InterfacesAdded",
                    this, SLOT(onBluezInterfacesAdded(QDBusObjectPath,blue::DBusInterfaceMap)));
        sys.connect(kBluezService, "/", kObjectManagerIface, "InterfacesRemoved",
                    this, SLOT(onBluezInterfacesRemoved(QDBusObjectPath,QStringList)));
        sys.connect(kBluezService, {}, kPropertiesIface, "PropertiesChanged",
                    this, SLOT(onBluezPropertiesChanged(QString,QVariantMap,QStringList)));
    }

    auto session = QDBusConnection::sessionBus();
    if (session.isConnected()) {
        session.connect(QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("/org/freedesktop/Notifications"),
                        QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("ActionInvoked"),
                        this, SLOT(onNotificationActionInvoked(quint32,QString)));
        session.connect(QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("/org/freedesktop/Notifications"),
                        QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("NotificationClosed"),
                        this, SLOT(onNotificationClosed(quint32,quint32)));
        session.connect(QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("/org/freedesktop/Notifications"),
                        QStringLiteral("org.freedesktop.Notifications"),
                        QStringLiteral("NotificationReplied"),
                        this, SLOT(onNotificationReplied(quint32,QString)));
        // Notification servers that support typing a reply advertise "inline-reply".
        QDBusMessage caps = QDBusMessage::createMethodCall(
            "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
            "org.freedesktop.Notifications", "GetCapabilities");
        auto *capsWatcher = new QDBusPendingCallWatcher(session.asyncCall(caps), this);
        connect(capsWatcher, &QDBusPendingCallWatcher::finished, this, [this, capsWatcher] {
            capsWatcher->deleteLater();
            QDBusPendingReply<QStringList> reply = *capsWatcher;
            m_notifInlineReply = !reply.isError() && reply.value().contains(QStringLiteral("inline-reply"));
        });
    }

    checkObexAvailability();
    refreshDevices();
    m_reconnectTimer.start();
    updateDiagnostic();
    emit statusChanged();
}

void BluezTransport::stop() {
    if (!m_started)
        return;
    m_started = false;
    m_reconnectTimer.stop();
    m_sendTimeout.stop();
    m_inboxPollTimer.stop();
    m_catchupTimer.stop();
    m_sendWaitTimer.stop();
    m_pbapGraceTimer.stop();
    m_mapContactGraceTimer.stop();
    unregisterAncsAdvertisement();
    unregisterPairingAgent();
    setScanning(false);
    closeMapSession();
    closePbapSession();
}

void BluezTransport::checkObexAvailability() {
    auto session = QDBusConnection::sessionBus();
    if (!session.isConnected() || !session.interface()) {
        m_status.obexAvailable = false;
        return;
    }
    if (session.interface()->isServiceRegistered(kObexService)) {
        m_status.obexAvailable = true;
        return;
    }
    // Attempt D-Bus activation asynchronously if obex.service is installed.
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "StartServiceByName");
    msg << QString::fromLatin1(kObexService) << quint32(0);
    auto *watcher = new QDBusPendingCallWatcher(session.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        auto sess = QDBusConnection::sessionBus();
        m_status.obexAvailable = sess.interface() && sess.interface()->isServiceRegistered(kObexService);
        updateDiagnostic();
        emit statusChanged();
        if (m_status.obexAvailable && m_started)
            ensureProfiles();
    });
}

void BluezTransport::updateDiagnostic() {
    if (!m_status.bluetoothAvailable) {
        m_status.diagnostic = tr("BlueZ is not running. Enable bluetooth.service with: sudo systemctl enable --now bluetooth");
        return;
    }
    if (!m_status.adapterPowered) {
        m_status.diagnostic = tr("Bluetooth adapter is powered off. Turn Bluetooth on to connect to your iPhone.");
        return;
    }
    if (!m_status.obexAvailable) {
        bool obexBinaryPresent = false;
        for (const char *p : {"/usr/lib/bluetooth/obexd", "/usr/libexec/bluetooth/obexd", "/usr/lib/bluez/obexd"})
            obexBinaryPresent = obexBinaryPresent || QFileInfo::exists(QString::fromLatin1(p));
        const QString install = platform::installCommandForObex();
        if (!obexBinaryPresent && !platform::inFlatpak()) {
            m_status.diagnostic = install.isEmpty()
                ? tr("Missing the Bluetooth OBEX service (needed for iPhone Messages & Contacts). Install your distribution's %1 package.").arg(platform::obexPackageName())
                : tr("Missing the Bluetooth OBEX service (needed for iPhone Messages & Contacts). Install it: %1").arg(install);
        } else {
            m_status.diagnostic = install.isEmpty()
                ? tr("Bluetooth OBEX service is not running. Install or start your distribution's %1 package.").arg(platform::obexPackageName())
                : tr("Bluetooth OBEX service is not available. Make sure it is installed (%1), then start it: systemctl --user start obex.service").arg(install);
        }
        return;
    }
    if (m_status.targetAddress.isEmpty()) {
        m_status.diagnostic = tr("No iPhone selected yet. Press S to choose or pair your iPhone.");
        return;
    }
    if (!m_status.classicConnected) {
        const QString targetPath = devicePathForAddress(m_status.targetAddress);
        if (targetPath.isEmpty()) {
            m_status.diagnostic = tr("Keep Settings › Bluetooth open on the iPhone, then pick %1 in Setup (S) to pair.")
                                      .arg(m_status.targetName.isEmpty() ? m_status.targetAddress : m_status.targetName);
            return;
        }
        if (!m_deviceByPath.value(targetPath).paired) {
            m_status.diagnostic = tr("%1 isn't paired with this computer. Open Setup (S) and click Connect next to it.")
                                      .arg(m_status.targetName.isEmpty() ? m_status.targetAddress : m_status.targetName);
            return;
        }
        if (m_status.pairingStale) {
            m_status.diagnostic = tr("Your iPhone no longer recognizes this computer (it was probably removed in the iPhone's Bluetooth settings). "
                                     "Open Setup (S) and click Connect on your iPhone to pair again.");
            return;
        }
        m_status.diagnostic = tr("Can't reach %1. Make sure Bluetooth is on on the iPhone and that it's nearby.")
                                  .arg(m_status.targetName.isEmpty() ? m_status.targetAddress : m_status.targetName);
        return;
    }
    if (m_status.mapRefusedBusy) {
        m_status.diagnostic = tr("Messages is in use by another computer (maybe Blue on another of your machines). The iPhone only allows one at a time: quit Blue there and Blue here takes over.");
        return;
    }
    if (!m_status.mapConnected) {
        m_status.diagnostic = tr("Connected, waiting for Messages. On the iPhone: Settings › Bluetooth › (i) next to “%1” › turn on Show Notifications.")
                                  .arg(m_status.adapterName.isEmpty() ? tr("this computer") : m_status.adapterName);
        return;
    }
    m_status.diagnostic.clear();
}

void BluezTransport::refreshDevices() {
    if (!m_status.bluetoothAvailable)
        return;

    QDBusMessage msg = QDBusMessage::createMethodCall(kBluezService, "/", kObjectManagerIface, "GetManagedObjects");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<DBusManagedObjectMap> reply = *watcher;
        if (reply.isError())
            return;
        parseManagedObjects(reply.value());
    });
}

void BluezTransport::parseManagedObjects(const DBusManagedObjectMap &objects) {
    m_deviceByPath.clear();
    m_adapterPath.clear();
    m_status.adapterPowered = false;
    m_ancsNotifPath.clear();
    m_ancsDataPath.clear();
    m_ancsControlPath.clear();

    const QString targetUpper = m_status.targetAddress.toUpper();

    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QString path = it.key().path();
        const DBusInterfaceMap &ifaces = it.value();

        if (ifaces.contains("org.bluez.Adapter1") && m_adapterPath.isEmpty()) {
            m_adapterPath = path;
            m_status.adapterPowered = ifaces.value("org.bluez.Adapter1").value("Powered").toBool();
            m_status.adapterName = ifaces.value("org.bluez.Adapter1").value("Alias").toString();
            m_status.scanning = ifaces.value("org.bluez.Adapter1").value("Discovering").toBool();
        }
        if (ifaces.contains("org.bluez.Device1")) {
            const QVariantMap d = ifaces.value("org.bluez.Device1");
            BluetoothDeviceInfo info;
            info.objectPath = path;
            info.address = d.value("Address").toString().toUpper();
            const QString rawName = d.value("Name").toString().trimmed();
            const QString alias = d.value("Alias").toString().trimmed();
            info.hasName = !rawName.isEmpty() || !isMacLikeAlias(alias, info.address);
            info.name = !rawName.isEmpty() ? rawName : (!alias.isEmpty() ? alias : info.address);
            info.paired = d.value("Paired").toBool();
            info.trusted = d.value("Trusted").toBool();
            info.connected = d.value("Connected").toBool();
            info.isAppleLikely = looksLikeAppleDevice(d);
            if (!info.address.isEmpty())
                m_deviceByPath.insert(path, info);
        }
    }

    // Locate ANCS GATT characteristics under the selected target device path.
    const QString targetPath = devicePathForAddress(targetUpper);
    if (!targetPath.isEmpty()) {
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            const QString path = it.key().path();
            if (!path.startsWith(targetPath + "/"))
                continue;
            const DBusInterfaceMap &ifaces = it.value();
            if (!ifaces.contains("org.bluez.GattCharacteristic1"))
                continue;
            const QString uuid = ifaces.value("org.bluez.GattCharacteristic1").value("UUID").toString().toLower();
            if (uuid == kAncsNotifUuid)
                m_ancsNotifPath = path;
            else if (uuid == kAncsControlUuid)
                m_ancsControlPath = path;
            else if (uuid == kAncsDataUuid)
                m_ancsDataPath = path;
        }
        m_hasBredrBearer = false;
        m_status.classicConnected = m_deviceByPath.value(targetPath).connected;
        if (objects.contains(QDBusObjectPath(targetPath))) {
            const auto &targetIfaces = objects.value(QDBusObjectPath(targetPath));
            if (targetIfaces.contains("org.bluez.Bearer.BREDR1")) {
                m_hasBredrBearer = true;
                m_status.classicConnected = targetIfaces.value("org.bluez.Bearer.BREDR1").value("Connected").toBool();
            }
            if (targetIfaces.contains("org.bluez.Bearer.LE1"))
                m_leConnected = targetIfaces.value("org.bluez.Bearer.LE1").value("Connected").toBool();
        }
        const auto &targetInfo = m_deviceByPath.value(targetPath);
        if (targetInfo.hasName && !targetInfo.name.isEmpty())
            m_status.targetName = targetInfo.name;
    } else {
        m_hasBredrBearer = false;
        m_status.classicConnected = false;
        m_leConnected = false;
    }

    rebuildDeviceList();
    bindAncsCharacteristics();
    updateDiagnostic();
    emit statusChanged();

    if (m_started) {
        ensureProfiles();
        // Keep ANCS BLE solicitation advertising while waiting for a paired iPhone
        // to return to range so iOS wakes up and reconnects automatically.
        if (!m_status.classicConnected && !targetPath.isEmpty() &&
            m_deviceByPath.value(targetPath).paired && !m_status.ancsConnected) {
            registerAncsAdvertisement();
        }
    }
}

void BluezTransport::scheduleDeviceListRebuild() {
    if (!m_deviceListDebounce.isActive())
        m_deviceListDebounce.start();
}

void BluezTransport::rebuildDeviceList() {
    m_deviceListDebounce.stop();
    m_devices.clear();
    m_devices.reserve(m_deviceByPath.size());
    for (const BluetoothDeviceInfo &d : m_deviceByPath) {
        // Hide unnamed, unpaired BLE beacons so the device list stays readable.
        const bool isTarget = !m_status.targetAddress.isEmpty() && d.address == m_status.targetAddress;
        if (!d.hasName && !d.paired && !d.connected && !isTarget)
            continue;
        m_devices.append(d);
    }
    std::sort(m_devices.begin(), m_devices.end(), [this](const BluetoothDeviceInfo &a, const BluetoothDeviceInfo &b) {
        const bool aTarget = !m_status.targetAddress.isEmpty() && a.address == m_status.targetAddress;
        const bool bTarget = !m_status.targetAddress.isEmpty() && b.address == m_status.targetAddress;
        if (aTarget != bTarget) return aTarget;
        if (a.isAppleLikely != b.isAppleLikely) return a.isAppleLikely;
        if (a.paired != b.paired) return a.paired;
        if (a.connected != b.connected) return a.connected;
        const int cmp = a.name.compare(b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.address < b.address;
    });
    emit devicesChanged();
}

void BluezTransport::setTargetDevice(const QString &address, const QString &name) {
    const QString upper = address.trimmed().toUpper();
    if (upper == m_status.targetAddress && !upper.isEmpty()) {
        if (!name.isEmpty())
            m_status.targetName = name;
        ensureProfiles();
        return;
    }

    closeMapSession();
    closePbapSession();
    unregisterAncsAdvertisement();
    m_ancsNotifPath.clear();
    m_ancsDataPath.clear();
    m_ancsControlPath.clear();
    m_ancsNotifSubscribed = false;
    m_ancsDataSubscribed = false;
    m_leConnected = false;
    m_hasBredrBearer = false;
    m_leDialAttempted = false;
    m_status.ancsConnected = false;
    m_initialContactsSynced = false;
    m_mapEverConnected = false;
    m_status.mapRefusedBusy = false;

    m_status.targetAddress = upper;
    m_status.targetName = name;
    m_reconnectTimer.setInterval(5000);
    if (m_started && !upper.isEmpty() && !m_reconnectTimer.isActive())
        m_reconnectTimer.start();

    const QString path = devicePathForAddress(upper);
    m_status.classicConnected = !path.isEmpty() && m_deviceByPath.value(path).connected;
    if (m_status.targetName.isEmpty() && !path.isEmpty())
        m_status.targetName = m_deviceByPath.value(path).name;

    rebuildDeviceList();
    updateDiagnostic();
    emit statusChanged();

    if (m_started && !upper.isEmpty()) {
        refreshDevices();
        ensureProfiles();
    }
}

void BluezTransport::clearTargetDevice() {
    closeMapSession();
    closePbapSession();
    unregisterAncsAdvertisement();
    m_status.targetAddress.clear();
    m_status.targetName.clear();
    m_hasBredrBearer = false;
    m_status.classicConnected = false;
    m_status.mapRefusedBusy = false;
    m_status.ancsConnected = false;
    m_initialContactsSynced = false;
    m_mapEverConnected = false;
    rebuildDeviceList();
    updateDiagnostic();
    emit statusChanged();
}

void BluezTransport::setScanning(bool enabled) {
    if (!m_status.bluetoothAvailable || m_adapterPath.isEmpty())
        return;
    const QString method = enabled ? QStringLiteral("StartDiscovery") : QStringLiteral("StopDiscovery");
    QDBusMessage msg = QDBusMessage::createMethodCall(kBluezService, m_adapterPath, "org.bluez.Adapter1", method);
    QDBusConnection::systemBus().asyncCall(msg);
}

void BluezTransport::registerPairingAgent() {
    if (!m_status.bluetoothAvailable || m_agentRegistered)
        return;
    auto sys = QDBusConnection::systemBus();
    const QString agentPath = QStringLiteral("/org/blue/agent");
    if (!sys.registerObject(agentPath, this, QDBusConnection::ExportScriptableSlots))
        return;

    QDBusMessage reg = QDBusMessage::createMethodCall(
        kBluezService, "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent");
    reg << QVariant::fromValue(QDBusObjectPath(agentPath)) << QStringLiteral("DisplayYesNo");
    sys.call(reg);

    QDBusMessage def = QDBusMessage::createMethodCall(
        kBluezService, "/org/bluez", "org.bluez.AgentManager1", "RequestDefaultAgent");
    def << QVariant::fromValue(QDBusObjectPath(agentPath));
    sys.asyncCall(def);
    m_agentRegistered = true;
}

void BluezTransport::unregisterPairingAgent() {
    if (m_hasPendingPairing)
        respondToPairing(false);
    if (!m_agentRegistered)
        return;
    auto sys = QDBusConnection::systemBus();
    const QString agentPath = QStringLiteral("/org/blue/agent");
    QDBusMessage unreg = QDBusMessage::createMethodCall(
        kBluezService, "/org/bluez", "org.bluez.AgentManager1", "UnregisterAgent");
    unreg << QVariant::fromValue(QDBusObjectPath(agentPath));
    sys.asyncCall(unreg);
    sys.unregisterObject(agentPath);
    m_agentRegistered = false;
}

void BluezTransport::Release() {
    m_agentRegistered = false;
    m_hasPendingPairing = false;
    emit pairingPromptChanged({}, {});
}

void BluezTransport::RequestConfirmation(const QDBusObjectPath &device, quint32 passkey) {
    setDelayedReply(true);
    m_pendingPairingReply = message();
    m_hasPendingPairing = true;
    const QString name = m_deviceByPath.contains(device.path())
                             ? m_deviceByPath.value(device.path()).name
                             : device.path();
    const QString code = QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
    emit pairingPromptChanged(name, code);
}

void BluezTransport::RequestAuthorization(const QDBusObjectPath &device) {
    const QString targetPath = devicePathForAddress(m_status.targetAddress);
    if (device.path() != targetPath)
        sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Unexpected device"));
}

void BluezTransport::AuthorizeService(const QDBusObjectPath &device, const QString &) {
    const QString targetPath = devicePathForAddress(m_status.targetAddress);
    if (device.path() != targetPath)
        sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Unexpected device"));
}

void BluezTransport::Cancel() {
    m_hasPendingPairing = false;
    emit pairingPromptChanged({}, {});
}

void BluezTransport::respondToPairing(bool accept) {
    if (!m_hasPendingPairing)
        return;
    m_hasPendingPairing = false;
    auto sys = QDBusConnection::systemBus();
    if (accept)
        sys.send(m_pendingPairingReply.createReply());
    else
        sys.send(m_pendingPairingReply.createErrorReply(
            QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("User rejected passkey")));
    emit pairingPromptChanged({}, {});
}

// BlueZ reports "br-connection-key-missing" when it still holds a link key the
// iPhone has thrown away (the computer was forgotten on the iPhone). The old
// pairing can never work again; it has to be removed and paired fresh.
static bool isStalePairingError(const QString &message) {
    return message.contains(QStringLiteral("key-missing"), Qt::CaseInsensitive);
}

void BluezTransport::forgetStalePairing(const QString &address) {
    const QString path = devicePathForAddress(address);
    if (path.isEmpty() || m_adapterPath.isEmpty())
        return;
    QDBusMessage call = QDBusMessage::createMethodCall(kBluezService, m_adapterPath, "org.bluez.Adapter1", "RemoveDevice");
    call << QVariant::fromValue(QDBusObjectPath(path));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_status.pairingStale = false;
        refreshDevices();
        setScanning(true);
        emit notice(tr("Your iPhone had forgotten this computer, so Blue removed the old pairing. "
                       "Keep Settings › Bluetooth open on the iPhone, then pick it in the list to pair again."));
    });
}

// Blue dials the iPhone with Device1.Connect, which also brings up the audio
// profiles; the iPhone would then play its sound through this computer. Drop
// just the audio profiles once Messages holds the link: the phone keeps its
// own speaker and headphones.
void BluezTransport::releasePhoneAudio() {
    if (!m_status.classicConnected || !m_status.mapConnected)
        return;
    const QString path = devicePathForAddress(m_status.targetAddress);
    if (path.isEmpty())
        return;
    // A2DP (the iPhone's audio source) and hands-free (calls). "Not connected"
    // errors are expected and harmless.
    for (const char *uuid : {"0000110a-0000-1000-8000-00805f9b34fb", "0000111f-0000-1000-8000-00805f9b34fb"}) {
        QDBusMessage call = QDBusMessage::createMethodCall(kBluezService, path, "org.bluez.Device1", "DisconnectProfile");
        call << QString::fromLatin1(uuid);
        QDBusConnection::systemBus().asyncCall(call);
    }
}

void BluezTransport::connectDevice(const QString &address) {
    const QString path = devicePathForAddress(address);
    if (path.isEmpty()) {
        emit notice(tr("Device %1 is not visible to BlueZ yet. Start scanning first.").arg(address));
        return;
    }

    auto sys = QDBusConnection::systemBus();
    // Register our DisplayYesNo agent and enable Pairable synchronously BEFORE
    // pairing/connecting so BlueZ persists a real bond (Bonded: yes) to disk.
    registerPairingAgent();
    if (!m_adapterPath.isEmpty()) {
        QDBusMessage pairable = QDBusMessage::createMethodCall(kBluezService, m_adapterPath, kPropertiesIface, "Set");
        pairable << QStringLiteral("org.bluez.Adapter1") << QStringLiteral("Pairable")
                 << QVariant::fromValue(QDBusVariant(true));
        sys.call(pairable);
    }

    QDBusMessage trust = QDBusMessage::createMethodCall(kBluezService, path, kPropertiesIface, "Set");
    trust << QStringLiteral("org.bluez.Device1") << QStringLiteral("Trusted") << QVariant::fromValue(QDBusVariant(true));
    sys.call(trust);

    auto dialConnect = [this, path, address]() {
        QDBusMessage call = QDBusMessage::createMethodCall(kBluezService, path, "org.bluez.Device1", "Connect");
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 20000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, address] {
            watcher->deleteLater();
            QDBusPendingReply<> reply = *watcher;
            if (reply.isError()) {
                if (isStalePairingError(reply.error().message())) {
                    forgetStalePairing(address);
                    return;
                }
                emit notice(tr("Bluetooth connect to %1: %2").arg(address, reply.error().message()));
            } else {
                emit notice(tr("Connected to %1.").arg(address));
                refreshDevices();
            }
        });
    };

    const bool alreadyPaired = m_deviceByPath.value(path).paired;
    if (!alreadyPaired) {
        QDBusMessage pair = QDBusMessage::createMethodCall(kBluezService, path, "org.bluez.Device1", "Pair");
        auto *watcher = new QDBusPendingCallWatcher(sys.asyncCall(pair, 35000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, address, dialConnect] {
            watcher->deleteLater();
            QDBusPendingReply<> reply = *watcher;
            if (reply.isError() && !reply.error().name().contains("AlreadyExists", Qt::CaseInsensitive)) {
                emit notice(tr("Bluetooth pairing with %1 failed: %2").arg(address, reply.error().message()));
                return;
            }
            refreshDevices();
            dialConnect();
        });
        return;
    }

    dialConnect();
}

void BluezTransport::onReconnectTick() {
    if (!m_started)
        return;
    if (!m_status.obexAvailable)
        checkObexAvailability();
    if (m_status.targetAddress.isEmpty()) {
        m_reconnectTimer.stop();
        return;
    }
    if (!m_status.classicConnected) {
        attemptClassicReconnect();
        return;
    }
    if (m_status.obexAvailable && m_status.mapConnected && m_status.pbapConnected &&
        (m_status.ancsConnected || m_leDialAttempted)) {
        m_reconnectTimer.stop();
        return;
    }
    ensureProfiles();
}

void BluezTransport::attemptClassicReconnect() {
    if (!m_started || !m_status.bluetoothAvailable || !m_status.adapterPowered ||
        m_status.targetAddress.isEmpty() || m_status.classicConnected || m_classicDialInFlight) {
        return;
    }
    const QString targetPath = devicePathForAddress(m_status.targetAddress);
    if (targetPath.isEmpty() || !m_deviceByPath.value(targetPath).paired)
        return;

    // Keep ANCS BLE solicitation advertising while disconnected so iOS spots us
    // immediately when walking back into range and triggers a fast reconnect.
    if (!m_status.ancsConnected)
        registerAncsAdvertisement();

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs < m_nextClassicDialMs)
        return;

    m_classicDialInFlight = true;
    auto sys = QDBusConnection::systemBus();
    QDBusMessage pref = QDBusMessage::createMethodCall(kBluezService, targetPath, kPropertiesIface, "Set");
    pref << QStringLiteral("org.bluez.Device1") << QStringLiteral("PreferredBearer")
         << QVariant::fromValue(QDBusVariant(QStringLiteral("bredr")));
    sys.asyncCall(pref);

    // Dial via Device1.Connect() (with PreferredBearer=bredr above) so BlueZ
    // connects BR/EDR profiles (e.g. A2DP) that keep iOS's Classic link up;
    // Bearer.BREDR1.Connect() only opens a bare ACL that iOS times out on.
    QDBusMessage call = QDBusMessage::createMethodCall(kBluezService, targetPath, "org.bluez.Device1", "Connect");
    const QString resetIface = m_hasBredrBearer ? QStringLiteral("org.bluez.Bearer.BREDR1")
                                                : QStringLiteral("org.bluez.Device1");
    auto *watcher = new QDBusPendingCallWatcher(sys.asyncCall(call, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, resetIface] {
        watcher->deleteLater();
        m_classicDialInFlight = false;
        QDBusPendingReply<> reply = *watcher;
        if (reply.isError()) {
            const QString errName = reply.error().name();
            const QString errMsg = reply.error().message();
            if (isStalePairingError(errMsg) && !m_status.pairingStale) {
                m_status.pairingStale = true;
                updateDiagnostic();
                emit statusChanged();
            }
            const bool busy = errName.contains(QStringLiteral("InProgress"), Qt::CaseInsensitive) ||
                              errMsg.contains(QStringLiteral("br-connection-busy"), Qt::CaseInsensitive) ||
                              errMsg.contains(QStringLiteral("busy"), Qt::CaseInsensitive);
            if (busy && !m_status.classicConnected) {
                // BlueZ's BR/EDR state machine can wedge in InProgress after walking out of range.
                // First try a clean Disconnect() on the BR/EDR bearer, which keeps LE/ANCS up.
                // That does nothing when Classic is already down ("Not Connected"), and the
                // device can stay stuck for hours; then only a full Device1.Disconnect() clears it.
                const QString path = devicePathForAddress(m_status.targetAddress);
                ++m_classicBusyStreak;
                if (!path.isEmpty()) {
                    const QString iface = m_classicBusyStreak >= 2 ? QStringLiteral("org.bluez.Device1") : resetIface;
                    QDBusMessage disc = QDBusMessage::createMethodCall(kBluezService, path, iface, "Disconnect");
                    QDBusConnection::systemBus().asyncCall(disc);
                    if (m_classicBusyStreak >= 2)
                        m_classicBusyStreak = 0;
                }
                m_nextClassicDialMs = QDateTime::currentMSecsSinceEpoch() + 2500;
                m_classicBackoffMs = 5000;
                return;
            }
            m_classicBusyStreak = 0;
            // Exponential backoff (5s -> 10s -> 20s -> 30s) avoids flapping while away
            // while still reconnecting promptly once back in range.
            m_nextClassicDialMs = QDateTime::currentMSecsSinceEpoch() + m_classicBackoffMs;
            m_classicBackoffMs = qMin(m_classicBackoffMs * 2, 30000);
            return;
        }
        m_classicBusyStreak = 0;
        m_classicBackoffMs = 5000;
        m_nextClassicDialMs = 0;
        refreshDevices();
    });
}

void BluezTransport::handleClassicConnectionChanged(bool connected) {
    const bool wasConnected = m_status.classicConnected;
    m_status.classicConnected = connected;
    if (!connected && wasConnected) {
        closeMapSession();
        closePbapSession();
        m_leDialAttempted = false;
        m_classicBackoffMs = 5000;
        m_nextClassicDialMs = QDateTime::currentMSecsSinceEpoch() + 5000;
        m_reconnectTimer.setInterval(5000);
        if (m_started && !m_status.targetAddress.isEmpty() && !m_reconnectTimer.isActive())
            m_reconnectTimer.start();
        // Keep ANCS BLE solicitation active for paired targets so iOS reconnects
        // automatically when returning to range.
        const QString targetPath = devicePathForAddress(m_status.targetAddress);
        if (m_started && !targetPath.isEmpty() && m_deviceByPath.value(targetPath).paired && !m_status.ancsConnected)
            registerAncsAdvertisement();
    } else if (connected && !wasConnected) {
        m_status.pairingStale = false;
        m_leDialAttempted = false;
        m_classicBackoffMs = 5000;
        m_nextClassicDialMs = 0;
        ensureProfiles();
    }
    updateDiagnostic();
    emit statusChanged();
}

void BluezTransport::ensureProfiles() {
    if (!m_started || !m_status.bluetoothAvailable || !m_status.obexAvailable || m_status.targetAddress.isEmpty())
        return;
    if (!m_status.classicConnected)
        return;
    if (m_mapSessionPath.isEmpty() && !m_mapConnecting)
        openMapSession();
    if (m_pbapSessionPath.isEmpty() && !m_pbapConnecting)
        openPbapSession();
    ensureAncsBearer();
}

void BluezTransport::openMapSession() {
    if (m_mapConnecting || m_status.targetAddress.isEmpty())
        return;
    closeMapSession();
    m_mapConnecting = true;
    m_mapBusName = newPrivateBusName(QStringLiteral("blue-map"));
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_mapBusName);
    if (!bus.isConnected()) {
        m_mapConnecting = false;
        closeMapSession();
        return;
    }

    bus.connect(kObexService, "/", kObjectManagerIface, "InterfacesAdded",
                this, SLOT(onMapInterfacesAdded(QDBusObjectPath,blue::DBusInterfaceMap)));
    bus.connect(kObexService, "/", kObjectManagerIface, "InterfacesRemoved",
                this, SLOT(onMapInterfacesRemoved(QDBusObjectPath,QStringList)));
    bus.connect(kObexService, {}, kPropertiesIface, "PropertiesChanged",
                this, SLOT(onMapPropertiesChanged(QString,QVariantMap,QStringList)));

    QVariantMap args;
    args.insert(QStringLiteral("Target"), QStringLiteral("map"));
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, kObexClientPath, kObexClientIface, "CreateSession");
    msg << m_status.targetAddress << args;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 20000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, busName = m_mapBusName] {
        watcher->deleteLater();
        if (busName != m_mapBusName)
            return;
        m_mapConnecting = false;
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            const QString err = reply.error().message();
            m_status.mapRefusedBusy = err.contains("Connection refused", Qt::CaseInsensitive) ||
                                      err.contains("111");
            closeMapSession();
            updateDiagnostic();
            emit statusChanged();
            return;
        }
        m_mapSessionPath = reply.value().path();
        m_status.mapConnected = true;
        // Messages now holds the link, so the audio profiles can go.
        QTimer::singleShot(1500, this, &BluezTransport::releasePhoneAudio);
        m_status.mapRefusedBusy = false;
        m_mapConnectedAtMs = QDateTime::currentMSecsSinceEpoch();
        if (!m_mapEverConnected) {
            m_mapEverConnected = true;
            m_reconnectTimer.setInterval(15000);
        }
        updateDiagnostic();
        emit statusChanged();

        // Backfill messages received while disconnected and allow initial PBAP sync.
        m_backfillFailures = 0;
        startInboxBackfill();
        m_inboxPollTimer.start();
        m_sendWaitTimer.stop();
        if (m_status.pbapConnected && !m_initialContactsSynced && !m_pbapPullInFlight)
            startPbapSelect();
        if (!m_sendQueue.isEmpty() && !m_activeSend.has_value())
            runNextSend();
    });
}

void BluezTransport::closeMapSession() {
    m_mapConnecting = false;
    m_mapSessionPath.clear();
    m_backfillInFlight = false;
    m_backfillPending = false;
    m_inboxPollTimer.stop();
    m_catchupTimer.stop();
    m_mapHandleToPath.clear();
    m_partialMessages.clear();
    if (!m_mapBusName.isEmpty()) {
        QDBusConnection::disconnectFromBus(m_mapBusName);
        m_mapBusName.clear();
    }
    if (m_status.mapConnected) {
        m_status.mapConnected = false;
        updateDiagnostic();
        emit statusChanged();
    }
    if (m_started && !m_status.targetAddress.isEmpty() && !m_reconnectTimer.isActive())
        m_reconnectTimer.start();
}

void BluezTransport::openPbapSession() {
    if (m_pbapConnecting || m_status.targetAddress.isEmpty())
        return;
    closePbapSession();
    m_pbapConnecting = true;
    m_pbapBusName = newPrivateBusName(QStringLiteral("blue-pbap"));
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_pbapBusName);
    if (!bus.isConnected()) {
        m_pbapConnecting = false;
        closePbapSession();
        return;
    }

    bus.connect(kObexService, {}, kPropertiesIface, "PropertiesChanged",
                this, SLOT(onPbapPropertiesChanged(QString,QVariantMap,QStringList)));
    bus.connect(kObexService, "/", kObjectManagerIface, "InterfacesRemoved",
                this, SLOT(onPbapInterfacesRemoved(QDBusObjectPath,QStringList)));

    QVariantMap args;
    args.insert(QStringLiteral("Target"), QStringLiteral("pbap"));
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, kObexClientPath, kObexClientIface, "CreateSession");
    msg << m_status.targetAddress << args;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 20000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, busName = m_pbapBusName] {
        watcher->deleteLater();
        if (busName != m_pbapBusName)
            return;
        m_pbapConnecting = false;
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            closePbapSession();
            return;
        }
        m_pbapSessionPath = reply.value().path();
        m_status.pbapConnected = true;
        emit statusChanged();

        if (!m_initialContactsSynced) {
            if (m_status.mapConnected)
                startPbapSelect();
            else if (!m_mapContactGraceTimer.isActive())
                m_mapContactGraceTimer.start();
        }
    });
}

void BluezTransport::closePbapSession() {
    m_pbapConnecting = false;
    m_pbapSessionPath.clear();
    m_pbapPullInFlight = false;
    m_status.syncingContacts = false;
    m_pbapTransferPath.clear();
    m_pbapGraceTimer.stop();
    if (!m_pbapTempFile.isEmpty()) {
        QFile::remove(m_pbapTempFile);
        m_pbapTempFile.clear();
    }
    if (!m_pbapBusName.isEmpty()) {
        QDBusConnection::disconnectFromBus(m_pbapBusName);
        m_pbapBusName.clear();
    }
    if (m_status.pbapConnected) {
        m_status.pbapConnected = false;
        emit statusChanged();
    }
}

void BluezTransport::syncInbox() {
    if (!m_status.classicConnected) {
        m_classicBackoffMs = 5000;
        m_nextClassicDialMs = 0;
        attemptClassicReconnect();
        return;
    }
    if (!m_status.mapConnected) {
        ensureProfiles();
        return;
    }
    startInboxBackfill();
}

void BluezTransport::nudgeReconnect() {
    if (!m_started || m_status.targetAddress.isEmpty())
        return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - m_lastFocusNudgeMs < 3000)
        return;
    m_lastFocusNudgeMs = nowMs;

    if (!m_status.obexAvailable)
        checkObexAvailability();
    if (!m_status.classicConnected) {
        m_classicBackoffMs = 5000;
        m_nextClassicDialMs = 0;
        if (!m_reconnectTimer.isActive())
            m_reconnectTimer.start();
        attemptClassicReconnect();
    } else if (!m_status.mapConnected || !m_status.pbapConnected || !m_status.ancsConnected) {
        if (!m_reconnectTimer.isActive())
            m_reconnectTimer.start();
        ensureProfiles();
    }
    // Coming back to the window: make sure nothing was missed meanwhile.
    if (m_status.mapConnected && nowMs - m_lastBackfillMs > 20000)
        startInboxBackfill(true);
}

void BluezTransport::startInboxBackfill(bool catchup) {
    if (m_mapSessionPath.isEmpty())
        return;
    if (m_backfillInFlight) {
        // Run once more afterwards so a message announced mid-listing is not missed.
        if (catchup)
            m_backfillPending = true;
        return;
    }
    // Pause the poll while a send is on the wire; SetFolder and PushMessage share a session.
    if (m_activeSend.has_value()) {
        scheduleCatchupBackfill(3000);
        return;
    }
    m_backfillInFlight = true;
    m_backfillIsCatchup = catchup;
    m_lastBackfillMs = QDateTime::currentMSecsSinceEpoch();
    stepInboxFolders(0);
}

void BluezTransport::scheduleCatchupBackfill(int delayMs) {
    if (m_mapSessionPath.isEmpty())
        return;
    if (!m_catchupTimer.isActive() || m_catchupTimer.remainingTime() > delayMs)
        m_catchupTimer.start(delayMs);
}

void BluezTransport::stepInboxFolders(int stepIndex) {
    static const QStringList kSteps = {QStringLiteral(""), QStringLiteral("telecom"),
                                       QStringLiteral("msg"), QStringLiteral("inbox")};
    if (m_mapSessionPath.isEmpty()) {
        m_backfillInFlight = false;
        return;
    }
    if (stepIndex >= kSteps.size()) {
        listInboxMessages();
        return;
    }

    QDBusConnection bus = QDBusConnection(m_mapBusName);
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, m_mapSessionPath, kObexMapIface, "SetFolder");
    msg << kSteps[stepIndex];
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, stepIndex, busName = m_mapBusName] {
        watcher->deleteLater();
        if (busName != m_mapBusName)
            return;
        QDBusPendingReply<> reply = *watcher;
        if (reply.isError()) {
            // Try uppercase INBOX as fallback for step 3 (observed on some iOS versions).
            if (stepIndex == 3) {
                QDBusConnection b = QDBusConnection(m_mapBusName);
                QDBusMessage alt = QDBusMessage::createMethodCall(kObexService, m_mapSessionPath, kObexMapIface, "SetFolder");
                alt << QStringLiteral("INBOX");
                auto *w2 = new QDBusPendingCallWatcher(b.asyncCall(alt, 15000), this);
                connect(w2, &QDBusPendingCallWatcher::finished, this, [this, w2, busName] {
                    w2->deleteLater();
                    if (busName != m_mapBusName)
                        return;
                    listInboxMessages();
                });
                return;
            }
            m_backfillInFlight = false;
            if (++m_backfillFailures >= 2) {
                m_backfillFailures = 0;
                closeMapSession(); // stale session; reconnect timer reopens it
            }
            return;
        }
        stepInboxFolders(stepIndex + 1);
    });
}

void BluezTransport::listInboxMessages() {
    if (m_mapSessionPath.isEmpty()) {
        m_backfillInFlight = false;
        return;
    }
    QDBusConnection bus = QDBusConnection(m_mapBusName);
    QVariantMap filter;
    // BlueZ obexd expects uint16 MaxCount (not MaxListCount).
    filter.insert(QStringLiteral("MaxCount"), QVariant::fromValue<quint16>(200));

    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, m_mapSessionPath, kObexMapIface, "ListMessages");
    msg << QStringLiteral("") << filter;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 25000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, busName = m_mapBusName] {
        watcher->deleteLater();
        m_backfillInFlight = false;
        if (busName != m_mapBusName)
            return;
        QDBusPendingReply<DBusMessageListMap> reply = *watcher;
        if (reply.isError()) {
            if (++m_backfillFailures >= 2) {
                m_backfillFailures = 0;
                closeMapSession(); // stale session; reconnect timer reopens it
            } else {
                scheduleCatchupBackfill(5000);
            }
            return;
        }
        m_backfillFailures = 0;
        const bool live = m_backfillIsCatchup;
        const auto entries = reply.value();
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            // Only handles this process has never seen count as new arrivals.
            const bool asLive = live && !m_knownHandles.contains(handleFromMapPath(it.key().path()));
            handleMapMessageProperties(it.key().path(), it.value(), !asLive);
        }
        if (m_backfillPending) {
            m_backfillPending = false;
            scheduleCatchupBackfill(500);
        }
    });
}

void BluezTransport::handleMapMessageProperties(const QString &objPath, const QVariantMap &props, bool fromBackfill) {
    const QString handle = handleFromMapPath(objPath);
    if (!handle.isEmpty()) {
        m_mapHandleToPath.insert(handle, objPath);
        m_knownHandles.insert(handle);
    }

    IncomingMessage msg = m_partialMessages.value(objPath);
    msg.mapHandle = handle;
    msg.fromBackfill = fromBackfill;

    if (props.contains("SenderAddress"))
        msg.senderAddress = normalizeAddress(props.value("SenderAddress").toString());
    if (props.contains("Sender")) {
        const QString s = props.value("Sender").toString().trimmed();
        if (msg.senderName.isEmpty())
            msg.senderName = s;
        if (msg.senderAddress.isEmpty() && isValidRecipient(s))
            msg.senderAddress = normalizeAddress(s);
    }
    if (props.contains("Subject"))
        msg.body = props.value("Subject").toString();
    if (props.contains("Timestamp"))
        msg.timestampMs = parseMapTimestamp(props.value("Timestamp").toString());
    if (msg.timestampMs == 0)
        msg.timestampMs = QDateTime::currentMSecsSinceEpoch();
    if (props.contains("Read"))
        msg.read = props.value("Read").toBool();

    const QString folder = props.value("Folder").toString().toLower();
    if (folder.contains("outbox") || folder.contains("sent") || folder.contains("deleted"))
        return;

    m_partialMessages.insert(objPath, msg);

    // A MAP event report (MNS NewMessage) makes obexd register a bare Message1
    // object with Status "notification" and no Subject/Sender. Nothing else will
    // ever fill it in, so pull the bMessage now or the message is lost until the
    // next inbox backfill.
    if (msg.body.isEmpty() && msg.senderAddress.isEmpty()) {
        if (props.value("Status").toString() == QStringLiteral("notification")) {
            // Not really known until fetched; a fallback listing should treat it as new.
            m_knownHandles.remove(handle);
            fetchFullBMessage(objPath, msg);
        }
        return;
    }

    // The iPhone's listing cuts the subject at 128 bytes of UTF-8, so a subject
    // near that length is probably a cut-off message: pull the full bMessage once
    // via Message1.Get(). Backfilled messages too, or anything that arrived while
    // Blue was away stays cut off for good.
    const bool maybeCut = msg.body.toUtf8().size() >= 120 && !m_fullBodyFetched.contains(handle);
    if ((!fromBackfill && msg.senderAddress.isEmpty()) || maybeCut) {
        if (!handle.isEmpty())
            m_fullBodyFetched.insert(handle);
        fetchFullBMessage(objPath, msg);
        return;
    }

    if (!msg.senderAddress.isEmpty() && !msg.body.isEmpty())
        emit messageReceived(msg);
}

void BluezTransport::fetchFullBMessage(const QString &objPath, const IncomingMessage &fallback, int attempt) {
    if (m_mapBusName.isEmpty()) {
        if (!fallback.senderAddress.isEmpty() && !fallback.body.isEmpty())
            emit messageReceived(fallback);
        return;
    }
    const QString tempFile = secureTempDir() + "/get-" + QUuid::createUuid().toString(QUuid::Id128) + ".bmsg";
    QDBusConnection bus = QDBusConnection(m_mapBusName);
    QDBusMessage call = QDBusMessage::createMethodCall(kObexService, objPath, kObexMsgIface, "Get");
    call << tempFile << false;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, tempFile, fallback, objPath, attempt, busName = m_mapBusName] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusObjectPath, QVariantMap> reply = *watcher;
        // Wait briefly for obexd to flush the small bMessage file.
        QTimer::singleShot(attempt == 0 ? 180 : 600, this,
                           [this, tempFile, fallback, objPath, attempt, busName, err = reply.isError()] {
            IncomingMessage finalMsg = fallback;
            QFile f(tempFile);
            if (!err && f.open(QIODevice::ReadOnly)) {
                const ParsedBMessage parsed = parseBMessage(f.readAll());
                f.close();
                if (parsed.valid) {
                    if (!parsed.senderAddress.isEmpty())
                        finalMsg.senderAddress = parsed.senderAddress;
                    if (!parsed.senderName.isEmpty())
                        finalMsg.senderName = parsed.senderName;
                    if (!parsed.body.isEmpty())
                        finalMsg.body = parsed.body;
                }
            }
            QFile::remove(tempFile);
            if (!finalMsg.senderAddress.isEmpty() && !finalMsg.body.isEmpty()) {
                emit messageReceived(finalMsg);
                return;
            }
            if (busName != m_mapBusName)
                return;
            // iOS sometimes is not ready to serve a just-announced message.
            // Retry once, then fall back to re-listing the inbox.
            if (attempt == 0)
                QTimer::singleShot(1500, this, [this, objPath, fallback, busName] {
                    if (busName == m_mapBusName)
                        fetchFullBMessage(objPath, fallback, 1);
                });
            else
                scheduleCatchupBackfill(2000);
        });
    });
}

void BluezTransport::sendMessage(const QString &requestId, const QStringList &recipients, const QString &body) {
    QString err;
    const QByteArray payload = buildBMessage(recipients, body, &err);
    if (payload.isEmpty()) {
        emit sendFinished(requestId, QStringLiteral("failed"), err);
        return;
    }
    const bool mapReady = m_status.mapConnected && !m_mapSessionPath.isEmpty();
    if (!mapReady && (!m_started || m_status.targetAddress.isEmpty())) {
        emit sendFinished(requestId, QStringLiteral("failed"),
                          m_status.diagnostic.isEmpty() ? tr("iPhone Messages (MAP) is not connected.") : m_status.diagnostic);
        return;
    }

    const QString tempFile = secureTempDir() + "/send-" + QUuid::createUuid().toString(QUuid::Id128) + ".bmsg";
    QFile f(tempFile);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit sendFinished(requestId, QStringLiteral("failed"), tr("Could not write temporary bMessage file."));
        return;
    }
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(payload);
    f.close();

    PendingSend job;
    job.requestId = requestId;
    job.recipients = recipients;
    job.body = body;
    job.tempFile = tempFile;
    m_sendQueue.enqueue(job);
    if (!mapReady) {
        // MAP is (re)connecting: hold the message briefly instead of failing it.
        if (!m_sendWaitTimer.isActive())
            m_sendWaitTimer.start();
        m_lastFocusNudgeMs = 0;
        nudgeReconnect();
        return;
    }
    if (!m_activeSend.has_value())
        runNextSend();
}

void BluezTransport::failQueuedSends(const QString &error) {
    while (!m_sendQueue.isEmpty()) {
        PendingSend job = m_sendQueue.dequeue();
        QFile::remove(job.tempFile);
        emit sendFinished(job.requestId, QStringLiteral("failed"), error);
    }
}

void BluezTransport::runNextSend() {
    if (m_activeSend.has_value() || m_sendQueue.isEmpty())
        return;
    if (!m_status.mapConnected || m_mapSessionPath.isEmpty()) {
        // Wait for MAP to come back; openMapSession() resumes the queue.
        if (!m_sendWaitTimer.isActive())
            m_sendWaitTimer.start();
        return;
    }

    m_activeSend = m_sendQueue.dequeue();
    m_sendTimeout.start();

    QDBusConnection bus = QDBusConnection(m_mapBusName);
    QDBusMessage call = QDBusMessage::createMethodCall(kObexService, m_mapSessionPath, kObexMapIface, "PushMessage");
    call << m_activeSend->tempFile << QStringLiteral("telecom/msg/outbox") << QVariantMap{};

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 25000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, reqId = m_activeSend->requestId] {
        watcher->deleteLater();
        if (!m_activeSend.has_value() || m_activeSend->requestId != reqId)
            return;
        QDBusPendingReply<QDBusObjectPath, QVariantMap> reply = *watcher;
        if (reply.isError()) {
            finishActiveSend(QStringLiteral("failed"), reply.error().message());
            return;
        }
        m_activeSend->transferPath = reply.argumentAt<0>().path();
        const QString status = reply.argumentAt<1>().value("Status").toString().toLower();
        if (status == "complete") {
            m_activeSend->observedTerminal = true;
            finishActiveSend(QStringLiteral("sent"), {});
        } else if (status == "error") {
            m_activeSend->observedTerminal = true;
            finishActiveSend(QStringLiteral("failed"), tr("iPhone rejected the outgoing message."));
        }
    });
}

void BluezTransport::finishActiveSend(const QString &outcome, const QString &error) {
    if (!m_activeSend.has_value())
        return;
    m_sendTimeout.stop();
    const PendingSend done = *m_activeSend;
    m_activeSend.reset();
    if (!done.tempFile.isEmpty())
        QFile::remove(done.tempFile);
    emit sendFinished(done.requestId, outcome, error);
    runNextSend();
}

void BluezTransport::markMessageRead(const QString &mapHandle) {
    if (mapHandle.isEmpty() || m_mapBusName.isEmpty())
        return;
    const QString objPath = m_mapHandleToPath.value(mapHandle);
    if (objPath.isEmpty())
        return;
    QDBusConnection bus = QDBusConnection(m_mapBusName);
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, objPath, kPropertiesIface, "Set");
    msg << QString::fromLatin1(kObexMsgIface) << QStringLiteral("Read") << QVariant::fromValue(QDBusVariant(true));
    bus.asyncCall(msg);
}

void BluezTransport::syncContacts() {
    if (!m_status.pbapConnected || m_pbapSessionPath.isEmpty()) {
        ensureProfiles();
        emit notice(tr("Waiting for iPhone Contacts (PBAP) connection. Enable Sync Contacts on your iPhone."));
        return;
    }
    if (m_pbapPullInFlight)
        return;
    startPbapSelect();
}

void BluezTransport::startPbapSelect() {
    if (m_pbapSessionPath.isEmpty() || m_pbapPullInFlight)
        return;
    m_pbapPullInFlight = true;
    m_status.syncingContacts = true;
    emit statusChanged();
    QDBusConnection bus = QDBusConnection(m_pbapBusName);
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, m_pbapSessionPath, kObexPbapIface, "Select");
    msg << QStringLiteral("int") << QStringLiteral("pb");

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, busName = m_pbapBusName] {
        watcher->deleteLater();
        if (busName != m_pbapBusName)
            return;
        QDBusPendingReply<> reply = *watcher;
        if (reply.isError()) {
            finishPbapPull(false, reply.error().message());
            return;
        }
        startPbapPull();
    });
}

void BluezTransport::startPbapPull() {
    if (m_pbapSessionPath.isEmpty()) {
        finishPbapPull(false, tr("PBAP session closed."));
        return;
    }
    m_pbapTempFile = secureTempDir() + "/contacts-" + QUuid::createUuid().toString(QUuid::Id128) + ".vcf";
    QVariantMap filter;
    filter.insert(QStringLiteral("Format"), QStringLiteral("vcard30"));
    filter.insert(QStringLiteral("MaxCount"), QVariant::fromValue<quint16>(5000));
    // Offset=1 skips telecom/pb/0.vcf (owner card) per PBAP 1.2.3.
    filter.insert(QStringLiteral("Offset"), QVariant::fromValue<quint16>(1));

    QDBusConnection bus = QDBusConnection(m_pbapBusName);
    QDBusMessage msg = QDBusMessage::createMethodCall(kObexService, m_pbapSessionPath, kObexPbapIface, "PullAll");
    msg << m_pbapTempFile << filter;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg, 45000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, busName = m_pbapBusName] {
        watcher->deleteLater();
        if (busName != m_pbapBusName)
            return;
        QDBusPendingReply<QDBusObjectPath, QVariantMap> reply = *watcher;
        if (reply.isError()) {
            finishPbapPull(false, reply.error().message());
            return;
        }
        m_pbapTransferPath = reply.argumentAt<0>().path();
        const QString status = reply.argumentAt<1>().value("Status").toString().toLower();
        if (status == "complete")
            finishPbapPull(true, {});
        else if (status == "error")
            finishPbapPull(false, tr("Phonebook transfer failed."));
    });
}

void BluezTransport::finishPbapPull(bool ok, const QString &error) {
    if (!m_pbapPullInFlight && m_pbapTempFile.isEmpty())
        return;
    m_pbapGraceTimer.stop();
    const QString file = m_pbapTempFile;
    m_pbapTempFile.clear();
    m_pbapTransferPath.clear();
    m_pbapPullInFlight = false;
    m_status.syncingContacts = false;
    emit statusChanged();

    if (!ok || file.isEmpty()) {
        if (!file.isEmpty())
            QFile::remove(file);
        if (!ok && !error.isEmpty())
            emit notice(tr("Contact sync failed: %1").arg(error));
        return;
    }

    QFile f(file);
    QByteArray raw;
    if (f.open(QIODevice::ReadOnly)) {
        raw = f.readAll();
        f.close();
    }
    QFile::remove(file);
    m_initialContactsSynced = true;
    emit contactsSynced(parseVCardStream(raw));
}

void BluezTransport::ensureAncsBearer() {
    if (!m_started || !m_status.bluetoothAvailable || !m_status.adapterPowered ||
        !m_status.classicConnected || m_status.targetAddress.isEmpty()) {
        return;
    }
    if (m_status.ancsConnected) {
        unregisterAncsAdvertisement();
        return;
    }
    const QString targetPath = devicePathForAddress(m_status.targetAddress);
    if (targetPath.isEmpty() || !m_deviceByPath.value(targetPath).paired)
        return;

    // Only advertise ANCS solicitation AFTER Classic is paired & connected, so
    // iOS attaches the LE link to the same device record and exposes ANCS GATT.
    registerAncsAdvertisement();
    if (!m_leConnected && !m_leDialAttempted && !m_leDialInFlight)
        dialLeBearerOnce();
}

void BluezTransport::registerAncsAdvertisement() {
    if (m_ancsAdvRegistered || m_ancsAdvRegistering || m_adapterPath.isEmpty())
        return;
    auto sys = QDBusConnection::systemBus();
    if (!sys.isConnected())
        return;

    m_ancsAdvRegistering = true;
    m_ancsAdvPath = QStringLiteral("/org/blue/ancs_adv_%1").arg(++m_busGen);
    if (!m_ancsAdv) {
        m_ancsAdv = new AncsAdvertisement(this);
        connect(m_ancsAdv, &AncsAdvertisement::released, this, [this] {
            m_ancsAdvRegistered = false;
            m_ancsAdvRegistering = false;
            if (!m_ancsAdvPath.isEmpty()) {
                QDBusConnection::systemBus().unregisterObject(m_ancsAdvPath);
                m_ancsAdvPath.clear();
            }
        });
    }

    if (!sys.registerObject(m_ancsAdvPath, m_ancsAdv,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllProperties)) {
        m_ancsAdvRegistering = false;
        m_ancsAdvPath.clear();
        return;
    }

    QDBusMessage call = QDBusMessage::createMethodCall(
        kBluezService, m_adapterPath, "org.bluez.LEAdvertisingManager1", "RegisterAdvertisement");
    call << QVariant::fromValue(QDBusObjectPath(m_ancsAdvPath)) << QVariantMap{};

    auto *watcher = new QDBusPendingCallWatcher(sys.asyncCall(call, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, advPath = m_ancsAdvPath] {
        watcher->deleteLater();
        if (advPath != m_ancsAdvPath)
            return;
        m_ancsAdvRegistering = false;
        QDBusPendingReply<> reply = *watcher;
        if (reply.isError()) {
            QDBusConnection::systemBus().unregisterObject(advPath);
            m_ancsAdvPath.clear();
            m_ancsAdvRegistered = false;
            return;
        }
        m_ancsAdvRegistered = true;
    });
}

void BluezTransport::unregisterAncsAdvertisement() {
    m_ancsAdvRegistering = false;
    if (m_ancsAdvPath.isEmpty())
        return;
    auto sys = QDBusConnection::systemBus();
    if (m_ancsAdvRegistered && !m_adapterPath.isEmpty()) {
        QDBusMessage call = QDBusMessage::createMethodCall(
            kBluezService, m_adapterPath, "org.bluez.LEAdvertisingManager1", "UnregisterAdvertisement");
        call << QVariant::fromValue(QDBusObjectPath(m_ancsAdvPath));
        sys.asyncCall(call);
    }
    sys.unregisterObject(m_ancsAdvPath);
    m_ancsAdvPath.clear();
    m_ancsAdvRegistered = false;
}

void BluezTransport::dialLeBearerOnce() {
    const QString targetPath = devicePathForAddress(m_status.targetAddress);
    if (targetPath.isEmpty())
        return;
    m_leDialAttempted = true;
    m_leDialInFlight = true;

    auto sys = QDBusConnection::systemBus();
    // Temporarily prefer LE for this single outbound dial, then restore bredr.
    QDBusMessage pref = QDBusMessage::createMethodCall(kBluezService, targetPath, kPropertiesIface, "Set");
    pref << QStringLiteral("org.bluez.Device1") << QStringLiteral("PreferredBearer")
         << QVariant::fromValue(QDBusVariant(QStringLiteral("le")));
    sys.asyncCall(pref);

    QDBusMessage call = QDBusMessage::createMethodCall(kBluezService, targetPath, "org.bluez.Bearer.LE1", "Connect");
    auto *watcher = new QDBusPendingCallWatcher(sys.asyncCall(call, 15000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, targetPath] {
        watcher->deleteLater();
        m_leDialInFlight = false;
        // Restore PreferredBearer so Classic stays primary for MAP/PBAP.
        QDBusMessage restore = QDBusMessage::createMethodCall(kBluezService, targetPath, kPropertiesIface, "Set");
        restore << QStringLiteral("org.bluez.Device1") << QStringLiteral("PreferredBearer")
                << QVariant::fromValue(QDBusVariant(QStringLiteral("bredr")));
        QDBusConnection::systemBus().asyncCall(restore);

        QDBusPendingReply<> reply = *watcher;
        if (!reply.isError()) {
            m_leConnected = true;
            QTimer::singleShot(800, this, &BluezTransport::refreshDevices);
        }
    });
}

void BluezTransport::bindAncsCharacteristics() {
    if (m_ancsNotifPath.isEmpty() || m_ancsDataPath.isEmpty() || m_ancsControlPath.isEmpty()) {
        if (m_status.ancsConnected) {
            m_status.ancsConnected = false;
            emit statusChanged();
        }
        return;
    }
    if (!m_ancsDataSubscribed)
        subscribeAncsCharacteristic(m_ancsDataPath, false);
    if (!m_ancsNotifSubscribed)
        subscribeAncsCharacteristic(m_ancsNotifPath, true);
}

void BluezTransport::subscribeAncsCharacteristic(const QString &path, bool isNotificationSource) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        kBluezService, path, "org.bluez.GattCharacteristic1", "StartNotify");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, isNotificationSource] {
        watcher->deleteLater();
        QDBusPendingReply<> reply = *watcher;
        const bool ok = !reply.isError() ||
                        reply.error().name().contains("InProgress", Qt::CaseInsensitive);
        if (!ok)
            return;
        if (isNotificationSource)
            m_ancsNotifSubscribed = true;
        else
            m_ancsDataSubscribed = true;
        if (m_ancsNotifSubscribed && m_ancsDataSubscribed && !m_status.ancsConnected) {
            m_status.ancsConnected = true;
            unregisterAncsAdvertisement();
            emit statusChanged();
        }
    });
}

void BluezTransport::handleAncsNotificationSourceValue(const QByteArray &value) {
    const auto ev = parseAncsNotificationSource(value);
    if (!ev.has_value())
        return;
    // EventID 0 = Added, ignore PreExisting replays (bit 2) so reconnects do not
    // flood Control Point with old notifications.
    const bool isAdded = (ev->eventId == 0);
    const bool isPreExisting = (ev->eventFlags & 0x04) != 0;
    if (!isAdded || isPreExisting)
        return;
    if (m_ancsPendingUids.size() < 32)
        m_ancsPendingUids.enqueue(ev->uid);
    pumpAncsControlQueue();
}

void BluezTransport::pumpAncsControlQueue() {
    if (m_ancsWriteInFlight || m_ancsPendingUids.isEmpty() || m_ancsControlPath.isEmpty())
        return;
    m_ancsWriteInFlight = true;
    const quint32 uid = m_ancsPendingUids.dequeue();
    const QByteArray payload = buildAncsGetAttributesCommand(uid);

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kBluezService, m_ancsControlPath, "org.bluez.GattCharacteristic1", "WriteValue");
    msg << payload << QVariantMap{};

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg, 8000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_ancsWriteInFlight = false;
        pumpAncsControlQueue();
    });
}

void BluezTransport::handleAncsDataSourceValue(const QByteArray &value) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (const AncsNotification &n : m_ancsParser.feed(value, nowMs))
        emit ancsNotificationReceived(n);
}

void BluezTransport::onBluezInterfacesAdded(const QDBusObjectPath &path, const DBusInterfaceMap &interfaces) {
    // The iPhone (re)opened an audio stream to this computer.
    if (interfaces.contains("org.bluez.MediaTransport1")) {
        const QString target = devicePathForAddress(m_status.targetAddress);
        if (!target.isEmpty() && path.path().startsWith(target + '/'))
            QTimer::singleShot(1000, this, &BluezTransport::releasePhoneAudio);
    }
    if (interfaces.contains("org.bluez.Device1")) {
        const QVariantMap d = interfaces.value("org.bluez.Device1");
        BluetoothDeviceInfo info;
        info.objectPath = path.path();
        info.address = d.value("Address").toString().toUpper();
        const QString rawName = d.value("Name").toString().trimmed();
        const QString alias = d.value("Alias").toString().trimmed();
        info.hasName = !rawName.isEmpty() || !isMacLikeAlias(alias, info.address);
        info.name = !rawName.isEmpty() ? rawName : (!alias.isEmpty() ? alias : info.address);
        info.paired = d.value("Paired").toBool();
        info.trusted = d.value("Trusted").toBool();
        info.connected = d.value("Connected").toBool();
        info.isAppleLikely = looksLikeAppleDevice(d);
        if (!info.address.isEmpty()) {
            m_deviceByPath.insert(path.path(), info);
            if (info.hasName || info.paired || info.connected || info.address == m_status.targetAddress)
                scheduleDeviceListRebuild();
        }
    }
    if (interfaces.contains("org.bluez.GattCharacteristic1")) {
        const QString targetPath = devicePathForAddress(m_status.targetAddress);
        if (!targetPath.isEmpty() && path.path().startsWith(targetPath + "/")) {
            const QString uuid = interfaces.value("org.bluez.GattCharacteristic1").value("UUID").toString().toLower();
            if (uuid == kAncsNotifUuid) m_ancsNotifPath = path.path();
            else if (uuid == kAncsControlUuid) m_ancsControlPath = path.path();
            else if (uuid == kAncsDataUuid) m_ancsDataPath = path.path();
            bindAncsCharacteristics();
        }
    }
}

void BluezTransport::onBluezInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces) {
    if (interfaces.contains("org.bluez.Device1")) {
        const auto removed = m_deviceByPath.take(path.path());
        if (!removed.address.isEmpty() && (removed.hasName || removed.paired || removed.connected || removed.address == m_status.targetAddress))
            scheduleDeviceListRebuild();
    }
    if (interfaces.contains("org.bluez.GattCharacteristic1")) {
        const QString p = path.path();
        if (p == m_ancsNotifPath) { m_ancsNotifPath.clear(); m_ancsNotifSubscribed = false; }
        if (p == m_ancsDataPath) { m_ancsDataPath.clear(); m_ancsDataSubscribed = false; }
        if (p == m_ancsControlPath) { m_ancsControlPath.clear(); }
        if (m_status.ancsConnected && (m_ancsNotifPath.isEmpty() || m_ancsDataPath.isEmpty())) {
            m_status.ancsConnected = false;
            m_ancsParser.reset();
            emit statusChanged();
        }
    }
}

void BluezTransport::onBluezPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &) {
    const QString senderPath = message().path();
    if (interface == "org.bluez.Adapter1" && senderPath == m_adapterPath) {
        if (changed.contains("Powered"))
            m_status.adapterPowered = changed.value("Powered").toBool();
        if (changed.contains("Discovering"))
            m_status.scanning = changed.value("Discovering").toBool();
        if (changed.contains("Alias"))
            m_status.adapterName = changed.value("Alias").toString();
        updateDiagnostic();
        emit statusChanged();
        return;
    }

    if (interface == "org.bluez.Device1" && m_deviceByPath.contains(senderPath)) {
        auto &info = m_deviceByPath[senderPath];
        bool listRelevantChanged = false;

        if (changed.contains("Name")) {
            const QString n = changed.value("Name").toString().trimmed();
            if (!n.isEmpty() && n != info.name) {
                info.name = n;
                info.hasName = true;
                listRelevantChanged = true;
            }
        }
        if (changed.contains("Alias")) {
            const QString a = changed.value("Alias").toString().trimmed();
            if (!isMacLikeAlias(a, info.address) && a != info.name) {
                info.name = a;
                info.hasName = true;
                listRelevantChanged = true;
            }
        }
        if (changed.contains("Paired")) {
            const bool v = changed.value("Paired").toBool();
            if (v != info.paired) { info.paired = v; listRelevantChanged = true; }
        }
        if (changed.contains("Trusted")) {
            const bool v = changed.value("Trusted").toBool();
            if (v != info.trusted) { info.trusted = v; listRelevantChanged = true; }
        }
        if (changed.contains("Connected")) {
            const bool v = changed.value("Connected").toBool();
            if (v != info.connected) { info.connected = v; listRelevantChanged = true; }
        }
        if (changed.contains("UUIDs") || changed.contains("Name") || changed.contains("Alias")) {
            const bool apple = looksLikeAppleDevice(changed) || info.name.contains("iPhone", Qt::CaseInsensitive) || info.name.contains("iPad", Qt::CaseInsensitive);
            if (apple && !info.isAppleLikely) {
                info.isAppleLikely = true;
                listRelevantChanged = true;
            }
        }

        if (info.address == m_status.targetAddress && info.hasName && !info.name.isEmpty() &&
            info.name != m_status.targetName) {
            m_status.targetName = info.name;
            updateDiagnostic();
            emit statusChanged();
        }

        if (info.address == m_status.targetAddress && changed.contains("Connected") && !m_hasBredrBearer) {
            handleClassicConnectionChanged(info.connected);
        }
        // Device1.Connected false means every link to the phone is down, LE included.
        // iPhones often expose no Bearer.LE1 object, so this is the only sign that
        // the notification link (group chats) has gone too.
        if (info.address == m_status.targetAddress && changed.contains("Connected") && !info.connected) {
            m_leConnected = false;
            m_ancsNotifSubscribed = false;
            m_ancsDataSubscribed = false;
            m_ancsParser.reset();
            m_leDialAttempted = false;
            if (m_status.ancsConnected) {
                m_status.ancsConnected = false;
                emit statusChanged();
            }
        }
        if (info.address == m_status.targetAddress && changed.contains("ServicesResolved") &&
            changed.value("ServicesResolved").toBool()) {
            refreshDevices();
        }
        // Ignore high-frequency RSSI/ManufacturerData ticks so the device list never flickers.
        if (listRelevantChanged)
            scheduleDeviceListRebuild();
        return;
    }

    if (interface == "org.bluez.Bearer.BREDR1" && senderPath == devicePathForAddress(m_status.targetAddress)) {
        m_hasBredrBearer = true;
        if (changed.contains("Connected"))
            handleClassicConnectionChanged(changed.value("Connected").toBool());
        return;
    }

    if (interface == "org.bluez.Bearer.LE1" && senderPath == devicePathForAddress(m_status.targetAddress)) {
        if (changed.contains("Connected")) {
            const bool wasLe = m_leConnected;
            m_leConnected = changed.value("Connected").toBool();
            if (m_leConnected && !wasLe) {
                // If LE returned first when walking back in range, reset Classic backoff and dial immediately.
                m_classicBackoffMs = 5000;
                m_nextClassicDialMs = 0;
                if (!m_status.classicConnected)
                    attemptClassicReconnect();
                QTimer::singleShot(600, this, &BluezTransport::refreshDevices);
            } else if (!m_leConnected && wasLe) {
                m_ancsNotifSubscribed = false;
                m_ancsDataSubscribed = false;
                m_ancsParser.reset();
                m_leDialAttempted = false;
                if (m_status.ancsConnected) {
                    m_status.ancsConnected = false;
                    emit statusChanged();
                }
                ensureAncsBearer();
            }
        }
        return;
    }

    if (interface == "org.bluez.GattCharacteristic1" && changed.contains("Value")) {
        const QByteArray val = changed.value("Value").toByteArray();
        if (senderPath == m_ancsNotifPath)
            handleAncsNotificationSourceValue(val);
        else if (senderPath == m_ancsDataPath)
            handleAncsDataSourceValue(val);
    }
}

void BluezTransport::onMapInterfacesAdded(const QDBusObjectPath &path, const DBusInterfaceMap &interfaces) {
    if (interfaces.contains(kObexMsgIface)) {
        const QVariantMap props = interfaces.value(kObexMsgIface);
        // A MAP event report (new message) creates a bare "notification" object;
        // anything else is an object our own ListMessages just created.
        const bool isEvent = props.value("Status").toString() == QStringLiteral("notification");
        if (!isEvent && m_backfillInFlight && m_backfillIsCatchup)
            return; // the catch-up ListMessages reply handles it with live semantics
        // Events right after (re)connect are usually iOS replaying old ones.
        const bool isCatchup = (!isEvent && m_backfillInFlight) ||
                               (QDateTime::currentMSecsSinceEpoch() - m_mapConnectedAtMs < 4000);
        handleMapMessageProperties(path.path(), props, isCatchup);
    }
}

void BluezTransport::onMapInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces) {
    const QString p = path.path();
    if (p == m_mapSessionPath && interfaces.contains(kObexMapIface)) {
        closeMapSession();
        return;
    }
    if (m_activeSend.has_value() && p == m_activeSend->transferPath && !m_activeSend->observedTerminal) {
        finishActiveSend(QStringLiteral("uncertain"),
                         tr("Transfer ended without confirmation. Check Messages on your iPhone before retrying."));
    }
}

void BluezTransport::onMapPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &) {
    const QString path = message().path();
    if (interface == kObexMsgIface) {
        if (changed.contains("Read") && changed.value("Read").toBool())
            emit messageReadExternally(handleFromMapPath(path));
        if (changed.contains("Subject") || changed.contains("SenderAddress") || changed.contains("Sender")) {
            const bool isCatchup = m_backfillInFlight ||
                                   (QDateTime::currentMSecsSinceEpoch() - m_mapConnectedAtMs < 4000);
            handleMapMessageProperties(path, changed, isCatchup);
        }
        return;
    }
    if (interface == kObexTransferIface && m_activeSend.has_value()) {
        if (m_activeSend->transferPath.isEmpty() || m_activeSend->transferPath == path) {
            const QString st = changed.value("Status").toString().toLower();
            if (st == "complete") {
                m_activeSend->observedTerminal = true;
                finishActiveSend(QStringLiteral("sent"), {});
            } else if (st == "error") {
                m_activeSend->observedTerminal = true;
                finishActiveSend(QStringLiteral("failed"), tr("iPhone reported a message transfer error."));
            }
        }
    }
}

void BluezTransport::onPbapPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &) {
    const QString path = message().path();
    if (interface != kObexTransferIface || !m_pbapPullInFlight)
        return;
    if (!m_pbapTransferPath.isEmpty() && m_pbapTransferPath != path)
        return;
    const QString st = changed.value("Status").toString().toLower();
    if (st == "complete")
        finishPbapPull(true, {});
    else if (st == "error")
        finishPbapPull(false, tr("iPhone reported a contacts transfer error."));
}

void BluezTransport::onPbapInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces) {
    const QString p = path.path();
    if (p == m_pbapSessionPath && interfaces.contains(kObexPbapIface)) {
        closePbapSession();
        return;
    }
    if (m_pbapPullInFlight && p == m_pbapTransferPath) {
        // Fast PBAP transfers can vanish right before the output file becomes visible.
        if (QFileInfo::exists(m_pbapTempFile))
            finishPbapPull(true, {});
        else
            m_pbapGraceTimer.start();
    }
}

void BluezTransport::showDesktopNotification(const QString &title, const QString &body, const QString &threadKey,
                                             const QString &iconPath) {
    auto session = QDBusConnection::sessionBus();
    if (!session.isConnected())
        return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications", "Notify");
    // Matches the installed launcher and its icon: blue-messages natively,
    // the app ID in Flatpak.
    const QString desktopEntry = QGuiApplication::desktopFileName().isEmpty()
                                     ? QStringLiteral("blue-messages") : QGuiApplication::desktopFileName();
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), desktopEntry);
    if (!iconPath.isEmpty())
        hints.insert(QStringLiteral("image-path"), iconPath);
    QStringList actions;
    if (!threadKey.isEmpty()) {
        actions << QStringLiteral("default") << tr("Open");
        if (m_notifInlineReply) {
            actions << QStringLiteral("inline-reply") << tr("Reply");
            hints.insert(QStringLiteral("x-kde-reply-placeholder-text"), tr("Reply to %1").arg(title));
            hints.insert(QStringLiteral("x-kde-reply-submit-button-text"), tr("Send"));
        }
    }
    msg << QStringLiteral("Blue")
        << quint32(0)
        << (iconPath.isEmpty() ? desktopEntry : iconPath)
        << withEmojiPresentation(title)
        << withEmojiPresentation(body)
        << actions
        << hints
        << qint32(5000);
    auto *watcher = new QDBusPendingCallWatcher(session.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, threadKey] {
        watcher->deleteLater();
        QDBusPendingReply<quint32> reply = *watcher;
        if (!reply.isError() && reply.value() > 0 && !threadKey.isEmpty()) {
            if (m_notifThreads.size() > 64)
                m_notifThreads.clear();
            m_notifThreads.insert(reply.value(), threadKey);
        }
    });
}

void BluezTransport::onNotificationActionInvoked(quint32 id, const QString &) {
    const QString key = m_notifThreads.take(id);
    if (!key.isEmpty())
        emit notificationActivated(key);
}

void BluezTransport::onNotificationReplied(quint32 id, const QString &text) {
    const QString key = m_notifThreads.take(id);
    if (!key.isEmpty() && !text.trimmed().isEmpty())
        emit notificationReplied(key, text);
}

void BluezTransport::onNotificationClosed(quint32 id, quint32) {
    m_notifThreads.remove(id);
}

} // namespace blue
