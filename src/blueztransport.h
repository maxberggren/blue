#pragma once

#include "transport.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

namespace blue {

using DBusInterfaceMap = QMap<QString, QVariantMap>;
using DBusManagedObjectMap = QMap<QDBusObjectPath, DBusInterfaceMap>;
using DBusMessageListMap = QMap<QDBusObjectPath, QVariantMap>;
using DBusManufacturerData = QMap<quint16, QDBusVariant>;

// BLE peripheral advertisement soliciting Apple's ANCS GATT service so iOS
// connects the LE bearer and exposes Notifications / Messages group metadata.
class AncsAdvertisement : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.LEAdvertisement1")
    Q_PROPERTY(QString Type READ type)
    Q_PROPERTY(QStringList SolicitUUIDs READ solicitUuids)
    Q_PROPERTY(QStringList Includes READ includes)
    Q_PROPERTY(bool Discoverable READ discoverable)
    Q_PROPERTY(quint16 DiscoverableTimeout READ discoverableTimeout)

public:
    explicit AncsAdvertisement(QObject *parent = nullptr) : QObject(parent) {}

    QString type() const { return QStringLiteral("peripheral"); }
    QStringList solicitUuids() const { return {QStringLiteral("7905f431-b5ce-4e99-a40f-4b1e122d00d0")}; }
    // The computer's Bluetooth name is what makes it show up as a second entry
    // in the iPhone's Bluetooth settings. Tapping it there opens the LE link that
    // carries the iPhone's notifications. Without a name the iPhone lists nothing.
    // (The 31-byte advertisement only fits the name next to the 128-bit UUID.)
    QStringList includes() const { return {QStringLiteral("local-name")}; }
    bool discoverable() const { return true; }
    quint16 discoverableTimeout() const { return 0; } // stays up until ANCS connects

public slots:
    Q_SCRIPTABLE void Release() { emit released(); }

signals:
    void released();
};

class BluezTransport : public Transport, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluezTransport(QObject *parent = nullptr);
    ~BluezTransport() override;

    TransportStatus status() const override { return m_status; }
    QVector<BluetoothDeviceInfo> devices() const override { return m_devices; }

    void start() override;
    void stop() override;
    void setTargetDevice(const QString &address, const QString &name) override;
    void clearTargetDevice() override;
    void refreshDevices() override;
    void setScanning(bool enabled) override;
    void forgetStalePairing(const QString &address);
    void connectDevice(const QString &address) override;
    void respondToPairing(bool accept) override;
    void syncContacts() override;
    void syncInbox() override;
    void nudgeReconnect() override;
    void sendMessage(const QString &requestId, const QStringList &recipients, const QString &body) override;
    void markMessageRead(const QString &mapHandle) override;
    void showDesktopNotification(const QString &title, const QString &body, const QString &threadKey,
                                 const QString &iconPath = {}) override;

public slots:
    // org.bluez.Agent1 callbacks (exported at /org/blue/agent during pairing).
    Q_SCRIPTABLE void Release();
    Q_SCRIPTABLE void RequestConfirmation(const QDBusObjectPath &device, quint32 passkey);
    Q_SCRIPTABLE void RequestAuthorization(const QDBusObjectPath &device);
    Q_SCRIPTABLE void AuthorizeService(const QDBusObjectPath &device, const QString &uuid);
    Q_SCRIPTABLE void Cancel();

private slots:
    void onBluezInterfacesAdded(const QDBusObjectPath &path, const blue::DBusInterfaceMap &interfaces);
    void onBluezInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void onBluezPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onMapInterfacesAdded(const QDBusObjectPath &path, const blue::DBusInterfaceMap &interfaces);
    void onMapInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void onMapPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onPbapPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onPbapInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void onNotificationActionInvoked(quint32 id, const QString &actionKey);
    void onNotificationClosed(quint32 id, quint32 reason);
    void onNotificationReplied(quint32 id, const QString &text);
    void onReconnectTick();

