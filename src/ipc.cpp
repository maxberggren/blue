#include "ipc.h"

#include <QCoreApplication>
#include "platform.h"
#include "backend.h"
#include "protocol.h"
#include "transport.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

namespace blue {

ResolvedTarget resolveTarget(const Store &store, const QString &rawTarget, bool allowNewContact) {
    ResolvedTarget res;
    const QString target = rawTarget.trimmed();
    if (target.isEmpty()) {
        res.error = QStringLiteral("Missing conversation target.");
        return res;
    }

    // 1. Exact threadKey match.
    if (const auto t = store.getThread(target)) {
        res.threadKey = t->threadKey;
        res.title = t->title;
        res.recipients = t->replyAddresses;
        res.isGroup = t->isGroup;
        return res;
    }

    // 2. Phone number or email address.
    const bool looksLikeAddr = target.contains('@') ||
                               (target.size() >= 6 &&
                                (target[0] == '+' || target[0].isDigit()) &&
                                !normalizeAddress(target).isEmpty());
    if (looksLikeAddr) {
        const QString norm = normalizeAddress(target);
        QString title;
        const QString key = store.resolveDirectThreadKey(norm, &title);
        if (const auto t = store.getThread(key)) {
            res.threadKey = t->threadKey;
            res.title = t->title;
            res.recipients = t->replyAddresses.isEmpty() ? QStringList{norm} : t->replyAddresses;
            res.isGroup = t->isGroup;
            return res;
        }
        if (allowNewContact) {
            res.threadKey = key;
            res.title = title.isEmpty() ? norm : title;
            res.recipients = {norm};
            res.isNewDirect = true;
            return res;
        }
        res.error = QStringLiteral("No existing conversation for '%1'.").arg(target);
        return res;
    }

    // 3. Match against existing thread titles (exact case-insensitive first, then substring).
    const auto threads = store.listThreads();
    QVector<StoredThread> exactThreads;
    QVector<StoredThread> partialThreads;
    for (const auto &t : threads) {
        if (t.title.compare(target, Qt::CaseInsensitive) == 0)
            exactThreads.append(t);
        else if (t.title.contains(target, Qt::CaseInsensitive))
            partialThreads.append(t);
    }
    const auto &threadMatches = !exactThreads.isEmpty() ? exactThreads : partialThreads;
    if (threadMatches.size() == 1) {
        const auto &t = threadMatches.first();
        res.threadKey = t.threadKey;
        res.title = t.title;
        res.recipients = t.replyAddresses;
        res.isGroup = t.isGroup;
        return res;
    }
    if (threadMatches.size() > 1) {
        res.error = QStringLiteral("Ambiguous conversation '%1'. Be more specific or use a thread key:").arg(target);
        for (const auto &t : threadMatches)
            res.ambiguousCandidates.append(QStringLiteral("%1 (%2)").arg(t.title, t.threadKey));
        return res;
    }

    // 4. Fall back to synced contacts if creating a new conversation is allowed.
    if (allowNewContact) {
        const auto contacts = store.listContacts(target);
        QVector<StoredContact> exactContacts;
        QVector<StoredContact> partialContacts;
        for (const auto &c : contacts) {
            if (c.endpoints.isEmpty())
                continue;
            if (c.displayName.compare(target, Qt::CaseInsensitive) == 0)
                exactContacts.append(c);
            else if (c.displayName.contains(target, Qt::CaseInsensitive))
                partialContacts.append(c);
        }
        const auto &contactMatches = !exactContacts.isEmpty() ? exactContacts : partialContacts;
        if (contactMatches.size() == 1) {
            const auto &c = contactMatches.first();
            QString addr;
            for (const auto &ep : c.endpoints) {
                if (ep.kind == QStringLiteral("phone")) {
                    addr = ep.normalized;
                    break;
                }
            }
            if (addr.isEmpty())
                addr = c.endpoints.first().normalized;
            QString title;
            res.threadKey = store.resolveDirectThreadKey(addr, &title);
            res.title = title.isEmpty() ? c.displayName : title;
            res.recipients = {addr};
            res.isNewDirect = true;
            return res;
        }
        if (contactMatches.size() > 1) {
            res.error = QStringLiteral("Ambiguous contact '%1'. Be more specific or use a phone number:").arg(target);
            for (const auto &c : contactMatches) {
                const QString ep = c.endpoints.isEmpty() ? QString() : c.endpoints.first().rawAddress;
                res.ambiguousCandidates.append(QStringLiteral("%1 (%2)").arg(c.displayName, ep));
            }
            return res;
        }
    }

    res.error = QStringLiteral("Could not find conversation or contact matching '%1'.").arg(target);
    return res;
}

QString defaultIpcSocketPath() {
    // Each `flatpak run` gets its own private $XDG_RUNTIME_DIR; the per-app
    // directory is the one place every instance (GUI, CLI, MCP) shares.
    if (platform::inFlatpak())
        return platform::sharedRuntimeDir() + QStringLiteral("/ipc.sock");
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty())
        return runtime + QStringLiteral("/blue-ipc.sock");
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString base = cache.isEmpty() ? (QDir::homePath() + "/.cache/blue") : cache;
    QDir().mkpath(base);
    return base + QStringLiteral("/ipc.sock");
}

