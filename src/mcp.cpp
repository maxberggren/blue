#include "mcp.h"
#include "blueztransport.h"
#include "ipc.h"
#include "protocol.h"

#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QUuid>
#include <cstdio>
#include <iostream>
#include <string>

namespace blue {

namespace {

QJsonObject makeTool(const QString &name,
                     const QString &description,
                     const QJsonObject &properties,
                     const QStringList &required = {}) {
    QJsonObject schema;
    schema["type"] = QStringLiteral("object");
    schema["properties"] = properties;
    if (!required.isEmpty())
        schema["required"] = QJsonArray::fromStringList(required);
    return {
        {"name", name},
        {"description", description},
        {"inputSchema", schema},
    };
}

QJsonObject propStr(const QString &desc) {
    return {{"type", "string"}, {"description", desc}};
}

QJsonObject propInt(const QString &desc) {
    return {{"type", "integer"}, {"description", desc}};
}

QJsonObject propBool(const QString &desc) {
    return {{"type", "boolean"}, {"description", desc}};
}

QJsonObject rpcError(const QJsonValue &id, int code, const QString &message) {
    return {
        {"jsonrpc", "2.0"},
        {"id", id},
        {"error", QJsonObject{{"code", code}, {"message", message}}},
    };
}

} // namespace

McpServer::McpServer(const QString &dbPath, bool allowSend, const QString &ipcSocketPath)
    : m_dbPath(dbPath), m_allowSend(allowSend), m_ipcSocketPath(ipcSocketPath) {
    m_store.open(m_dbPath);
}

QJsonObject McpServer::toolResultText(const QJsonValue &id, const QString &text, bool isError) const {
    QJsonObject content{{"type", "text"}, {"text", text}};
    QJsonObject result{{"content", QJsonArray{content}}};
    if (isError)
        result["isError"] = true;
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

QJsonObject McpServer::toolResultJson(const QJsonValue &id, const QJsonValue &payload, bool isError) const {
    const QJsonDocument doc = payload.isArray() ? QJsonDocument(payload.toArray())
                                                : QJsonDocument(payload.toObject());
    return toolResultText(id, QString::fromUtf8(doc.toJson(QJsonDocument::Indented)), isError);
}

QJsonObject McpServer::handleInitialize(const QJsonValue &id) {
    QJsonObject result;
    result["protocolVersion"] = QStringLiteral("2024-11-05");
    result["capabilities"] = QJsonObject{
        {"tools", QJsonObject{{"listChanged", false}}},
    };
    result["serverInfo"] = QJsonObject{
        {"name", QStringLiteral("blue-messages")},
        {"version", QStringLiteral("0.2.18")},
    };
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

QJsonObject McpServer::handleToolsList(const QJsonValue &id) const {
    QJsonArray tools;

    tools.append(makeTool(
        QStringLiteral("blue_status"),
        QStringLiteral("Get Bluetooth, OBEX, MAP, PBAP, ANCS connection status, paired iPhone name, and unread/contact counts."),
        {}));

    tools.append(makeTool(
        QStringLiteral("blue_list_threads"),
        QStringLiteral("List local iMessage/SMS/RCS conversations stored by Blue."),
        {
            {"search", propStr(QStringLiteral("Optional case-insensitive filter on conversation title or preview."))},
            {"unread_only", propBool(QStringLiteral("If true, only return conversations with unread messages."))},
            {"limit", propInt(QStringLiteral("Maximum number of conversations to return (default 50)."))},
        }));

    tools.append(makeTool(
        QStringLiteral("blue_read_messages"),
        QStringLiteral("Read recent messages in a conversation. Target may be a threadKey (addr:+46...), phone/email, or contact name."),
        {
            {"target", propStr(QStringLiteral("Thread key, phone number, Apple ID email, or contact/conversation name."))},
            {"limit", propInt(QStringLiteral("Maximum number of recent messages to return (default 30)."))},
        },
        {QStringLiteral("target")}));

    tools.append(makeTool(
        QStringLiteral("blue_search_messages"),
        QStringLiteral("Search message bodies across all local conversations."),
        {
            {"query", propStr(QStringLiteral("Case-insensitive text to search for."))},
            {"limit", propInt(QStringLiteral("Maximum number of matches to return (default 30)."))},
        },
        {QStringLiteral("query")}));

    tools.append(makeTool(
        QStringLiteral("blue_list_contacts"),
        QStringLiteral("List or search contacts synced from the paired iPhone."),
        {
            {"search", propStr(QStringLiteral("Optional filter on contact name, phone number, or email."))},
            {"limit", propInt(QStringLiteral("Maximum number of contacts to return (default 50)."))},
        }));

    tools.append(makeTool(
        QStringLiteral("blue_draft_message"),
        QStringLiteral("Pre-fill a draft message in the open Blue desktop window for the user to review and send manually."),
        {
            {"target", propStr(QStringLiteral("Thread key, phone number, Apple ID email, or contact/conversation name."))},
            {"message", propStr(QStringLiteral("Draft text to place in the composer."))},
        },
        {QStringLiteral("target"), QStringLiteral("message")}));

    if (m_allowSend) {
        tools.append(makeTool(
            QStringLiteral("blue_send_message"),
            QStringLiteral("Send an iMessage/SMS/RCS through the paired iPhone over Bluetooth MAP. Always confirm with the user before sending."),
            {
                {"target", propStr(QStringLiteral("Thread key, phone number, Apple ID email, or contact/conversation name."))},
                {"message", propStr(QStringLiteral("Message text to send."))},
            },
            {QStringLiteral("target"), QStringLiteral("message")}));
    }

    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", QJsonObject{{"tools", tools}}}};
}

QJsonObject McpServer::handleToolsCall(const QJsonValue &id, const QJsonObject &params) {
    const QString name = params.value(QStringLiteral("name")).toString();
    const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();

    if (name == QStringLiteral("blue_status")) {
        if (const auto reply = ipcRequest({{"op", "status"}}, 3000, m_ipcSocketPath))
            return toolResultJson(id, *reply, false);
        QJsonObject o;
        o["viaGui"] = false;
        o["targetAddress"] = m_store.meta(QStringLiteral("target_address"));
        o["targetName"] = m_store.meta(QStringLiteral("target_name"));
        o["unreadCount"] = m_store.totalUnreadCount();
        o["contactCount"] = m_store.contactCount();
        o["threadCount"] = m_store.listThreads().size();
        o["note"] = QStringLiteral("Blue GUI is not running; showing local store counts.");
        return toolResultJson(id, o, false);
    }

    if (name == QStringLiteral("blue_list_threads")) {
        const QString search = args.value(QStringLiteral("search")).toString();
        const bool unreadOnly = args.value(QStringLiteral("unread_only")).toBool(false);
        const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(50), 500);
        auto threads = m_store.listThreads(search);
        QJsonArray arr;
        for (const auto &t : threads) {
            if (unreadOnly && t.unreadCount <= 0)
                continue;
            QJsonObject o;
            o["threadKey"] = t.threadKey;
            o["title"] = t.title;
            o["isGroup"] = t.isGroup;
            o["pinned"] = t.pinned;
            o["unreadCount"] = t.unreadCount;
            o["lastPreview"] = t.lastPreview;
            o["lastMessageMs"] = t.lastMessageMs;
            arr.append(o);
            if (arr.size() >= limit)
                break;
        }
        return toolResultJson(id, arr, false);
    }

    if (name == QStringLiteral("blue_read_messages")) {
        const QString targetArg = args.value(QStringLiteral("target")).toString();
        const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(30), 200);
        const ResolvedTarget target = resolveTarget(m_store, targetArg, false);
        if (!target.error.isEmpty()) {
            QJsonObject err{{"error", target.error}};
            if (!target.ambiguousCandidates.isEmpty())
                err["candidates"] = QJsonArray::fromStringList(target.ambiguousCandidates);
            return toolResultJson(id, err, true);
        }
        const auto msgs = m_store.listMessages(target.threadKey, limit);
        QJsonArray arr;
        for (const auto &m : msgs) {
            QJsonObject o;
            o["id"] = m.id;
            o["direction"] = m.direction;
            o["senderAddress"] = m.senderAddress;
            o["senderName"] = m.senderName;
            o["body"] = m.body;
            o["timestampMs"] = m.timestampMs;
            o["read"] = m.read;
            o["status"] = m.status;
            arr.append(o);
        }
        return toolResultJson(id, QJsonObject{
            {"threadKey", target.threadKey},
            {"title", target.title},
            {"messages", arr},
        }, false);
    }

    if (name == QStringLiteral("blue_search_messages")) {
        const QString query = args.value(QStringLiteral("query")).toString().trimmed();
        if (query.isEmpty())
            return toolResultText(id, QStringLiteral("Missing required 'query' parameter."), true);
        const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(30), 200);
        const auto hits = m_store.searchMessages(query, limit);
        QJsonArray arr;
        for (const auto &h : hits) {
            QJsonObject o;
            o["threadKey"] = h.threadKey;
            o["threadTitle"] = h.threadTitle;
            o["direction"] = h.message.direction;
            o["senderName"] = h.message.senderName;
            o["body"] = h.message.body;
            o["timestampMs"] = h.message.timestampMs;
            arr.append(o);
        }
        return toolResultJson(id, arr, false);
    }