private:
    void releasePhoneAudio();
    struct PendingSend {
        QString requestId;
        QStringList recipients;
        QString body;
        QString tempFile;
        QString transferPath;
        bool observedTerminal = false;
    };

    void updateDiagnostic();
    void registerPairingAgent();
    void unregisterPairingAgent();
    void checkObexAvailability();
    void parseManagedObjects(const DBusManagedObjectMap &objects);
    void scheduleDeviceListRebuild();
    void rebuildDeviceList();
    void ensureProfiles();
    void handleClassicConnectionChanged(bool connected);
    void attemptClassicReconnect();
    void openMapSession();
    void closeMapSession();
    void openPbapSession();
    void closePbapSession();
    void runNextSend();
    void finishActiveSend(const QString &outcome, const QString &error);
    void startInboxBackfill(bool catchup = false);
    void stepInboxFolders(int stepIndex);
    void listInboxMessages();
    void scheduleCatchupBackfill(int delayMs);
    void failQueuedSends(const QString &error);
    void handleMapMessageProperties(const QString &objPath, const QVariantMap &props, bool fromBackfill);
    void fetchFullBMessage(const QString &objPath, const IncomingMessage &fallback, int attempt = 0);
    void startPbapSelect();
    void startPbapPull();
    void finishPbapPull(bool ok, const QString &error);
    void bindAncsCharacteristics();
    void ensureAncsBearer();
    void registerAncsAdvertisement();
    void unregisterAncsAdvertisement();
    void dialLeBearerOnce();
    void subscribeAncsCharacteristic(const QString &path, bool isNotificationSource);
    void pumpAncsControlQueue();
    void handleAncsNotificationSourceValue(const QByteArray &value);
    void handleAncsDataSourceValue(const QByteArray &value);

    static QString handleFromMapPath(const QString &objPath);
    QString devicePathForAddress(const QString &address) const;
    QString newPrivateBusName(const QString &prefix);

    bool m_started = false;
    TransportStatus m_status;
    QString m_adapterPath;
    QHash<QString, BluetoothDeviceInfo> m_deviceByPath;
    QVector<BluetoothDeviceInfo> m_devices;

    // Separate private session D-Bus connections keep MAP and PBAP isolated.
    int m_busGen = 0;
    QString m_mapBusName;
    QString m_mapSessionPath;
    bool m_mapConnecting = false;
    bool m_mapEverConnected = false;
    qint64 m_mapConnectedAtMs = 0;
    bool m_backfillInFlight = false;
    // A catch-up listing (periodic poll / failed fetch) reports new messages as
    // live so recent unread ones still notify; the connect-time one does not.
    bool m_backfillIsCatchup = false;
    bool m_backfillPending = false;
    int m_backfillFailures = 0;
    qint64 m_lastBackfillMs = 0;
    QSet<QString> m_knownHandles;
    QSet<QString> m_fullBodyFetched;   // handles whose complete bMessage was pulled this run
    QTimer m_inboxPollTimer;
    QTimer m_catchupTimer;
    QTimer m_sendWaitTimer;
    QHash<quint32, QString> m_notifThreads;
    bool m_notifInlineReply = false; // the notification server can show a reply box
    QHash<QString, QString> m_mapHandleToPath;
    QHash<QString, IncomingMessage> m_partialMessages;

    QString m_pbapBusName;
    QString m_pbapSessionPath;
    bool m_pbapConnecting = false;
    bool m_pbapPullInFlight = false;
    bool m_initialContactsSynced = false;
    QString m_pbapTempFile;
    QString m_pbapTransferPath;
    QTimer m_pbapGraceTimer;

    // Serialized outgoing MAP PushMessage queue.
    QQueue<PendingSend> m_sendQueue;
    std::optional<PendingSend> m_activeSend;
    QTimer m_sendTimeout;

    // ANCS BLE GATT state.
    QString m_ancsNotifPath;
    QString m_ancsDataPath;
    QString m_ancsControlPath;
    bool m_ancsNotifSubscribed = false;
    bool m_ancsDataSubscribed = false;
    bool m_ancsWriteInFlight = false;
    bool m_leConnected = false;
    bool m_hasBredrBearer = false;
    bool m_leDialAttempted = false;
    bool m_leDialInFlight = false;
    bool m_classicDialInFlight = false;
    int m_classicBackoffMs = 5000;
    int m_classicBusyStreak = 0;   // consecutive "In Progress" dial results
    qint64 m_nextClassicDialMs = 0;
    qint64 m_lastFocusNudgeMs = 0;
    bool m_ancsAdvRegistered = false;
    bool m_ancsAdvRegistering = false;
    QString m_ancsAdvPath;
    AncsAdvertisement *m_ancsAdv = nullptr;
    QQueue<quint32> m_ancsPendingUids;
    AncsDataParser m_ancsParser;

    QDBusServiceWatcher m_obexWatcher;
    QTimer m_reconnectTimer;
    QTimer m_mapContactGraceTimer;
    QTimer m_deviceListDebounce;

    bool m_agentRegistered = false;
    bool m_hasPendingPairing = false;
    QDBusMessage m_pendingPairingReply;
};

} // namespace blue

Q_DECLARE_METATYPE(blue::DBusInterfaceMap)
Q_DECLARE_METATYPE(blue::DBusManagedObjectMap)
Q_DECLARE_METATYPE(blue::DBusMessageListMap)
Q_DECLARE_METATYPE(blue::DBusManufacturerData)
