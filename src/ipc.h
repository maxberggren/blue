#pragma once

#include "store.h"

#include <QJsonObject>
#include <QLocalServer>
#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace blue {

class Backend;

struct ResolvedTarget {
    QString threadKey;
    QString title;
    QStringList recipients;
    bool isGroup = false;
    bool isNewDirect = false;
    QString error;
    QStringList ambiguousCandidates;
};

// Resolves a user/agent-supplied target (threadKey, phone/email, or contact/thread name).
ResolvedTarget resolveTarget(const Store &store, const QString &rawTarget, bool allowNewContact);

// Owner-only local Unix socket path ($XDG_RUNTIME_DIR/blue-ipc.sock or ~/.cache/blue/ipc.sock).
QString defaultIpcSocketPath();

// Sends a single newline-delimited JSON request to a running Blue GUI instance.
// Returns std::nullopt if no GUI instance is listening on the socket.
// If reachedGui is given it is set to true once the request was delivered, so a
// timeout can be told apart from "no GUI" (and never retried elsewhere).
std::optional<QJsonObject> ipcRequest(const QJsonObject &request,
                                      int timeoutMs = 25000,
                                      const QString &socketPath = {},
                                      bool *reachedGui = nullptr);

// Worst case for a GUI send: MAP reconnect wait (45s) + iPhone accept timeout (30s).
constexpr int kIpcSendTimeoutMs = 90000;

// Runs inside the Blue GUI process so CLI `blue send`/`blue status` and `blue mcp`
// share the GUI's active Bluetooth MAP session without hitting iOS MAP-busy errors.
class IpcServer : public QObject {
    Q_OBJECT

public:
    explicit IpcServer(Backend *backend, QObject *parent = nullptr);
    ~IpcServer() override;

    bool start(const QString &socketPath = {});
    void stop();
    QString socketPath() const { return m_socketPath; }

signals:
    void draftRequested(const QString &threadKey, const QString &body);
    // Another launch of the app asked this window to come to the front.
    // activationToken is the launcher's xdg-activation token, if it had one.
    void activateRequested(const QString &activationToken);

private:
    void onNewConnection();
    void handleRequest(QLocalSocket *sock, const QJsonObject &req);
    static void sendReply(QLocalSocket *sock, const QJsonObject &reply);

    Backend *m_backend = nullptr;
    QLocalServer m_server;
    QString m_socketPath;
};

} // namespace blue