    if (name == QStringLiteral("blue_list_contacts")) {
        const QString search = args.value(QStringLiteral("search")).toString();
        const int limit = qBound(1, args.value(QStringLiteral("limit")).toInt(50), 500);
        auto contacts = m_store.listContacts(search);
        QJsonArray arr;
        for (const auto &c : contacts) {
            QJsonObject o;
            o["name"] = c.displayName;
            QJsonArray eps;
            for (const auto &e : c.endpoints)
                eps.append(e.normalized);
            o["addresses"] = eps;
            arr.append(o);
            if (arr.size() >= limit)
                break;
        }
        return toolResultJson(id, arr, false);
    }

    if (name == QStringLiteral("blue_draft_message")) {
        const QString targetArg = args.value(QStringLiteral("target")).toString();
        const QString message = args.value(QStringLiteral("message")).toString().trimmed();
        if (message.isEmpty())
            return toolResultText(id, QStringLiteral("Message text is empty."), true);
        if (const auto reply = ipcRequest({{"op", "draft"}, {"target", targetArg}, {"body", message}}, 5000, m_ipcSocketPath))
            return toolResultJson(id, *reply, !reply->value(QStringLiteral("ok")).toBool());
        return toolResultText(id, QStringLiteral("Blue desktop window is not running — open Blue to stage a draft."), true);
    }

