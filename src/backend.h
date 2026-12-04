#pragma once

#include "avatar.h"
#include "models.h"
#include "portalfilepicker.h"
#include "protocol.h"
#include "store.h"
#include "transport.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>

namespace blue {

class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QObject *threads READ threadsModel CONSTANT)
    Q_PROPERTY(QObject *messages READ messagesModel CONSTANT)
    Q_PROPERTY(QObject *devices READ devicesModel CONSTANT)
    Q_PROPERTY(QObject *contacts READ contactsModel CONSTANT)

    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool adapterPowered READ adapterPowered NOTIFY statusChanged)
    Q_PROPERTY(bool obexAvailable READ obexAvailable NOTIFY statusChanged)
    Q_PROPERTY(bool classicConnected READ classicConnected NOTIFY statusChanged)
    Q_PROPERTY(bool mapConnected READ mapConnected NOTIFY statusChanged)
    Q_PROPERTY(bool mapRefusedBusy READ mapRefusedBusy NOTIFY statusChanged)
    Q_PROPERTY(bool pbapConnected READ pbapConnected NOTIFY statusChanged)
    Q_PROPERTY(bool syncingContacts READ syncingContacts NOTIFY statusChanged)
    Q_PROPERTY(QString contactsSyncStatus READ contactsSyncStatus NOTIFY contactsSyncStatusChanged)
    Q_PROPERTY(bool ancsConnected READ ancsConnected NOTIFY statusChanged)
    // "ok", "off" (no notification link), "silenced" (link up but the iPhone sends no
    // Messages notifications), "noPreviews" (notifications arrive without text).
    Q_PROPERTY(QString groupChatsState READ groupChatsState NOTIFY groupChatsStateChanged)
    Q_PROPERTY(QString computerName READ computerName NOTIFY statusChanged)
    // Group chats have connected with this phone before: the iPhone reconnects them
    // on its own (slowly), so there's nothing to tap, only to wait.
    Q_PROPERTY(bool groupChatsPairedBefore READ groupChatsPairedBefore NOTIFY groupChatsStateChanged)
    Q_PROPERTY(bool pairingStale READ pairingStale NOTIFY statusChanged)
    Q_PROPERTY(bool showAllDevices READ showAllDevices WRITE setShowAllDevices NOTIFY showAllDevicesChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY statusChanged)
    Q_PROPERTY(QString targetAddress READ targetAddress NOTIFY statusChanged)
    Q_PROPERTY(QString targetName READ targetName NOTIFY statusChanged)
    Q_PROPERTY(QString diagnostic READ diagnostic NOTIFY statusChanged)
    Q_PROPERTY(QString statusSummary READ statusSummary NOTIFY statusChanged)
    Q_PROPERTY(bool readyToSend READ readyToSend NOTIFY statusChanged)

    Q_PROPERTY(QString activeThreadKey READ activeThreadKey NOTIFY activeThreadChanged)
    Q_PROPERTY(QString activeThreadTitle READ activeThreadTitle NOTIFY activeThreadChanged)
    Q_PROPERTY(QString activeThreadInitials READ activeThreadInitials NOTIFY activeThreadChanged)
    Q_PROPERTY(QString activeThreadSubtitle READ activeThreadSubtitle NOTIFY activeThreadChanged)
    Q_PROPERTY(bool activeThreadIsGroup READ activeThreadIsGroup NOTIFY activeThreadChanged)
    Q_PROPERTY(bool activeThreadGroupConfirmed READ activeThreadGroupConfirmed NOTIFY activeThreadChanged)
    Q_PROPERTY(bool activeThreadPinned READ activeThreadPinned NOTIFY activeThreadChanged)
    Q_PROPERTY(QString activeThreadReplyCsv READ activeThreadReplyCsv NOTIFY activeThreadChanged)
    Q_PROPERTY(bool canSendInActiveThread READ canSendInActiveThread NOTIFY activeThreadChanged)

    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(QString contactSearchQuery READ contactSearchQuery WRITE setContactSearchQuery NOTIFY contactSearchQueryChanged)
    Q_PROPERTY(QString deviceSearchQuery READ deviceSearchQuery WRITE setDeviceSearchQuery NOTIFY deviceSearchQueryChanged)
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY dataChanged)
    Q_PROPERTY(int contactCount READ contactCount NOTIFY dataChanged)
    Q_PROPERTY(bool notificationsEnabled READ notificationsEnabled WRITE setNotificationsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY settingsChanged)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth WRITE setSidebarWidth NOTIFY settingsChanged)
    Q_PROPERTY(double uiZoom READ uiZoom WRITE setUiZoom NOTIFY settingsChanged)
    Q_PROPERTY(QString noticeText READ noticeText NOTIFY noticeChanged)
    Q_PROPERTY(QString pairingDeviceName READ pairingDeviceName NOTIFY pairingPromptChanged)
    Q_PROPERTY(QString pairingPasskey READ pairingPasskey NOTIFY pairingPromptChanged)
    Q_PROPERTY(int avatarVersion READ avatarVersion NOTIFY avatarsChanged)
    Q_PROPERTY(bool demoMode READ demoMode NOTIFY statusChanged)