std::optional<QJsonObject> ipcRequest(const QJsonObject &request, int timeoutMs, const QString &socketPath,
                                      bool *reachedGui) {
    if (reachedGui)
        *reachedGui = false;
    const QString path = socketPath.isEmpty() ? defaultIpcSocketPath() : socketPath;
    QLocalSocket sock;
    sock.connectToServer(path);
    if (!sock.waitForConnected(150))
        return std::nullopt;

    QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    payload.append('\n');
    sock.write(payload);
    if (!sock.waitForBytesWritten(2000))
        return std::nullopt;
    if (reachedGui)
        *reachedGui = true;

    QByteArray buf;
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + qMax(1000, timeoutMs);
    while (!buf.contains('\n')) {
        const qint64 remaining = deadline - QDateTime::currentMSecsSinceEpoch();
        if (remaining <= 0)
            break;
        if (!sock.waitForReadyRead(int(qMin<qint64>(remaining, 1000)))) {
            if (sock.state() != QLocalSocket::ConnectedState)
                break;
            continue;
        }
        buf.append(sock.readAll());
    }
    const int nl = buf.indexOf('\n');
    const QByteArray line = nl >= 0 ? buf.left(nl) : buf.trimmed();
    if (line.isEmpty())
        return std::nullopt;
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject())
        return std::nullopt;
    return doc.object();
}