    if (name == QStringLiteral("blue_send_message")) {
        if (!m_allowSend)
            return toolResultText(id, QStringLiteral("Sending is disabled. Start MCP with 'blue-messages mcp --allow-send' to enable."), true);
        const QString targetArg = args.value(QStringLiteral("target")).toString();
        const QString message = args.value(QStringLiteral("message")).toString().trimmed();
        if (message.isEmpty())
            return toolResultText(id, QStringLiteral("Message text is empty."), true);

        // Prefer routing through the open Blue GUI's active MAP session.
        bool reachedGui = false;
        if (const auto reply = ipcRequest({{"op", "send"}, {"target", targetArg}, {"body", message}},
                                          kIpcSendTimeoutMs, m_ipcSocketPath, &reachedGui))
            return toolResultJson(id, *reply, !reply->value(QStringLiteral("ok")).toBool());
        if (reachedGui) {
            // The open window took the request; a second send here could duplicate it.
            return toolResultJson(id, QJsonObject{{"ok", false}, {"status", "uncertain"},
                                                  {"error", "No reply from the open Blue window; check Messages on the iPhone before retrying."}}, true);
        }

        // Fallback: send directly via BlueZ MAP when GUI is closed.
        const ResolvedTarget target = resolveTarget(m_store, targetArg, true);
        if (!target.error.isEmpty()) {
            QJsonObject err{{"ok", false}, {"error", target.error}};
            if (!target.ambiguousCandidates.isEmpty())
                err["candidates"] = QJsonArray::fromStringList(target.ambiguousCandidates);
            return toolResultJson(id, err, true);
        }
        const QString targetAddr = m_store.meta(QStringLiteral("target_address"));
        const QString targetName = m_store.meta(QStringLiteral("target_name"));
        if (targetAddr.isEmpty())
            return toolResultText(id, QStringLiteral("No iPhone paired yet."), true);

        BluezTransport transport;
        transport.setTargetDevice(targetAddr, targetName);
        transport.start();

        QEventLoop mapLoop;
        QTimer mapTimer;
        mapTimer.setSingleShot(true);
        mapTimer.setInterval(20000);
        QObject::connect(&mapTimer, &QTimer::timeout, &mapLoop, &QEventLoop::quit);
        QObject::connect(&transport, &Transport::statusChanged, &mapLoop, [&] {
            const auto st = transport.status();
            if (st.mapConnected || st.mapRefusedBusy || !st.bluetoothAvailable || !st.adapterPowered || !st.obexAvailable)
                mapLoop.quit();
        });
        mapTimer.start();
        if (!transport.status().mapConnected)
            mapLoop.exec();
        mapTimer.stop();

        if (!transport.status().mapConnected) {
            transport.stop();
            return toolResultText(id, transport.status().diagnostic.isEmpty()
                                          ? QStringLiteral("Timed out waiting for iPhone Messages (MAP).")
                                          : transport.status().diagnostic,
                                  true);
        }

        QString threadKey = target.threadKey;
        if (target.isNewDirect)
            m_store.ensureDirectThread(target.recipients.first(), target.title, &threadKey);
        const qint64 msgId = m_store.recordOutgoingMessage(
            threadKey, target.title, target.isGroup, target.recipients, message,
            QDateTime::currentMSecsSinceEpoch(), QStringLiteral("sending"));

        QEventLoop sendLoop;
        QString outcome = QStringLiteral("failed");
        QString sendErr = QStringLiteral("Timed out waiting for iPhone to accept message.");
        QTimer sendTimer;
        sendTimer.setSingleShot(true);
        sendTimer.setInterval(20000);
        QObject::connect(&sendTimer, &QTimer::timeout, &sendLoop, &QEventLoop::quit);
        const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
        QObject::connect(&transport, &Transport::sendFinished, &sendLoop,
                         [&](const QString &rid, const QString &out, const QString &err) {
                             if (rid != reqId)
                                 return;
                             outcome = out;
                             sendErr = err;
                             sendLoop.quit();
                         });
        transport.sendMessage(reqId, target.recipients, message);
        sendTimer.start();
        sendLoop.exec();
        sendTimer.stop();
        if (msgId > 0)
            m_store.updateMessageStatus(msgId, outcome);
        transport.stop();

        const bool ok = (outcome == QStringLiteral("sent"));
        QJsonObject o{
            {"ok", ok},
            {"status", outcome},
            {"threadKey", threadKey},
            {"title", target.title},
            {"messageId", msgId},
        };
        if (!ok && !sendErr.isEmpty())
            o["error"] = sendErr;
        return toolResultJson(id, o, !ok);
    }