public:
    explicit Backend(const QString &dbPath = {}, Transport *customTransport = nullptr, QObject *parent = nullptr);
    ~Backend() override;

    void start();
    void loadDemoData();

    Store &store() { return m_store; }
    const Store &store() const { return m_store; }
    Transport *transport() const { return m_transport; }
    AvatarManager *avatars() { return &m_avatars; }

    using SendCallback = std::function<void(const QString &outcome, const QString &error, qint64 msgId)>;
    void sendTextToThread(const QString &threadKey,
                          const QString &title,
                          bool isGroup,
                          const QStringList &recipients,
                          const QString &body,
                          SendCallback callback);

    QObject *threadsModel() { return &m_threadsModel; }
    QObject *messagesModel() { return &m_messagesModel; }
    QObject *devicesModel() { return &m_devicesModel; }
    QObject *contactsModel() { return &m_contactsModel; }

    bool bluetoothAvailable() const { return currentStatus().bluetoothAvailable; }
    bool adapterPowered() const { return currentStatus().adapterPowered; }
    bool obexAvailable() const { return currentStatus().obexAvailable; }
    bool classicConnected() const { return currentStatus().classicConnected; }
    bool mapConnected() const { return currentStatus().mapConnected; }
    bool mapRefusedBusy() const { return currentStatus().mapRefusedBusy; }
    bool pbapConnected() const { return currentStatus().pbapConnected; }
    bool syncingContacts() const { return currentStatus().syncingContacts; }
    QString contactsSyncStatus() const { return m_contactsSyncStatus; }
    bool ancsConnected() const { return currentStatus().ancsConnected; }
    bool scanning() const { return currentStatus().scanning; }
    QString groupChatsState() const;
    QString computerName() const;
    bool groupChatsPairedBefore() const;
    bool pairingStale() const { return currentStatus().pairingStale; }
    bool showAllDevices() const { return m_showAllDevices; }
    void setShowAllDevices(bool on);
    QString targetAddress() const { return currentStatus().targetAddress; }
    QString targetName() const { return currentStatus().targetName; }
    QString diagnostic() const { return currentStatus().diagnostic; }
    QString statusSummary() const;
    bool readyToSend() const { return currentStatus().mapConnected; }

    QString activeThreadKey() const { return m_activeThreadKey; }
    QString activeThreadTitle() const;
    QString activeThreadInitials() const;
    QString activeThreadSubtitle() const;
    bool activeThreadIsGroup() const;
    bool activeThreadGroupConfirmed() const;
    bool activeThreadPinned() const;
    QString activeThreadReplyCsv() const;
    bool canSendInActiveThread() const;

    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString &q);

    QString contactSearchQuery() const { return m_contactSearchQuery; }
    void setContactSearchQuery(const QString &q);

    QString deviceSearchQuery() const { return m_deviceSearchQuery; }
    void setDeviceSearchQuery(const QString &q);

    int totalUnread() const { return m_totalUnread; }
    int contactCount() const { return m_contactCount; }

    bool notificationsEnabled() const { return m_notificationsEnabled; }
    void setNotificationsEnabled(bool enabled);
    bool sidebarCollapsed() const { return m_sidebarCollapsed; }
    void setSidebarCollapsed(bool collapsed);
    int sidebarWidth() const { return m_sidebarWidth; }
    void setSidebarWidth(int width);
    double uiZoom() const { return m_uiZoom; }
    void setUiZoom(double zoom);

    QString noticeText() const { return m_noticeText; }
    QString pairingDeviceName() const { return m_pairingDeviceName; }
    QString pairingPasskey() const { return m_pairingPasskey; }
    int avatarVersion() const { return m_avatarVersion; }
    bool demoMode() const { return m_demoMode; }

    Q_INVOKABLE void selectThread(const QString &threadKey);
    Q_INVOKABLE void selectNextThread();
    Q_INVOKABLE void selectPrevThread();
    Q_INVOKABLE void markActiveRead();
    Q_INVOKABLE void markThreadRead(const QString &threadKey);
    Q_INVOKABLE void togglePinActive();
    Q_INVOKABLE void togglePinThread(const QString &threadKey);
    // Names of every synced contact sharing a direct thread's number (empty
    // unless there is more than one to choose between).
    Q_INVOKABLE QStringList contactNameChoices(const QString &threadKey) const;
    Q_INVOKABLE void chooseContactName(const QString &threadKey, const QString &name);
    // Local name for a conversation, remembered by Blue; empty goes back to the phone's name.
    Q_INVOKABLE void renameThread(const QString &threadKey, const QString &name);
    Q_INVOKABLE QString phoneNameForThread(const QString &threadKey) const;
    Q_INVOKABLE bool threadHasCustomName(const QString &threadKey) const;
    Q_INVOKABLE void deleteActiveThread();
    Q_INVOKABLE void deleteThread(const QString &threadKey);

    Q_INVOKABLE bool sendText(const QString &body);
    Q_INVOKABLE bool retryMessage(qint64 messageId, const QString &body);
    Q_INVOKABLE void copyText(const QString &text);
    // Rich text with short clickable links, or "" when the text has none.
    Q_INVOKABLE QString linkLabelsToUrls(const QString &copied, const QString &body) const { return expandLinkLabels(copied, body); }
    Q_INVOKABLE QString linkify(const QString &text, const QString &color) const;
    // Text remix for the composer: [{id, name, preview}] for the selected text,
    // the result of one effect, and big-letter banners.
    Q_INVOKABLE QVariantList textEffects(const QString &sample) const;
    Q_INVOKABLE QString applyTextEffect(const QString &id, const QString &text) const;
    Q_INVOKABLE QVariantList bannerStyles() const;
    Q_INVOKABLE QString makeBanner(const QString &text, const QString &style) const;
    // Newest received message in the open conversation (context for the preview).
    Q_INVOKABLE QString lastIncomingText() const;
    // Original text of the message at a row of the conversation (row 0 = newest).
    Q_INVOKABLE QString messageBodyAt(int row) const { return m_messagesModel.messageAtRow(row).body; }
    // Copies text selected across several messages (rows oldest first, with the
    // selected part of each) as a readable transcript: names and times, plain
    // text and HTML.
    Q_INVOKABLE void copyMessageParts(const QVariantList &rows, const QStringList &parts);
    Q_INVOKABLE QString draftForThread(const QString &threadKey) const;
    Q_INVOKABLE void setDraftForThread(const QString &threadKey, const QString &text);
    Q_INVOKABLE QString startConversation(const QString &address, const QString &displayName = {});
    Q_INVOKABLE bool confirmGroupRoster(const QString &recipientsCsv);

    Q_INVOKABLE void chooseDevice(const QString &address, const QString &name);
    Q_INVOKABLE void confirmPairing(bool accept);
    Q_INVOKABLE void forgetDevice();
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void toggleScanning();
    Q_INVOKABLE void syncContacts();
    Q_INVOKABLE void syncInbox();
    // Host setup checks (BlueZ, OBEX, main.conf) with copy-paste fixes.
    Q_INVOKABLE QVariantList systemChecks() const;

    Q_INVOKABLE void setWindowFocused(bool focused);
    Q_INVOKABLE void dismissNotice();
    Q_INVOKABLE void ensureContactsLoaded();
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE QString avatarUrl(const QString &key) const;
    Q_INVOKABLE bool hasCustomAvatar(const QString &key) const;
    Q_INVOKABLE bool hasCustomAvatarOverride(const QString &key) const;
    Q_INVOKABLE void pickAvatarForThread(const QString &threadKey);
    Q_INVOKABLE void randomizeAvatarForThread(const QString &threadKey);
    Q_INVOKABLE bool saveCroppedAvatar(const QString &threadKey,
                                       const QString &sourcePath,
                                       double normX,
                                       double normY,
                                       double normW,
                                       double normH);
    Q_INVOKABLE void resetAvatarForThread(const QString &threadKey);
    Q_INVOKABLE QString formatTimestamp(qint64 epochMs) const;
    Q_INVOKABLE QString formatThreadTime(qint64 epochMs) const;

