#pragma once

#include "protocol.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace blue {

struct BluetoothDeviceInfo {
    QString address;    // AA:BB:CC:DD:EE:FF
    QString name;
    QString objectPath;
    bool hasName = false;
    bool paired = false;
    bool trusted = false;
    bool connected = false;
    bool isAppleLikely = false;
};

struct IncomingMessage {
    QString mapHandle;
    QString senderAddress;
    QString senderName;
    QString body;
    qint64 timestampMs = 0;
    bool read = false;
    bool fromBackfill = false;
};

struct TransportStatus {
    bool bluetoothAvailable = false;
    bool adapterPowered = false;
    bool obexAvailable = false;
    bool classicConnected = false;
    bool mapConnected = false;
    bool mapRefusedBusy = false; // Connection refused (111): another computer holds MAP
    bool pairingStale = false;   // br-connection-key-missing: the iPhone forgot this computer
    bool pbapConnected = false;
    bool syncingContacts = false;
    bool ancsConnected = false;
    bool scanning = false;
    QString targetAddress;
    QString targetName;
    QString adapterName;        // this computer's Bluetooth name, as the iPhone lists it
    QString diagnostic; // Actionable error or next step when something is missing
};

// Abstract Bluetooth/messaging transport, like tenfold's platform.h.
// BluezTransport implements it against BlueZ + obexd; tests and demo/screenshot
// mode inject a lightweight fake transport with zero hardware side effects.
class Transport : public QObject {
    Q_OBJECT

public:
    explicit Transport(QObject *parent = nullptr) : QObject(parent) {}
    ~Transport() override = default;

    virtual TransportStatus status() const = 0;
    virtual QVector<BluetoothDeviceInfo> devices() const = 0;

    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void setTargetDevice(const QString &address, const QString &name) = 0;
    virtual void clearTargetDevice() = 0;
    virtual void refreshDevices() = 0;
    virtual void setScanning(bool enabled) = 0;
    virtual void connectDevice(const QString &address) = 0;
    virtual void respondToPairing(bool accept) = 0;
    virtual void syncContacts() = 0;
    virtual void syncInbox() = 0;
    virtual void nudgeReconnect() = 0;
    virtual void sendMessage(const QString &requestId, const QStringList &recipients, const QString &body) = 0;
    virtual void markMessageRead(const QString &mapHandle) = 0;
    virtual void showDesktopNotification(const QString &title, const QString &body, const QString &threadKey,
                                         const QString &iconPath = {}) = 0;
    // Whether the iPhone may play its audio (music, calls) through this computer.
    // Off by default: the phone keeps its own speaker and headphones.
    virtual void setPhoneAudioHere(bool) {}

signals:
    void statusChanged();
    void devicesChanged();
    void messageReceived(const blue::IncomingMessage &message);
    void messageReadExternally(const QString &mapHandle);
    void ancsNotificationReceived(const blue::AncsNotification &notification);
    void contactsSynced(const QVector<blue::ContactRecord> &contacts);
    void sendFinished(const QString &requestId, const QString &outcome, const QString &error);
    // outcome: "sent", "uncertain", "failed"
    void pairingPromptChanged(const QString &deviceName, const QString &passkey);
    void notificationActivated(const QString &threadKey);
    // Text typed into a notification's reply box (freedesktop "inline-reply").
    void notificationReplied(const QString &threadKey, const QString &text);
    void notice(const QString &text);
};

} // namespace blue