    return rpcError(id, -32601, QStringLiteral("Unknown tool: %1").arg(name));
}

std::optional<QJsonObject> McpServer::handleMessage(const QJsonObject &msg) {
    const QString method = msg.value(QStringLiteral("method")).toString();
    const bool hasId = msg.contains(QStringLiteral("id")) && !msg.value(QStringLiteral("id")).isNull();
    const QJsonValue id = msg.value(QStringLiteral("id"));

    if (method == QStringLiteral("notifications/initialized") || method.startsWith(QStringLiteral("notifications/")))
        return std::nullopt;
    if (!hasId)
        return std::nullopt;

    if (method == QStringLiteral("initialize"))
        return handleInitialize(id);
    if (method == QStringLiteral("ping"))
        return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", QJsonObject{}}};
    if (method == QStringLiteral("tools/list"))
        return handleToolsList(id);
    if (method == QStringLiteral("tools/call"))
        return handleToolsCall(id, msg.value(QStringLiteral("params")).toObject());

    return rpcError(id, -32601, QStringLiteral("Method not found: %1").arg(method));
}

int McpServer::runStdio() {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty() || line == "\r")
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(line));
        if (!doc.isObject()) {
            const QJsonObject err = rpcError(QJsonValue::Null, -32700, QStringLiteral("Parse error"));
            std::fputs(QJsonDocument(err).toJson(QJsonDocument::Compact).constData(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
            continue;
        }
        if (const auto reply = handleMessage(doc.object())) {
            std::fputs(QJsonDocument(*reply).toJson(QJsonDocument::Compact).constData(), stdout);
            std::fputc('\n', stdout);
            std::fflush(stdout);
        }
    }
    return 0;
}

} // namespace blue
