#pragma once

#include "store.h"

#include <QJsonObject>
#include <QString>
#include <optional>

namespace blue {

// Native Model Context Protocol (MCP 2024-11-05) JSON-RPC 2.0 server over stdio.
// Read-only by default (plus safe draft_message); pass allowSend=true (--allow-send)
// to expose blue_send_message.
class McpServer {
public:
    McpServer(const QString &dbPath, bool allowSend = false, const QString &ipcSocketPath = {});

    // Processes a single JSON-RPC 2.0 request/notification. Returns std::nullopt
    // for notifications that require no response.
    std::optional<QJsonObject> handleMessage(const QJsonObject &msg);

    // Runs the newline-delimited JSON-RPC loop on stdin/stdout until EOF.
    int runStdio();

private:
    QJsonObject handleInitialize(const QJsonValue &id);
    QJsonObject handleToolsList(const QJsonValue &id) const;
    QJsonObject handleToolsCall(const QJsonValue &id, const QJsonObject &params);

    QJsonObject toolResultText(const QJsonValue &id, const QString &text, bool isError = false) const;
    QJsonObject toolResultJson(const QJsonValue &id, const QJsonValue &payload, bool isError = false) const;

    QString m_dbPath;
    bool m_allowSend = false;
    QString m_ipcSocketPath;
    Store m_store;
};

} // namespace blue
