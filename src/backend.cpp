#include "backend.h"
#include "textfx.h"
#include "platform.h"
#include "blueztransport.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QLocale>
#include <QMimeData>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <cmath>

namespace blue {

Backend::Backend(const QString &dbPath, Transport *customTransport, QObject *parent)
    : QObject(parent),
      m_avatars(dbPath.isEmpty() ? QString() : QFileInfo(dbPath).absolutePath()),
      m_filePicker(this) {
    QString resolvedDb = dbPath;
    if (resolvedDb.isEmpty()) {
        QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (dataDir.isEmpty())
            dataDir = QDir::homePath() + "/.local/share/blue";
        resolvedDb = dataDir + "/blue.db";
    }

    QString dbErr;
    if (!m_store.open(resolvedDb, &dbErr))
        setNotice(tr("Could not open local database: %1").arg(dbErr), 0);
    else {
        if (!m_store.recoveryNotice().isEmpty())
            setNotice(m_store.recoveryNotice(), 0);
        // Apply the current contact-name rules to existing conversations.
        m_store.learnContactNamesFromStoredReactions();
        m_store.reconcileDirectThreads();
    }

    m_notificationsEnabled = m_store.meta(QStringLiteral("notifications_enabled"), QStringLiteral("1")) != "0";
    m_sidebarCollapsed = m_store.meta(QStringLiteral("sidebar_collapsed"), QStringLiteral("0")) == "1";
    const int savedWidth = m_store.meta(QStringLiteral("sidebar_width"), QStringLiteral("300")).toInt();
    m_sidebarWidth = qBound(210, savedWidth > 0 ? savedWidth : 300, 480);
    bool zoomOk = false;
    const double savedZoom = m_store.meta(QStringLiteral("ui_zoom"), QStringLiteral("1.0")).toDouble(&zoomOk);
    m_uiZoom = zoomOk ? qBound(0.75, savedZoom, 1.60) : 1.0;

    if (customTransport) {
        m_transport = customTransport;
        m_ownsTransport = false;
    } else {
        m_transport = new BluezTransport(this);
        m_ownsTransport = true;
    }

    connect(m_transport, &Transport::statusChanged, this, [this] {
        if (!m_demoMode && m_transport) {
            const auto st = m_transport->status();
            if (!st.targetAddress.isEmpty() && !st.targetName.isEmpty() &&
                st.targetName != m_store.meta(QStringLiteral("target_name"))) {
                m_store.setMeta(QStringLiteral("target_name"), st.targetName);
            }
        }
        emit statusChanged();
        emit activeThreadChanged();
    });
    connect(m_transport, &Transport::devicesChanged, this, [this] {
        reloadDevices();
    });
    connect(m_transport, &Transport::messageReceived, this, &Backend::onIncomingMessage);
    connect(m_transport, &Transport::messageReadExternally, this, &Backend::onMessageReadExternally);
    connect(m_transport, &Transport::ancsNotificationReceived, this, &Backend::onAncsNotification);
    connect(this, &Backend::statusChanged, this, &Backend::groupChatsStateChanged);
    connect(this, &Backend::statusChanged, this, [this] {
        if (ancsConnected() && !m_demoMode && !groupChatsPairedBefore())
            m_store.setMeta(QStringLiteral("group_chats_paired"), QStringLiteral("1"));
    });
    connect(m_transport, &Transport::contactsSynced, this, &Backend::onContactsSynced);
    connect(m_transport, &Transport::sendFinished, this, &Backend::onSendFinished);
    connect(m_transport, &Transport::notificationActivated, this, [this](const QString &threadKey) {
        if (!threadKey.isEmpty()) {
            selectThread(threadKey);
            emit notificationActivated(threadKey);
        }
    });
    connect(m_transport, &Transport::notificationReplied, this, [this](const QString &threadKey, const QString &text) {
        const auto thread = m_store.getThread(threadKey);
        auto failed = [this, threadKey](const QString &why) {
            m_transport->showDesktopNotification(tr("Reply not sent"), why, threadKey);
        };
        if (!thread || thread->replyAddresses.isEmpty())
            return failed(tr("This conversation has no reply address."));
        if (thread->isGroup && !thread->groupConfirmed)
            return failed(tr("Confirm the group recipients in Blue before replying."));
        // Replying means it was read.
        const QStringList handles = m_store.markThreadRead(threadKey);
        for (const QString &h : handles)
            m_transport->markMessageRead(h);
        sendTextToThread(threadKey, thread->title, thread->isGroup, thread->replyAddresses, text,
                         [failed](const QString &outcome, const QString &error, qint64) {
                             if (outcome == QStringLiteral("failed"))
                                 failed(error);
                         });
    });
    connect(m_transport, &Transport::pairingPromptChanged, this, [this](const QString &name, const QString &passkey) {
        m_pairingDeviceName = name;
        m_pairingPasskey = passkey;
        emit pairingPromptChanged();
    });
    connect(m_transport, &Transport::notice, this, [this](const QString &msg) {
        if (msg.startsWith(tr("Contact sync failed:"), Qt::CaseInsensitive) ||
            msg.contains("PBAP", Qt::CaseInsensitive)) {
            m_contactsSyncStatus = msg;
            emit contactsSyncStatusChanged();
        }
        setNotice(msg);
    });

    m_noticeTimer.setSingleShot(true);
    connect(&m_noticeTimer, &QTimer::timeout, this, &Backend::dismissNotice);

    m_backfillReloadTimer.setSingleShot(true);
    m_backfillReloadTimer.setInterval(25);
    connect(&m_backfillReloadTimer, &QTimer::timeout, this, [this] {
        const bool reloadActive = m_backfillReloadActive;
        m_backfillReloadActive = false;
        reloadThreads();
        if (m_activeThreadKey.isEmpty() && !m_threadsModel.threads().isEmpty())
            selectThread(m_threadsModel.threads().first().threadKey);
        else if (reloadActive)
            reloadActiveMessages();
    });

    connect(&m_filePicker, &PortalFilePicker::imagePicked, this, [this](const QString &key, const QString &path) {
        QImageReader probe(path);
        if (!probe.canRead()) {
            setNotice(tr("Selected file is not a readable image."));
            return;
        }
        emit avatarCropRequested(key, QUrl::fromLocalFile(path).toString(), path);
    });
    connect(&m_filePicker, &PortalFilePicker::failed, this, [this](const QString &err) { setNotice(err); });

    m_contactCount = m_store.contactCount();
    reloadThreads();
    if (!m_threadsModel.threads().isEmpty())
        selectThread(m_threadsModel.threads().first().threadKey);
}

Backend::~Backend() {
    if (m_transport && m_ownsTransport)
        m_transport->stop();
}

void Backend::start() {
    if (m_demoMode || !m_transport)
        return;
    const QString savedAddr = m_store.meta(QStringLiteral("target_address"));
    const QString savedName = m_store.meta(QStringLiteral("target_name"));
    m_transport->start();
    if (!savedAddr.isEmpty())
        m_transport->setTargetDevice(savedAddr, savedName);
    m_devicesModel.setDevices(m_transport->devices(), savedAddr);
    emit statusChanged();
}

void Backend::loadDemoData() {
    m_demoMode = true;
    m_demoStatus = {};
    m_demoStatus.bluetoothAvailable = true;
    m_demoStatus.adapterPowered = true;
    m_demoStatus.obexAvailable = true;
    m_demoStatus.classicConnected = true;
    m_demoStatus.mapConnected = true;
    m_demoStatus.pbapConnected = true;
    m_demoStatus.ancsConnected = true;
    m_demoStatus.targetAddress = QStringLiteral("A4:83:E7:21:9C:04");
    m_demoStatus.targetName = QStringLiteral("Alex's iPhone");

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto minsAgo = [now](int m) { return now - qint64(m) * 60 * 1000; };

    QVector<ContactRecord> sampleContacts;
    sampleContacts.append({QStringLiteral("Maja Lind"), {}, {
        {QStringLiteral("+46 70 555 0142"), QStringLiteral("+46705550142"), QStringLiteral("phone"), QStringLiteral("iPhone")},
        {QStringLiteral("maja@example.com"), QStringLiteral("maja@example.com"), QStringLiteral("email"), QStringLiteral("Apple ID")},
    }});
    sampleContacts.append({QStringLiteral("Sam Rivera"), {}, {
        {QStringLiteral("+1 415 555 0199"), QStringLiteral("+14155550199"), QStringLiteral("phone"), QStringLiteral("Mobile")},
    }});
    sampleContacts.append({QStringLiteral("Nora Chen"), {}, {
        {QStringLiteral("nora.chen@example.org"), QStringLiteral("nora.chen@example.org"), QStringLiteral("email"), QStringLiteral("iCloud")},
    }});
    m_store.replaceContacts(sampleContacts);

    QString majaKey = m_store.resolveDirectThreadKey(QStringLiteral("+46705550142"));
    m_store.recordIncomingMessage(majaKey, QStringLiteral("Maja Lind"), false, {QStringLiteral("+46705550142")},
                                  QStringLiteral("+46705550142"), QStringLiteral("Maja Lind"),
                                  QStringLiteral("Are we still on for coffee at 15:00?"), minsAgo(48), true, QStringLiteral("demo-1"));
    m_store.recordOutgoingMessage(majaKey, QStringLiteral("Maja Lind"), false, {QStringLiteral("+46705550142")},
                                  QStringLiteral("Yes! Heading out in ten minutes."), minsAgo(44), QStringLiteral("sent"));
    m_store.recordIncomingMessage(majaKey, QStringLiteral("Maja Lind"), false, {QStringLiteral("+46705550142")},
                                  QStringLiteral("+46705550142"), QStringLiteral("Maja Lind"),
                                  QStringLiteral("This is the place: https://www.example.com/sv-se/cafes/stockholm/sodermalm-window-table/884965?utm_source=share&utm_medium=ios"),
                                  minsAgo(40), true, QStringLiteral("demo-1b"));
    m_store.recordOutgoingMessage(majaKey, QStringLiteral("Maja Lind"), false, {QStringLiteral("+46705550142")},
                                  QStringLiteral("Nice! Parking is here https://maps.example.org/place/ringvagen-12 (cheap after 18)."),
                                  minsAgo(30), QStringLiteral("sent"));
    m_store.recordIncomingMessage(majaKey, QStringLiteral("Maja Lind"), false, {QStringLiteral("maja@example.com")},
                                  QStringLiteral("maja@example.com"), QStringLiteral("Maja Lind"),
                                  QStringLiteral("Perfect, I grabbed a table by the window. See you soon!"), minsAgo(4), true, QStringLiteral("demo-2"));
    m_store.toggleThreadPinned(majaKey);

    QString samKey = m_store.resolveDirectThreadKey(QStringLiteral("+14155550199"));
    m_store.recordIncomingMessage(samKey, QStringLiteral("Sam Rivera"), false, {QStringLiteral("+14155550199")},
                                  QStringLiteral("+14155550199"), QStringLiteral("Sam Rivera"),
                                  QStringLiteral("Pushed the release branch — tests are all green."), minsAgo(19), false, QStringLiteral("demo-3"));

    QString grpKey = QStringLiteral("group:named:Weekend Climb");
    m_store.recordIncomingMessage(grpKey, QStringLiteral("Weekend Climb"), true,
                                  {QStringLiteral("+46705550142"), QStringLiteral("nora.chen@example.org")},
                                  QStringLiteral("nora.chen@example.org"), QStringLiteral("Nora Chen"),
                                  QStringLiteral("Bringing the extra chalk bag and two ropes."), minsAgo(82), true, QStringLiteral("demo-4"));
    m_store.recordIncomingMessage(grpKey, QStringLiteral("Weekend Climb"), true,
                                  {QStringLiteral("+46705550142"), QStringLiteral("nora.chen@example.org")},
                                  QStringLiteral("+46705550142"), QStringLiteral("Maja Lind"),
                                  QStringLiteral("Awesome, let's meet at the north wall at 10."), minsAgo(75), true, QStringLiteral("demo-5"));
    m_store.setThreadGroupRoster(grpKey, {QStringLiteral("+46705550142"), QStringLiteral("nora.chen@example.org")}, true);

    QVector<BluetoothDeviceInfo> demoDevices = {
        {QStringLiteral("A4:83:E7:21:9C:04"), QStringLiteral("Alex's iPhone"), QStringLiteral("/org/bluez/hci0/dev_A4_83_E7_21_9C_04"), true, true, true, true, true},
        {QStringLiteral("1C:1D:D3:85:69:84"), QStringLiteral("Magic Keyboard"), QStringLiteral("/org/bluez/hci0/dev_1C_1D_D3_85_69_84"), true, true, true, true, false},
    };
    m_devicesModel.setDevices(demoDevices, m_demoStatus.targetAddress);

    reloadContacts();
    reloadThreads();
    selectThread(majaKey);
    emit statusChanged();
    emit dataChanged();
}

TransportStatus Backend::currentStatus() const {
    if (m_demoMode)
        return m_demoStatus;
    return m_transport ? m_transport->status() : TransportStatus{};
}

QString Backend::statusSummary() const {
    const TransportStatus st = currentStatus();
    if (!st.bluetoothAvailable) return tr("Bluetooth unavailable");
    if (!st.adapterPowered) return tr("Bluetooth off");
    if (!st.obexAvailable) return tr("OBEX missing");
    if (st.targetAddress.isEmpty()) return tr("No iPhone paired");
    if (!st.classicConnected) return st.pairingStale ? tr("iPhone forgot this computer") : tr("Disconnected");
    if (st.mapRefusedBusy) return tr("Messages busy on another computer");
    if (!st.mapConnected) return tr("Connecting to Messages…");
    if (st.ancsConnected) return tr("Connected · %1").arg(st.targetName.isEmpty() ? st.targetAddress : st.targetName);
    return tr("Connected (MAP) · %1").arg(st.targetName.isEmpty() ? st.targetAddress : st.targetName);
}

QString Backend::activeThreadTitle() const {
    return m_activeThread ? withEmojiPresentation(m_activeThread->title) : QString();
}

QString Backend::activeThreadInitials() const {
    const QString t = activeThreadTitle().trimmed();
    if (t.isEmpty())
        return QStringLiteral("?");
    const QStringList parts = t.split(' ', Qt::SkipEmptyParts);
    if (parts.size() >= 2 && parts[0][0].isLetter() && parts[1][0].isLetter())
        return (QString(parts[0][0]) + QString(parts[1][0])).toUpper();
    if (t[0].isLetterOrNumber())
        return t.left(2).toUpper();
    return QStringLiteral("#");
}

QString Backend::activeThreadSubtitle() const {
    if (!m_activeThread)
        return {};
    if (m_activeThread->isGroup) {
        if (!m_activeThread->groupConfirmed)
            return tr("Group chat · Confirm recipients before replying");
        return tr("Group · %1").arg(m_activeThread->replyAddresses.join(", "));
    }
    return m_activeThread->replyAddresses.isEmpty()
               ? QString()
               : tr("Reply to %1").arg(m_activeThread->replyAddresses.first());
}

bool Backend::activeThreadIsGroup() const {
    return m_activeThread && m_activeThread->isGroup;
}

bool Backend::activeThreadGroupConfirmed() const {
    return m_activeThread && m_activeThread->groupConfirmed;
}

bool Backend::activeThreadPinned() const {
    return m_activeThread && m_activeThread->pinned;
}

QString Backend::activeThreadReplyCsv() const {
    return m_activeThread ? m_activeThread->replyAddresses.join(", ") : QString();
}

bool Backend::canSendInActiveThread() const {
    if (!m_activeThread || m_activeThread->replyAddresses.isEmpty())
        return false;
    if (m_activeThread->isGroup && !m_activeThread->groupConfirmed)
        return false;
    return readyToSend();
}

void Backend::setSearchQuery(const QString &q) {
    if (m_searchQuery == q)
        return;
    m_searchQuery = q;
    emit searchQueryChanged();
    reloadThreads();
}

void Backend::setContactSearchQuery(const QString &q) {
    if (m_contactSearchQuery == q)
        return;
    m_contactSearchQuery = q;
    emit contactSearchQueryChanged();
    reloadContacts();
}

void Backend::setDeviceSearchQuery(const QString &q) {
    if (m_deviceSearchQuery == q)
        return;
    m_deviceSearchQuery = q;
    emit deviceSearchQueryChanged();
    reloadDevices();
}

QString Backend::groupChatsState() const {
    const TransportStatus st = currentStatus();
    if (!st.mapConnected)
        return {};
    if (!st.ancsConnected)
        return QStringLiteral("off");
    if (m_notificationsWithoutText)
        return QStringLiteral("noPreviews");
    // A message read on the phone itself gets no notification, so only call it
    // after several in a row.
    if (m_unnotifiedStreak >= 3)
        return QStringLiteral("silenced");
    return QStringLiteral("ok");
}

bool Backend::groupChatsPairedBefore() const {
    return m_demoMode ? false : m_store.meta(QStringLiteral("group_chats_paired")) == QLatin1String("1");
}

QString Backend::computerName() const {
    const QString name = currentStatus().adapterName.trimmed();
    return name.isEmpty() ? QSysInfo::machineHostName() : name;
}

void Backend::setShowAllDevices(bool on) {
    if (m_showAllDevices == on)
        return;
    m_showAllDevices = on;
    emit showAllDevicesChanged();
    reloadDevices();
}

void Backend::reloadDevices() {
    if (m_demoMode || !m_transport)
        return;
    const QString q = m_deviceSearchQuery.trimmed();
    QVector<BluetoothDeviceInfo> all = m_transport->devices();
    if (!m_showAllDevices) {
        // Setup is about finding a phone: hide TVs, monitors and headphones.
        const QString target = targetAddress();
        all.erase(std::remove_if(all.begin(), all.end(), [&](const BluetoothDeviceInfo &d) {
            return !d.isAppleLikely && d.address != target;
        }), all.end());
    }
    if (!q.isEmpty()) {
        QVector<BluetoothDeviceInfo> filtered;
        for (const auto &d : all) {
            if (d.name.contains(q, Qt::CaseInsensitive) || d.address.contains(q, Qt::CaseInsensitive))
                filtered.append(d);
        }
        all = std::move(filtered);
    }
    m_devicesModel.setDevices(std::move(all), targetAddress());
}

void Backend::setNotificationsEnabled(bool enabled) {
    if (m_notificationsEnabled == enabled)
        return;
    m_notificationsEnabled = enabled;
    m_store.setMeta(QStringLiteral("notifications_enabled"), enabled ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

void Backend::setSidebarCollapsed(bool collapsed) {
    if (m_sidebarCollapsed == collapsed)
        return;
    m_sidebarCollapsed = collapsed;
    m_store.setMeta(QStringLiteral("sidebar_collapsed"), collapsed ? QStringLiteral("1") : QStringLiteral("0"));
    emit settingsChanged();
}

void Backend::setSidebarWidth(int width) {
    const int clamped = qBound(210, width, 480);
    if (m_sidebarWidth == clamped)
        return;
    m_sidebarWidth = clamped;
    m_store.setMeta(QStringLiteral("sidebar_width"), QString::number(clamped));
    emit settingsChanged();
}

void Backend::setUiZoom(double zoom) {
    const double snapped = std::round(qBound(0.75, zoom, 1.60) * 100.0) / 100.0;
    if (qFuzzyCompare(m_uiZoom, snapped))
        return;
    m_uiZoom = snapped;
    m_store.setMeta(QStringLiteral("ui_zoom"), QString::number(snapped, 'f', 2));
    emit settingsChanged();
}

void Backend::zoomIn() {
    setUiZoom(std::round((m_uiZoom + 0.10) * 10.0) / 10.0);
}

void Backend::zoomOut() {
    setUiZoom(std::round((m_uiZoom - 0.10) * 10.0) / 10.0);
}

void Backend::resetZoom() {
    setUiZoom(1.0);
}

void Backend::reloadThreads() {
    auto threads = m_store.listThreads(m_searchQuery);
    if (m_searchQuery.trimmed().isEmpty()) {
        int unread = 0;
        for (const auto &t : threads)
            unread += t.unreadCount;
        m_totalUnread = unread;
    } else {
        m_totalUnread = m_store.totalUnreadCount();
    }
    m_threadsModel.setThreads(std::move(threads));
    if (!m_activeThreadKey.isEmpty())
        m_activeThread = m_store.getThread(m_activeThreadKey);
    emit dataChanged();
    emit activeThreadChanged();
}

void Backend::reloadActiveMessages() {
    if (m_activeThreadKey.isEmpty()) {
        m_messagesModel.setMessages({}, false);
        return;
    }
    m_activeThread = m_store.getThread(m_activeThreadKey);
    const bool isGrp = m_activeThread && m_activeThread->isGroup;
    m_messagesModel.setMessages(m_store.listMessages(m_activeThreadKey), isGrp);
    emit activeThreadChanged();
}

void Backend::reloadContacts() {
    m_contactsLoaded = true;
    m_contactCount = m_store.contactCount();
    m_contactsModel.setContacts(m_store.listContacts(m_contactSearchQuery));
    emit dataChanged();
}

void Backend::ensureContactsLoaded() {
    if (!m_contactsLoaded)
        reloadContacts();
}

void Backend::selectThread(const QString &threadKey) {
    if (threadKey == m_activeThreadKey && m_activeThread.has_value())
        return;
    m_activeThreadKey = threadKey;
    m_activeThread = m_store.getThread(threadKey);
    const bool needRead = m_windowFocused && m_activeThread && m_activeThread->unreadCount > 0;
    if (needRead) {
        const QStringList handles = m_store.markThreadRead(threadKey);
        if (!m_demoMode && m_transport) {
            for (const QString &h : handles)
                m_transport->markMessageRead(h);
        }
        reloadThreads();
    }
    reloadActiveMessages();
}

void Backend::selectNextThread() {
    const auto &list = m_threadsModel.threads();
    if (list.isEmpty())
        return;
    const int idx = m_threadsModel.indexOfKey(m_activeThreadKey);
    const int next = (idx < 0 || idx + 1 >= list.size()) ? 0 : idx + 1;
    selectThread(list[next].threadKey);
}

void Backend::selectPrevThread() {
    const auto &list = m_threadsModel.threads();
    if (list.isEmpty())
        return;
    const int idx = m_threadsModel.indexOfKey(m_activeThreadKey);
    const int prev = (idx <= 0) ? list.size() - 1 : idx - 1;
    selectThread(list[prev].threadKey);
}

void Backend::markActiveRead() {
    markThreadRead(m_activeThreadKey);
}

void Backend::markThreadRead(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    const QStringList handles = m_store.markThreadRead(threadKey);
    if (!m_demoMode && m_transport) {
        for (const QString &h : handles)
            m_transport->markMessageRead(h);
    }
    reloadThreads();
    if (threadKey == m_activeThreadKey)
        reloadActiveMessages();
}

void Backend::togglePinActive() {
    togglePinThread(m_activeThreadKey);
}

void Backend::togglePinThread(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    m_store.toggleThreadPinned(threadKey);
    reloadThreads();
}

QStringList Backend::contactNameChoices(const QString &threadKey) const {
    const auto t = m_store.getThread(threadKey);
    if (!t || t->isGroup || t->replyAddresses.isEmpty())
        return {};
    QStringList names;
    for (const StoredContact &c : m_store.contactCandidatesForAddress(t->replyAddresses.first()))
        if (!c.displayName.isEmpty() && !names.contains(c.displayName))
            names.append(c.displayName);
    return names.size() > 1 ? names : QStringList{};
}

void Backend::chooseContactName(const QString &threadKey, const QString &name) {
    const auto t = m_store.getThread(threadKey);
    if (!t || t->isGroup || t->replyAddresses.isEmpty())
        return;
    const QString addr = t->replyAddresses.first();
    const bool wasActive = threadKey == m_activeThreadKey;
    m_store.setPreferredContactName(addr, name);
    m_store.reconcileDirectThreads();
    reloadThreads();
    if (wasActive)
        selectThread(m_store.resolveDirectThreadKey(addr));
}

void Backend::renameThread(const QString &threadKey, const QString &name) {
    if (threadKey.isEmpty())
        return;
    const auto t = m_store.getThread(threadKey);
    // Typing the phone's name again just goes back to following the phone.
    const QString clean = name.simplified();
    m_store.setThreadCustomName(threadKey, t && clean == t->phoneTitle ? QString() : clean);
    reloadThreads();
    if (threadKey == m_activeThreadKey) {
        m_activeThread = m_store.getThread(threadKey);
        emit activeThreadChanged();
    }
}

QString Backend::phoneNameForThread(const QString &threadKey) const {
    const auto t = m_store.getThread(threadKey);
    return t ? t->phoneTitle : QString();
}

bool Backend::threadHasCustomName(const QString &threadKey) const {
    const auto t = m_store.getThread(threadKey);
    return t && t->customTitle;
}

void Backend::deleteActiveThread() {
    deleteThread(m_activeThreadKey);
}

void Backend::deleteThread(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    m_drafts.remove(threadKey);
    m_store.deleteThread(threadKey);
    if (threadKey == m_activeThreadKey) {
        m_activeThreadKey.clear();
        m_activeThread.reset();
    }
    reloadThreads();
    if (m_activeThreadKey.isEmpty()) {
        if (!m_threadsModel.threads().isEmpty())
            selectThread(m_threadsModel.threads().first().threadKey);
        else
            reloadActiveMessages();
    }
}

bool Backend::retryMessage(qint64 messageId, const QString &body) {
    if (messageId <= 0 || body.trimmed().isEmpty() || !m_activeThread || !canSendInActiveThread())
        return false;
    m_store.updateMessageStatus(messageId, m_demoMode ? QStringLiteral("sent") : QStringLiteral("sending"));
    reloadActiveMessages();
    if (!m_demoMode && m_transport) {
        const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
        m_pendingSends.insert(reqId, messageId);
        m_transport->sendMessage(reqId, m_activeThread->replyAddresses, body.trimmed());
    }
    return true;
}

void Backend::copyMessageParts(const QVariantList &rows, const QStringList &parts) {
    QVector<StoredMessage> msgs;
    for (int i = 0; i < rows.size() && i < parts.size(); ++i) {
        StoredMessage m = m_messagesModel.messageAtRow(rows[i].toInt());
        if (m.id == 0 && m.body.isEmpty())
            continue;
        m.body = parts[i];
        msgs.append(m);
    }
    if (msgs.isEmpty())
        return;
    const QString direct = m_activeThread ? m_activeThread->title : QString();
    const ClipboardTranscript t = formatTranscript(msgs, m_messagesModel.isGroup(), direct, tr("Me"));
    auto *data = new QMimeData;
    data->setText(t.plain);
    data->setHtml(t.html);
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setMimeData(data);
        setNotice(tr("Copied %n message(s)", nullptr, int(msgs.size())), 2200);
    } else {
        delete data;
    }
}

void Backend::copyText(const QString &text) {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(text);
        setNotice(tr("Copied to clipboard"), 2200);
    }
}

QString Backend::draftForThread(const QString &threadKey) const {
    return m_drafts.value(threadKey);
}

void Backend::setDraftForThread(const QString &threadKey, const QString &text) {
    if (threadKey.isEmpty())
        return;
    if (text.isEmpty())
        m_drafts.remove(threadKey);
    else
        m_drafts.insert(threadKey, text);
}

QString Backend::startConversation(const QString &address, const QString &displayName) {
    if (address.contains(',')) {
        QStringList recipients;
        for (const QString &part : address.split(',', Qt::SkipEmptyParts)) {
            const QString clean = part.trimmed();
            if (!isValidRecipient(clean)) {
                setNotice(tr("Invalid group recipient: %1").arg(clean));
                return {};
            }
            const QString norm = normalizeAddress(clean);
            if (!recipients.contains(norm))
                recipients.append(norm);
        }
        if (recipients.size() < 2) {
            setNotice(tr("A group chat needs at least two recipients."));
            return {};
        }
        QString key;
        if (!m_store.ensureGroupThread(displayName, recipients, &key)) {
            setNotice(tr("Could not create conversation."));
            return {};
        }
        reloadThreads();
        selectThread(key);
        return key;
    }

    if (!isValidRecipient(address)) {
        setNotice(tr("Enter a valid phone number or Apple ID email."));
        return {};
    }
    QString key;
    if (!m_store.ensureDirectThread(address, displayName, &key)) {
        setNotice(tr("Could not create conversation."));
        return {};
    }
    reloadThreads();
    selectThread(key);
    return key;
}

bool Backend::confirmGroupRoster(const QString &recipientsCsv) {
    if (!m_activeThread || !m_activeThread->isGroup)
        return false;
    QStringList parsed;
    for (const QString &part : recipientsCsv.split(',', Qt::SkipEmptyParts)) {
        const QString clean = part.trimmed();
        if (!isValidRecipient(clean)) {
            setNotice(tr("Invalid group recipient: %1").arg(clean));
            return false;
        }
        const QString norm = normalizeAddress(clean);
        if (!parsed.contains(norm))
            parsed.append(norm);
    }
    if (parsed.size() < 2) {
        setNotice(tr("A group chat needs at least two recipients."));
        return false;
    }
    m_store.setThreadGroupRoster(m_activeThreadKey, parsed, true);
    reloadThreads();
    reloadActiveMessages();
    setNotice(tr("Group reply roster confirmed (%1 recipients).").arg(parsed.size()));
    return true;
}

void Backend::sendTextToThread(const QString &threadKey,
                               const QString &title,
                               bool isGroup,
                               const QStringList &recipients,
                               const QString &body,
                               SendCallback callback) {
    const QString text = body.trimmed();
    if (text.isEmpty() || recipients.isEmpty()) {
        if (callback)
            callback(QStringLiteral("failed"), QStringLiteral("Empty message or recipients."), -1);
        return;
    }
    if (!readyToSend()) {
        if (callback)
            callback(QStringLiteral("failed"),
                     diagnostic().isEmpty() ? tr("iPhone Messages (MAP) is not connected.") : diagnostic(), -1);
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString initialStatus = m_demoMode ? QStringLiteral("sent") : QStringLiteral("sending");
    const qint64 msgId = m_store.recordOutgoingMessage(
        threadKey, title, isGroup, recipients, text, now, initialStatus);
    reloadThreads();
    if (threadKey == m_activeThreadKey)
        reloadActiveMessages();

    if (m_demoMode || !m_transport) {
        if (callback)
            callback(QStringLiteral("sent"), {}, msgId);
        return;
    }

    const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
    m_pendingSends.insert(reqId, msgId);
    if (callback)
        m_sendCallbacks.insert(reqId, std::move(callback));
    m_transport->sendMessage(reqId, recipients, text);
}

bool Backend::sendText(const QString &body) {
    const QString text = body.trimmed();
    if (text.isEmpty())
        return false;
    if (!m_activeThread) {
        setNotice(tr("Select or start a conversation first."));
        return false;
    }
    if (m_activeThread->isGroup && !m_activeThread->groupConfirmed) {
        setNotice(tr("Confirm the group recipients before sending a reply."));
        return false;
    }
    if (m_activeThread->replyAddresses.isEmpty()) {
        setNotice(tr("This conversation has no reply address."));
        return false;
    }
    if (!readyToSend()) {
        setNotice(diagnostic().isEmpty() ? tr("iPhone Messages (MAP) is not connected.") : diagnostic());
        return false;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString initialStatus = m_demoMode ? QStringLiteral("sent") : QStringLiteral("sending");
    const qint64 msgId = m_store.recordOutgoingMessage(
        m_activeThread->threadKey, m_activeThread->title, m_activeThread->isGroup,
        m_activeThread->replyAddresses, text, now, initialStatus);
    if (msgId <= 0)
        return false;

    reloadThreads();
    reloadActiveMessages();

    if (!m_demoMode && m_transport) {
        const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
        m_pendingSends.insert(reqId, msgId);
        m_transport->sendMessage(reqId, m_activeThread->replyAddresses, text);
    }
    return true;
}

void Backend::chooseDevice(const QString &address, const QString &name) {
    const QString cleanAddr = address.trimmed().toUpper();
    if (cleanAddr.isEmpty())
        return;
    m_demoMode = false;
    if (cleanAddr != m_store.meta(QStringLiteral("target_address")))
        m_store.setMeta(QStringLiteral("group_chats_paired"), {});   // a different phone starts over
    m_store.setMeta(QStringLiteral("target_address"), cleanAddr);
    m_store.setMeta(QStringLiteral("target_name"), name.trimmed());
    if (m_transport) {
        m_transport->setScanning(false);
        m_transport->connectDevice(cleanAddr);
        m_transport->setTargetDevice(cleanAddr, name.trimmed());
        reloadDevices();
    }
    emit statusChanged();
}

void Backend::confirmPairing(bool accept) {
    if (m_transport)
        m_transport->respondToPairing(accept);
}

void Backend::forgetDevice() {
    m_store.setMeta(QStringLiteral("group_chats_paired"), {});
    m_store.setMeta(QStringLiteral("target_address"), {});
    m_store.setMeta(QStringLiteral("target_name"), {});
    if (m_transport) {
        m_transport->clearTargetDevice();
        m_devicesModel.setDevices(m_transport->devices(), {});
    }
    emit statusChanged();
}

void Backend::refreshDevices() {
    if (m_transport)
        m_transport->refreshDevices();
}

void Backend::toggleScanning() {
    if (m_transport)
        m_transport->setScanning(!scanning());
}

void Backend::syncContacts() {
    if (m_transport && !m_demoMode) {
        m_contactsSyncStatus = tr("Syncing contacts from iPhone…");
        emit contactsSyncStatusChanged();
        m_transport->syncContacts();
    }
}

QVariantList Backend::systemChecks() const {
    QVariantList out;
    if (m_demoMode)
        return out;
    for (const auto &c : platform::runSystemChecks())
        out.append(QVariantMap{{"id", c.id}, {"title", c.title}, {"ok", c.ok}, {"warning", c.warning},
                               {"detail", c.detail}, {"fix", c.fix}});
    return out;
}

void Backend::syncInbox() {
    if (m_transport && !m_demoMode)
        m_transport->syncInbox();
}

void Backend::setWindowFocused(bool focused) {
    const bool becameFocused = focused && !m_windowFocused;
    m_windowFocused = focused;
    if (focused && m_activeThread && m_activeThread->unreadCount > 0)
        markActiveRead();
    if (becameFocused && !m_demoMode && m_transport)
        m_transport->nudgeReconnect();
}

void Backend::setNotice(const QString &text, int clearAfterMs) {
    m_noticeText = text;
    emit noticeChanged();
    if (clearAfterMs > 0)
        m_noticeTimer.start(clearAfterMs);
    else
        m_noticeTimer.stop();
}

void Backend::dismissNotice() {
    if (m_noticeText.isEmpty())
        return;
    m_noticeTimer.stop();
    m_noticeText.clear();
    emit noticeChanged();
}

QString Backend::avatarUrl(const QString &key) const {
    if (key.isEmpty())
        return {};
    const int ver = m_avatarVersions.value(key, 1);
    // Avoid chained .arg().arg(): percent-encoded '+' (%2B) contains "%2".
    return QStringLiteral("image://avatar/") +
           QString::fromLatin1(QUrl::toPercentEncoding(key)) +
           QStringLiteral("?v=") +
           QString::number(ver);
}

bool Backend::hasCustomAvatar(const QString &key) const {
    return m_avatars.hasCustomAvatar(key);
}

bool Backend::hasCustomAvatarOverride(const QString &key) const {
    return m_avatars.hasCustomOverride(key);
}

void Backend::pickAvatarForThread(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    m_filePicker.pickImage(threadKey, tr("Choose profile picture"));
}

void Backend::randomizeAvatarForThread(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    if (m_avatars.randomizeSmokeAvatar(threadKey)) {
        m_avatarVersions[threadKey] = m_avatarVersions.value(threadKey, 1) + 1;
        ++m_avatarVersion;
        emit avatarsChanged();
    }
}

bool Backend::saveCroppedAvatar(const QString &threadKey,
                                const QString &sourcePath,
                                double normX,
                                double normY,
                                double normW,
                                double normH) {
    QString err;
    if (m_avatars.setCustomAvatar(threadKey, sourcePath, &err, QRectF(normX, normY, normW, normH))) {
        m_avatarVersions[threadKey] = m_avatarVersions.value(threadKey, 1) + 1;
        ++m_avatarVersion;
        emit avatarsChanged();
        setNotice(tr("Updated profile picture"), 2500);
        return true;
    }
    setNotice(err.isEmpty() ? tr("Could not set profile picture.") : err);
    return false;
}

void Backend::resetAvatarForThread(const QString &threadKey) {
    if (threadKey.isEmpty())
        return;
    if (m_avatars.clearCustomAvatar(threadKey)) {
        m_avatarVersions[threadKey] = m_avatarVersions.value(threadKey, 1) + 1;
        ++m_avatarVersion;
        emit avatarsChanged();
        setNotice(tr("Reset to generated avatar"), 2200);
    }
}

void Backend::onAncsNotification(const AncsNotification &notif) {
    m_correlator.recordNotification(notif);
    if (notif.appId == QLatin1String("com.apple.MobileSMS")) {
        // "Show Previews: Never" sends notifications with no text, which can't be
        // matched to messages.
        const bool withoutText = notif.message.trimmed().isEmpty();
        if (withoutText != m_notificationsWithoutText) {
            m_notificationsWithoutText = withoutText;
            emit groupChatsStateChanged();
        }
    }
}

void Backend::onIncomingMessage(const IncomingMessage &msg) {
    processIncomingMessage(msg, true);
}

void Backend::processIncomingMessage(const IncomingMessage &msg, bool mayWaitForNotification) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    QString senderAddr = normalizeAddress(msg.senderAddress);
    // A tapback text reveals which of several same-number contacts the iPhone shows.
    if (m_store.learnContactNameFromReaction(senderAddr, msg.body)) {
        const bool wasActive = !m_activeThreadKey.isEmpty() &&
                               m_activeThreadKey == m_store.resolveDirectThreadKey(senderAddr);
        m_store.reconcileDirectThreads();
        reloadThreads();
        if (wasActive)
            selectThread(m_store.resolveDirectThreadKey(senderAddr));
    }
    QString senderName = msg.senderName;
    if (const auto contact = m_store.findContactForAddress(senderAddr))
        senderName = contact->displayName;

    QString threadKey;
    QString threadTitle;
    bool isGroup = false;
    QStringList replyAddresses;

    const bool liveWithNotifications = !msg.fromBackfill && ancsConnected();
    const GroupMatch grp = msg.fromBackfill ? GroupMatch{} : m_correlator.matchIncoming(msg.body, nowMs);
    if (liveWithNotifications && !grp.notificationSeen && mayWaitForNotification) {
        // The iPhone's notification (the only place it says which group a message is
        // in) can arrive just after the message itself. Give it a moment rather than
        // filing a group message under the sender.
        QTimer::singleShot(2500, this, [this, msg] { processIncomingMessage(msg, false); });
        return;
    }
    if (liveWithNotifications) {
        const int streak = grp.notificationSeen ? 0 : m_unnotifiedStreak + 1;
        if (streak != m_unnotifiedStreak) {
            const QString before = groupChatsState();
            m_unnotifiedStreak = streak;
            if (groupChatsState() != before)
                emit groupChatsStateChanged();
        }
    }
    if (grp.matched) {
        isGroup = true;
        threadKey = grp.groupKey;
        threadTitle = grp.displayTitle;
        if (!senderAddr.isEmpty())
            replyAddresses.append(senderAddr);
        // Resolve unambiguous participant names for unnamed groups into the draft roster.
        for (const QString &name : grp.participantNames) {
            const QString resolved = m_store.resolveSingleAddressForName(name);
            if (!resolved.isEmpty() && !replyAddresses.contains(resolved))
                replyAddresses.append(resolved);
        }
    } else {
        threadKey = m_store.resolveDirectThreadKey(senderAddr, &threadTitle);
        if (!senderName.isEmpty() && threadTitle == senderAddr)
            threadTitle = senderName;
        if (!senderAddr.isEmpty())
            replyAddresses.append(senderAddr);
    }

    const bool autoRead = msg.read || (m_windowFocused && threadKey == m_activeThreadKey && !msg.fromBackfill);
    bool inserted = false;
    m_store.recordIncomingMessage(threadKey, threadTitle, isGroup, replyAddresses,
                                  senderAddr, senderName, msg.body, msg.timestampMs,
                                  autoRead, msg.mapHandle, &inserted);
    if (!inserted) {
        // Already stored, maybe from a cut-off preview: keep the full text.
        if (m_store.completeTruncatedBody(msg.mapHandle, msg.body)) {
            reloadThreads();
            reloadActiveMessages();
        }
        return;
    }

    if (msg.fromBackfill) {
        if (m_activeThreadKey.isEmpty() || threadKey == m_activeThreadKey)
            m_backfillReloadActive = true;
        if (!m_backfillReloadTimer.isActive())
            m_backfillReloadTimer.start();
    } else {
        reloadThreads();
        if (m_activeThreadKey.isEmpty())
            selectThread(threadKey);
        else if (threadKey == m_activeThreadKey)
            reloadActiveMessages();
    }

    if (autoRead && !msg.read && !msg.mapHandle.isEmpty() && m_transport && !m_demoMode) {
        // Delay MAP read acknowledgement slightly so ANCS metadata settles first.
        const QString handle = msg.mapHandle;
        QTimer::singleShot(1500, this, [this, handle] {
            if (m_transport)
                m_transport->markMessageRead(handle);
        });
    }

    const bool isRecent = (msg.timestampMs <= 0) || (nowMs - msg.timestampMs <= 120000);
    if (!msg.fromBackfill && !msg.read && isRecent && m_notificationsEnabled &&
        (!m_windowFocused || threadKey != m_activeThreadKey)) {
        if (m_transport) {
            // Use the name the user gave the conversation, if any.
            if (const auto stored = m_store.getThread(threadKey); stored && !stored->title.isEmpty())
                threadTitle = stored->title;
            const QStringList parts = threadTitle.trimmed().split(' ', Qt::SkipEmptyParts);
            QString initials = QStringLiteral("#");
            if (parts.size() >= 2 && parts[0][0].isLetter() && parts[1][0].isLetter())
                initials = (QString(parts[0][0]) + QString(parts[1][0])).toUpper();
            else if (!threadTitle.trimmed().isEmpty() && threadTitle.trimmed()[0].isLetterOrNumber())
                initials = threadTitle.trimmed().left(2).toUpper();
            const QString iconPath = m_avatars.notificationIconPath(threadKey, initials);
            m_transport->showDesktopNotification(threadTitle, msg.body, threadKey, iconPath);
        }
    }
}

void Backend::onMessageReadExternally(const QString &mapHandle) {
    if (m_store.markMapHandleRead(mapHandle)) {
        reloadThreads();
        reloadActiveMessages();
    }
}

void Backend::onContactsSynced(const QVector<ContactRecord> &contacts) {
    if (!contacts.isEmpty()) {
        m_store.replaceContacts(contacts);
        m_contactCount = m_store.contactCount();
        if (m_contactsLoaded)
            reloadContacts();
        reloadThreads();
        m_contactsSyncStatus = tr("Synced %n contacts from iPhone", "", contacts.size());
    } else if (m_contactCount == 0) {
        m_contactsSyncStatus = tr("No contacts returned — check Sync Contacts on your iPhone.");
    } else {
        m_contactsSyncStatus = tr("%n contacts synced", "", m_contactCount);
    }
    emit contactsSyncStatusChanged();
}

void Backend::onSendFinished(const QString &requestId, const QString &outcome, const QString &error) {
    const qint64 msgId = m_pendingSends.take(requestId);
    const auto cb = m_sendCallbacks.take(requestId);
    if (msgId > 0) {
        m_store.updateMessageStatus(msgId, outcome);
        reloadActiveMessages();
    }
    if (cb)
        cb(outcome, error, msgId);
    if (outcome == "uncertain")
        setNotice(error.isEmpty() ? tr("Delivery uncertain — check Messages on your iPhone before retrying.") : error, 10000);
    else if (outcome == "failed")
        setNotice(error.isEmpty() ? tr("Message failed to send.") : error, 8000);
}

QString Backend::formatTimestamp(qint64 epochMs) const {
    if (epochMs <= 0)
        return {};
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs);
    const QLocale loc;
    if (dt.date() == QDate::currentDate())
        return loc.toString(dt.time(), QLocale::ShortFormat);
    return loc.toString(dt, QLocale::ShortFormat);
}

QString Backend::formatThreadTime(qint64 epochMs) const {
    if (epochMs <= 0)
        return {};
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs);
    const QLocale loc;
    const QDate today = QDate::currentDate();
    if (dt.date() == today)
        return loc.toString(dt.time(), QLocale::ShortFormat);
    if (dt.date().daysTo(today) < 7)
        return loc.dayName(dt.date().dayOfWeek(), QLocale::ShortFormat);
    return loc.toString(dt.date(), QLocale::ShortFormat);
}