IpcServer::IpcServer(Backend *backend, QObject *parent)
    : QObject(parent), m_backend(backend) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &IpcServer::onNewConnection);
}

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start(const QString &socketPath) {
    stop();
    m_socketPath = socketPath.isEmpty() ? defaultIpcSocketPath() : socketPath;

    // If another live instance already owns the socket, don't clobber it.
    QLocalSocket probe;
    probe.connectToServer(m_socketPath);
    if (probe.waitForConnected(100)) {
        probe.disconnectFromServer();
        return false;
    }
    QLocalServer::removeServer(m_socketPath);
    if (!m_server.listen(m_socketPath))
        return false;
    QFile::setPermissions(m_socketPath, QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

void IpcServer::stop() {
    if (m_server.isListening())
        m_server.close();
    if (!m_socketPath.isEmpty()) {
        QLocalServer::removeServer(m_socketPath);
        m_socketPath.clear();
    }
}

void IpcServer::sendReply(QLocalSocket *sock, const QJsonObject &reply) {
    if (!sock || sock->state() != QLocalSocket::ConnectedState)
        return;
    QByteArray out = QJsonDocument(reply).toJson(QJsonDocument::Compact);
    out.append('\n');
    sock->write(out);
    sock->flush();
}

void IpcServer::onNewConnection() {
    while (QLocalSocket *sock = m_server.nextPendingConnection()) {
        auto *buf = new QByteArray();
        connect(sock, &QLocalSocket::disconnected, sock, [sock, buf] {
            delete buf;
            sock->deleteLater();
        });
        connect(sock, &QLocalSocket::readyRead, this, [this, sock, buf] {
            buf->append(sock->readAll());
            int nl = buf->indexOf('\n');
            while (nl >= 0) {
                const QByteArray line = buf->left(nl).trimmed();
                buf->remove(0, nl + 1);
                if (!line.isEmpty()) {
                    const QJsonDocument doc = QJsonDocument::fromJson(line);
                    if (doc.isObject())
                        handleRequest(sock, doc.object());
                    else
                        sendReply(sock, {{"ok", false}, {"error", "Invalid JSON"}});
                }
                nl = buf->indexOf('\n');
            }
        });
    }
}

void IpcServer::handleRequest(QLocalSocket *sock, const QJsonObject &req) {
    if (!m_backend) {
        sendReply(sock, {{"ok", false}, {"error", "Backend unavailable"}});
        return;
    }

    const QString op = req.value(QStringLiteral("op")).toString();

    if (op == QStringLiteral("activate")) {
        emit activateRequested(req.value(QStringLiteral("activationToken")).toString());
        sendReply(sock, {{"ok", true}, {"pid", qint64(QCoreApplication::applicationPid())}});
        return;
    }

    if (op == QStringLiteral("status")) {
        QJsonObject o;
        o["ok"] = true;
        o["bluetoothAvailable"] = m_backend->bluetoothAvailable();
        o["adapterPowered"] = m_backend->adapterPowered();
        o["obexAvailable"] = m_backend->obexAvailable();
        o["classicConnected"] = m_backend->classicConnected();
        o["mapConnected"] = m_backend->mapConnected();
        o["pbapConnected"] = m_backend->pbapConnected();
        o["ancsConnected"] = m_backend->ancsConnected();
        o["groupChatsState"] = m_backend->groupChatsState();
        o["targetAddress"] = m_backend->targetAddress();
        o["targetName"] = m_backend->targetName();
        o["statusSummary"] = m_backend->statusSummary();
        o["diagnostic"] = m_backend->diagnostic();
        o["unreadCount"] = m_backend->totalUnread();
        o["contactCount"] = m_backend->contactCount();
        o["threadCount"] = m_backend->store().listThreads().size();
        o["viaGui"] = true;
        sendReply(sock, o);
        return;
    }

    if (op == QStringLiteral("sync")) {
        if (req.value(QStringLiteral("inbox")).toBool(true))
            m_backend->syncInbox();
        if (req.value(QStringLiteral("contacts")).toBool(false))
            m_backend->syncContacts();
        QJsonObject o;
        o["ok"] = true;
        o["mapConnected"] = m_backend->mapConnected();
        o["pbapConnected"] = m_backend->pbapConnected();
        o["statusSummary"] = m_backend->statusSummary();
        o["contacts"] = m_backend->contactCount();
        o["unread"] = m_backend->totalUnread();
        o["viaGui"] = true;
        sendReply(sock, o);
        return;
    }

    if (op == QStringLiteral("read")) {
        const QString rawTarget = req.value(QStringLiteral("target")).toString();
        const ResolvedTarget target = resolveTarget(m_backend->store(), rawTarget, false);
        if (!target.error.isEmpty()) {
            QJsonObject err{{"ok", false}, {"error", target.error}};
            if (!target.ambiguousCandidates.isEmpty())
                err["candidates"] = QJsonArray::fromStringList(target.ambiguousCandidates);
            sendReply(sock, err);
            return;
        }
        m_backend->markThreadRead(target.threadKey);
        sendReply(sock, {{"ok", true}, {"threadKey", target.threadKey}, {"title", target.title}});
        return;
    }

    if (op == QStringLiteral("draft")) {
        const QString rawTarget = req.value(QStringLiteral("target")).toString();
        const QString body = req.value(QStringLiteral("body")).toString().trimmed();
        const ResolvedTarget target = resolveTarget(m_backend->store(), rawTarget, true);
        if (!target.error.isEmpty()) {
            QJsonObject err{{"ok", false}, {"error", target.error}};
            if (!target.ambiguousCandidates.isEmpty())
                err["candidates"] = QJsonArray::fromStringList(target.ambiguousCandidates);
            sendReply(sock, err);
            return;
        }
        QString key = target.threadKey;
        if (target.isNewDirect && !target.recipients.isEmpty())
            key = m_backend->startConversation(target.recipients.first(), target.title);
        else
            m_backend->selectThread(key);
        m_backend->setDraftForThread(key, body);
        emit draftRequested(key, body);
        sendReply(sock, {{"ok", true}, {"threadKey", key}, {"title", target.title}, {"draft", body}});
        return;
    }

    if (op == QStringLiteral("send")) {
        const QString rawTarget = req.value(QStringLiteral("target")).toString();
        const QString body = req.value(QStringLiteral("body")).toString().trimmed();
        if (body.isEmpty()) {
            sendReply(sock, {{"ok", false}, {"status", "failed"}, {"error", "Message body is empty."}});
            return;
        }
        // A briefly reconnecting MAP session is fine: the transport queues the send.
        if (!m_backend->mapConnected() && m_backend->targetAddress().isEmpty()) {
            sendReply(sock, {{"ok", false},
                             {"status", "failed"},
                             {"error", m_backend->diagnostic().isEmpty()
                                           ? QStringLiteral("iPhone Messages (MAP) is not connected.")
                                           : m_backend->diagnostic()}});
            return;
        }
        const ResolvedTarget target = resolveTarget(m_backend->store(), rawTarget, true);
        if (!target.error.isEmpty()) {
            QJsonObject err{{"ok", false}, {"status", "failed"}, {"error", target.error}};
            if (!target.ambiguousCandidates.isEmpty())
                err["candidates"] = QJsonArray::fromStringList(target.ambiguousCandidates);
            sendReply(sock, err);
            return;
        }
        if (target.recipients.isEmpty()) {
            sendReply(sock, {{"ok", false}, {"status", "failed"}, {"error", "Conversation has no reply address."}});
            return;
        }
        QString key = target.threadKey;
        if (target.isNewDirect)
            key = m_backend->startConversation(target.recipients.first(), target.title);

        QPointer<QLocalSocket> weakSock(sock);
        const QString title = target.title;
        const QStringList recips = target.recipients;
        m_backend->sendTextToThread(key, title, target.isGroup, recips, body,
                                    [weakSock, key, title, recips](const QString &outcome, const QString &err, qint64 msgId) {
                                        if (!weakSock)
                                            return;
                                        QJsonObject o;
                                        o["ok"] = (outcome == QStringLiteral("sent"));
                                        o["status"] = outcome;
                                        o["threadKey"] = key;
                                        o["title"] = title;
                                        o["recipients"] = QJsonArray::fromStringList(recips);
                                        o["messageId"] = msgId;
                                        if (!err.isEmpty())
                                            o["error"] = err;
                                        sendReply(weakSock, o);
                                    });
        return;
    }

    sendReply(sock, {{"ok", false}, {"error", QStringLiteral("Unknown op '%1'").arg(op)}});
}

} // namespace blue