signals:
    void statusChanged();
    void activeThreadChanged();
    void searchQueryChanged();
    void contactSearchQueryChanged();
    void deviceSearchQueryChanged();
    void groupChatsStateChanged();
    void showAllDevicesChanged();
    void dataChanged();
    void settingsChanged();
    void noticeChanged();
    void contactsSyncStatusChanged();
    void pairingPromptChanged();
    void avatarsChanged();
    void avatarCropRequested(const QString &threadKey, const QString &imageUrl, const QString &sourcePath);
    void notificationActivated(const QString &threadKey);

private:
    TransportStatus currentStatus() const;
    void reloadThreads();
    void reloadActiveMessages();
    void reloadContacts();
    void reloadDevices();
    void setNotice(const QString &text, int clearAfterMs = 6000);

    void onIncomingMessage(const IncomingMessage &msg);
    void processIncomingMessage(const IncomingMessage &msg, bool mayWaitForNotification);
    void onMessageReadExternally(const QString &mapHandle);
    void onAncsNotification(const AncsNotification &notif);
    void onContactsSynced(const QVector<ContactRecord> &contacts);
    void onSendFinished(const QString &requestId, const QString &outcome, const QString &error);

    Store m_store;
    AvatarManager m_avatars;
    PortalFilePicker m_filePicker;
    int m_avatarVersion = 1;
    QHash<QString, int> m_avatarVersions;
    Transport *m_transport = nullptr;
    bool m_ownsTransport = false;
    bool m_demoMode = false;
    TransportStatus m_demoStatus;

    ThreadListModel m_threadsModel;
    MessageListModel m_messagesModel;
    DeviceListModel m_devicesModel;
    ContactListModel m_contactsModel;

    GroupCorrelator m_correlator;
    QString m_activeThreadKey;
    std::optional<StoredThread> m_activeThread;
    QString m_searchQuery;
    QString m_contactSearchQuery;
    QString m_deviceSearchQuery;
    bool m_showAllDevices = false;
    int m_unnotifiedStreak = 0;      // consecutive live messages with no iPhone notification
    bool m_notificationsWithoutText = false;
    bool m_notificationsEnabled = true;
    bool m_sidebarCollapsed = false;
    int m_sidebarWidth = 300;
    double m_uiZoom = 1.0;
    bool m_windowFocused = true;
    QString m_noticeText;
    QString m_contactsSyncStatus;
    QString m_pairingDeviceName;
    QString m_pairingPasskey;
    QTimer m_noticeTimer;
    QTimer m_backfillReloadTimer;
    bool m_backfillReloadActive = false;
    bool m_contactsLoaded = false;
    int m_totalUnread = 0;
    int m_contactCount = 0;

    QHash<QString, qint64> m_pendingSends;
    QHash<QString, SendCallback> m_sendCallbacks; // requestId -> messageId
    QHash<QString, QString> m_drafts;      // threadKey -> unsent draft text
};

} // namespace blue