QVariantList Backend::textEffects(const QString &sample) const {
    QVariantList out;
    for (const auto &e : textfx::effects())
        out.append(QVariantMap{{QStringLiteral("id"), e.id},
                               {QStringLiteral("name"), tr(e.name.toUtf8().constData())},
                               {QStringLiteral("preview"), textfx::apply(e.id, sample)}});
    return out;
}

QString Backend::applyTextEffect(const QString &id, const QString &text) const {
    return textfx::apply(id, text);
}

QVariantList Backend::bannerStyles() const {
    QVariantList out;
    for (const auto &b : textfx::bannerStyles())
        out.append(QVariantMap{{QStringLiteral("id"), b.id},
                               {QStringLiteral("name"), tr(b.name.toUtf8().constData())},
                               {QStringLiteral("swatch"), b.swatch}});
    return out;
}

QString Backend::makeBanner(const QString &text, const QString &style) const {
    return textfx::banner(text, style);
}

QString Backend::lastIncomingText() const {
    for (int row = 0; row < m_messagesModel.rowCount() && row < 40; ++row) {
        const StoredMessage m = m_messagesModel.messageAtRow(row);
        if (m.direction == QLatin1String("in") && !m.body.trimmed().isEmpty())
            return m.body.size() > 160 ? m.body.left(157) + QStringLiteral("…") : m.body;
    }
    return {};
}

QString Backend::linkify(const QString &text, const QString &color) const {
    QString hex = color;
    hex.remove(QLatin1Char('#'));
    return linkifyMessage(text, QLatin1Char('#') + hex, QStringLiteral("image://icon/link/") + hex);
}

} // namespace blue
