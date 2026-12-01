#include "avatar.h"
#include "backend.h"
#include "blueztransport.h"
#include "iconprovider.h"
#include "protocol.h"
#include "store.h"
#include "theme.h"
#include "translator.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QUuid>
#include <cstdio>
#include <cstring>

namespace {

void usage(FILE *out) {
    std::fputs(
        "Usage: blue [command] [options]\n"
        "\n"
        "Commands:\n"
        "  open [--demo]                                 Launch the messaging window (default)\n"
        "  status [--json]                               Show Bluetooth, OBEX, MAP, PBAP, ANCS & unread status\n"
        "  threads [--json] [--search Q] [--unread] [--limit N]\n"
        "                                                List conversations\n"
        "  messages <target> [--json] [--limit N]        Show recent messages in a conversation\n"
        "  send <target> <message...> [--stdin] [--json] [--timeout S]\n"
        "                                                Send a message via your paired iPhone (MAP)\n"
        "  read <target>                                 Mark a conversation as read\n"
        "  search <query> [--json] [--limit N]           Search across all stored message bodies\n"
        "  contacts [--json] [--search Q] [--limit N]    List or search synced iPhone contacts\n"
        "  sync [--contacts] [--inbox] [--timeout S] [--json]\n"
        "                                                Sync inbox and/or contacts from iPhone\n"
        "  watch [--json]                                Stream incoming messages live (NDJSON with --json)\n"
        "  screenshot <out.png> [--live-theme] [--setup] [--new-chat] [--help-overlay] [--lang CODE] [--size WxH]\n"
        "                                                Render the window offscreen with demo data\n"
        "  skill install                                 Install the Blue agent skill to ~/.agents/skills/blue/\n"
        "\n"
        "Target resolution:\n"
        "  <target> can be a thread key (addr:+46...), a phone number or Apple ID email,\n"
        "  or a contact / conversation name (case-insensitive substring match).\n",
        out);
}

bool hasFlag(int argc, char **argv, const char *flag) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0)
            return true;
    return false;
}

const char *optionValue(int argc, char **argv, const char *flag) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0)
            return argv[i + 1];
    return nullptr;
}

int intOption(int argc, char **argv, const char *flag, int defaultVal, int minVal, int maxVal) {
    if (const char *raw = optionValue(argc, argv, flag)) {
        bool ok = false;
        const int v = QString::fromLocal8Bit(raw).toInt(&ok);
        if (ok)
            return qBound(minVal, v, maxVal);
    }
    return defaultVal;
}

// Collect positional arguments after the subcommand (skipping known flags & their values).
QStringList positionalArgs(int argc, char **argv, int startIdx) {
    static const QSet<QString> valueFlags = {
        QStringLiteral("--search"), QStringLiteral("--limit"),
        QStringLiteral("--timeout"), QStringLiteral("--lang"), QStringLiteral("--size")
    };
    QStringList out;
    for (int i = startIdx; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QStringLiteral("--")) {
            for (int j = i + 1; j < argc; ++j)
                out.append(QString::fromLocal8Bit(argv[j]));
            break;
        }
        if (valueFlags.contains(a)) {
            ++i;
            continue;
        }
        if (a.startsWith(QStringLiteral("--")))
            continue;
        out.append(a);
    }
    return out;
}

QString defaultDbPath() {
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDir.isEmpty())
        dataDir = QDir::homePath() + "/.local/share/blue";
    return dataDir + "/blue.db";
}

QString fmtTime(qint64 epochMs) {
    if (epochMs <= 0)
        return {};
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(epochMs);
    if (dt.date() == QDate::currentDate())
        return dt.toString(QStringLiteral("HH:mm"));
    return dt.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

struct ResolvedTarget {
    QString threadKey;
    QString title;
    QStringList recipients;
    bool isGroup = false;
    bool isNewDirect = false;
    QString error;
    QStringList ambiguousCandidates;
};

ResolvedTarget resolveTarget(const blue::Store &store, const QString &rawTarget, bool allowNewContact) {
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
                                !blue::normalizeAddress(target).isEmpty());
    if (looksLikeAddr) {
        const QString norm = blue::normalizeAddress(target);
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
    QVector<blue::StoredThread> exactThreads;
    QVector<blue::StoredThread> partialThreads;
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
        QVector<blue::StoredContact> exactContacts;
        QVector<blue::StoredContact> partialContacts;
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

void printTargetError(const ResolvedTarget &res, bool json) {
    if (json) {
        QJsonObject o;
        o["ok"] = false;
        o["error"] = res.error;
        if (!res.ambiguousCandidates.isEmpty())
            o["candidates"] = QJsonArray::fromStringList(res.ambiguousCandidates);
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stderr, "blue: %s\n", res.error.toUtf8().constData());
        for (const QString &c : res.ambiguousCandidates)
            std::fprintf(stderr, "  - %s\n", c.toUtf8().constData());
    }
}

int cmdThreads(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    blue::Store store;
    store.open(defaultDbPath());

    const bool json = hasFlag(argc, argv, "--json");
    const bool unreadOnly = hasFlag(argc, argv, "--unread");
    const QString search = optionValue(argc, argv, "--search")
                               ? QString::fromLocal8Bit(optionValue(argc, argv, "--search"))
                               : QString();
    const int limit = intOption(argc, argv, "--limit", 100, 1, 1000);

    auto threads = store.listThreads(search);
    if (unreadOnly) {
        QVector<blue::StoredThread> filtered;
        for (const auto &t : threads)
            if (t.unreadCount > 0)
                filtered.append(t);
        threads = std::move(filtered);
    }
    if (threads.size() > limit)
        threads.resize(limit);

    if (json) {
        QJsonArray arr;
        for (const auto &t : threads) {
            QJsonObject o;
            o["threadKey"] = t.threadKey;
            o["title"] = t.title;
            o["isGroup"] = t.isGroup;
            o["pinned"] = t.pinned;
            o["unreadCount"] = t.unreadCount;
            o["lastPreview"] = t.lastPreview;
            o["lastMessageMs"] = t.lastMessageMs;
            arr.append(o);
        }
        std::fputs(QJsonDocument(arr).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        for (const auto &t : threads) {
            const QString pin = t.pinned ? QStringLiteral("* ") : QString();
            const QString unread = t.unreadCount > 0 ? QStringLiteral(" (%1 unread)").arg(t.unreadCount) : QString();
            std::fprintf(stdout, "%s%s%s\t%s\t%s\n",
                         pin.toUtf8().constData(),
                         t.title.toUtf8().constData(),
                         unread.toUtf8().constData(),
                         fmtTime(t.lastMessageMs).toUtf8().constData(),
                         t.lastPreview.toUtf8().constData());
        }
    }
    return 0;
}

int cmdMessages(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");
    const int limit = intOption(argc, argv, "--limit", 30, 1, 500);
    const QStringList args = positionalArgs(argc, argv, 2);
    if (args.isEmpty()) {
        std::fprintf(stderr, "Usage: blue messages <target> [--json] [--limit N]\n");
        return 1;
    }

    blue::Store store;
    store.open(defaultDbPath());
    const ResolvedTarget target = resolveTarget(store, args.first(), false);
    if (!target.error.isEmpty()) {
        printTargetError(target, json);
        return 1;
    }

    const auto msgs = store.listMessages(target.threadKey, limit);
    if (json) {
        QJsonObject root;
        root["threadKey"] = target.threadKey;
        root["title"] = target.title;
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
        root["messages"] = arr;
        std::fputs(QJsonDocument(root).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stdout, "=== %s (%s) ===\n",
                     target.title.toUtf8().constData(),
                     target.threadKey.toUtf8().constData());
        for (const auto &m : msgs) {
            const QString who = m.direction == QStringLiteral("out")
                                    ? QStringLiteral("You")
                                    : (m.senderName.isEmpty() ? target.title : m.senderName);
            const QString statusTag = (m.direction == QStringLiteral("out") && m.status != QStringLiteral("sent"))
                                          ? QStringLiteral(" [%1]").arg(m.status)
                                          : QString();
            std::fprintf(stdout, "[%s] %s%s: %s\n",
                         fmtTime(m.timestampMs).toUtf8().constData(),
                         who.toUtf8().constData(),
                         statusTag.toUtf8().constData(),
                         m.body.toUtf8().constData());
        }
    }
    return 0;
}

int cmdSearch(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");
    const int limit = intOption(argc, argv, "--limit", 50, 1, 500);
    const QStringList args = positionalArgs(argc, argv, 2);
    if (args.isEmpty()) {
        std::fprintf(stderr, "Usage: blue search <query> [--json] [--limit N]\n");
        return 1;
    }

    blue::Store store;
    store.open(defaultDbPath());
    const QString query = args.join(QLatin1Char(' '));
    const auto hits = store.searchMessages(query, limit);
    if (json) {
        QJsonArray arr;
        for (const auto &h : hits) {
            QJsonObject o;
            o["threadKey"] = h.threadKey;
            o["threadTitle"] = h.threadTitle;
            o["id"] = h.message.id;
            o["direction"] = h.message.direction;
            o["senderName"] = h.message.senderName;
            o["body"] = h.message.body;
            o["timestampMs"] = h.message.timestampMs;
            arr.append(o);
        }
        std::fputs(QJsonDocument(arr).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        for (const auto &h : hits) {
            const QString who = h.message.direction == QStringLiteral("out")
                                    ? QStringLiteral("You")
                                    : (h.message.senderName.isEmpty() ? h.threadTitle : h.message.senderName);
            std::fprintf(stdout, "[%s] %s (%s): %s\n",
                         fmtTime(h.message.timestampMs).toUtf8().constData(),
                         h.threadTitle.toUtf8().constData(),
                         who.toUtf8().constData(),
                         h.message.body.toUtf8().constData());
        }
    }
    return 0;
}

int cmdContacts(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    blue::Store store;
    store.open(defaultDbPath());

    const bool json = hasFlag(argc, argv, "--json");
    const QString search = optionValue(argc, argv, "--search")
                               ? QString::fromLocal8Bit(optionValue(argc, argv, "--search"))
                               : QString();
    const int limit = intOption(argc, argv, "--limit", 100, 1, 1000);

    auto contacts = store.listContacts(search);
    if (contacts.size() > limit)
        contacts.resize(limit);

    if (json) {
        QJsonArray arr;
        for (const auto &c : contacts) {
            QJsonObject o;
            o["name"] = c.displayName;
            QJsonArray eps;
            for (const auto &e : c.endpoints)
                eps.append(e.normalized);
            o["addresses"] = eps;
            arr.append(o);
        }
        std::fputs(QJsonDocument(arr).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        for (const auto &c : contacts) {
            QStringList addrs;
            for (const auto &e : c.endpoints)
                addrs.append(e.rawAddress);
            std::fprintf(stdout, "%s\t%s\n", c.displayName.toUtf8().constData(), addrs.join(", ").toUtf8().constData());
        }
    }
    return 0;
}

int cmdRead(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const QStringList args = positionalArgs(argc, argv, 2);
    if (args.isEmpty()) {
        std::fprintf(stderr, "Usage: blue read <target>\n");
        return 1;
    }

    blue::Store store;
    store.open(defaultDbPath());
    const ResolvedTarget target = resolveTarget(store, args.first(), false);
    if (!target.error.isEmpty()) {
        printTargetError(target, false);
        return 1;
    }

    const QStringList handles = store.markThreadRead(target.threadKey);
    std::fprintf(stdout, "Marked %s as read (%d message%s)\n",
                 target.title.toUtf8().constData(),
                 int(handles.size()),
                 handles.size() == 1 ? "" : "s");
    return 0;
}

int cmdStatus(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    blue::Backend backend;
    backend.start();

    QEventLoop loop;
    QTimer::singleShot(450, &loop, &QEventLoop::quit);
    loop.exec();

    const bool json = hasFlag(argc, argv, "--json");
    if (json) {
        QJsonObject o;
        o["bluetoothAvailable"] = backend.bluetoothAvailable();
        o["adapterPowered"] = backend.adapterPowered();
        o["obexAvailable"] = backend.obexAvailable();
        o["classicConnected"] = backend.classicConnected();
        o["mapConnected"] = backend.mapConnected();
        o["pbapConnected"] = backend.pbapConnected();
        o["ancsConnected"] = backend.ancsConnected();
        o["targetAddress"] = backend.targetAddress();
        o["targetName"] = backend.targetName();
        o["statusSummary"] = backend.statusSummary();
        o["diagnostic"] = backend.diagnostic();
        o["unreadCount"] = backend.totalUnread();
        o["contactCount"] = backend.contactCount();
        o["threadCount"] = backend.store().listThreads().size();
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stdout, "%s\n", backend.statusSummary().toUtf8().constData());
        if (!backend.diagnostic().isEmpty())
            std::fprintf(stdout, "%s\n", backend.diagnostic().toUtf8().constData());
        std::fprintf(stdout, "Unread: %d  ·  Contacts: %d\n", backend.totalUnread(), backend.contactCount());
    }
    return 0;
}

int cmdSend(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");
    const bool useStdin = hasFlag(argc, argv, "--stdin");
    const int timeoutSec = intOption(argc, argv, "--timeout", 20, 3, 90);
    const QStringList args = positionalArgs(argc, argv, 2);

    if (args.isEmpty()) {
        std::fprintf(stderr, "Usage: blue send <target> <message...> [--stdin] [--json] [--timeout S]\n");
        return 1;
    }

    const QString targetArg = args.first();
    QString body;
    if (useStdin || (args.size() == 2 && args[1] == QStringLiteral("-"))) {
        QTextStream in(stdin);
        body = in.readAll().trimmed();
    } else if (args.size() >= 2) {
        body = args.mid(1).join(QLatin1Char(' ')).trimmed();
    }

    auto fail = [json](const QString &err, const QString &status = QStringLiteral("failed")) {
        if (json) {
            QJsonObject o;
            o["ok"] = false;
            o["status"] = status;
            o["error"] = err;
            std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
        } else {
            std::fprintf(stderr, "blue: %s\n", err.toUtf8().constData());
        }
        return 1;
    };

    if (body.isEmpty())
        return fail(QStringLiteral("Message body is empty."));

    blue::Store store;
    if (!store.open(defaultDbPath()))
        return fail(QStringLiteral("Could not open local database."));

    const ResolvedTarget target = resolveTarget(store, targetArg, true);
    if (!target.error.isEmpty()) {
        printTargetError(target, json);
        return 1;
    }
    if (target.recipients.isEmpty())
        return fail(QStringLiteral("Conversation '%1' has no reply address.").arg(target.title));

    const QString targetAddr = store.meta(QStringLiteral("target_address"));
    const QString targetName = store.meta(QStringLiteral("target_name"));
    if (targetAddr.isEmpty())
        return fail(QStringLiteral("No iPhone paired yet. Run 'blue' and pair your iPhone in Setup (S)."));

    blue::BluezTransport transport;
    transport.setTargetDevice(targetAddr, targetName);
    transport.start();

    // Wait for MAP session to come online.
    QEventLoop mapLoop;
    QTimer mapTimer;
    mapTimer.setSingleShot(true);
    mapTimer.setInterval(timeoutSec * 1000);
    QObject::connect(&mapTimer, &QTimer::timeout, &mapLoop, &QEventLoop::quit);
    QObject::connect(&transport, &blue::Transport::statusChanged, &mapLoop, [&] {
        const auto st = transport.status();
        if (st.mapConnected || st.mapRefusedBusy || !st.bluetoothAvailable || !st.adapterPowered || !st.obexAvailable)
            mapLoop.quit();
    });
    mapTimer.start();
    if (!transport.status().mapConnected)
        mapLoop.exec();
    mapTimer.stop();

    const auto st = transport.status();
    if (!st.mapConnected) {
        if (st.mapRefusedBusy)
            return fail(QStringLiteral("iPhone Messages (MAP) session is busy — close the Blue GUI window or disconnect other computers and retry."));
        return fail(st.diagnostic.isEmpty()
                        ? QStringLiteral("Timed out waiting for iPhone Messages (MAP) connection.")
                        : st.diagnostic);
    }

    // Ensure thread exists and record outgoing message locally.
    QString threadKey = target.threadKey;
    if (target.isNewDirect)
        store.ensureDirectThread(target.recipients.first(), target.title, &threadKey);

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 msgId = store.recordOutgoingMessage(
        threadKey, target.title, target.isGroup, target.recipients, body, nowMs, QStringLiteral("sending"));

    QEventLoop sendLoop;
    QString outcome = QStringLiteral("failed");
    QString sendError = QStringLiteral("Timed out waiting for iPhone to accept message.");
    QTimer sendTimer;
    sendTimer.setSingleShot(true);
    sendTimer.setInterval(timeoutSec * 1000);
    QObject::connect(&sendTimer, &QTimer::timeout, &sendLoop, &QEventLoop::quit);
    const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
    QObject::connect(&transport, &blue::Transport::sendFinished, &sendLoop,
                     [&](const QString &rid, const QString &out, const QString &err) {
                         if (rid != reqId)
                             return;
                         outcome = out;
                         sendError = err;
                         sendLoop.quit();
                     });

    transport.sendMessage(reqId, target.recipients, body);
    sendTimer.start();
    sendLoop.exec();
    sendTimer.stop();

    if (msgId > 0)
        store.updateMessageStatus(msgId, outcome);
    transport.stop();

    const bool ok = (outcome == QStringLiteral("sent"));
    if (json) {
        QJsonObject o;
        o["ok"] = ok;
        o["status"] = outcome;
        o["threadKey"] = threadKey;
        o["title"] = target.title;
        o["recipients"] = QJsonArray::fromStringList(target.recipients);
        o["messageId"] = msgId;
        if (!ok && !sendError.isEmpty())
            o["error"] = sendError;
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else if (ok) {
        std::fprintf(stdout, "Sent to %s\n", target.title.toUtf8().constData());
    } else {
        std::fprintf(stderr, "blue: %s (%s)\n", sendError.toUtf8().constData(), outcome.toUtf8().constData());
    }
    return ok ? 0 : 1;
}

int cmdSync(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");
    const bool flagContacts = hasFlag(argc, argv, "--contacts");
    const bool flagInbox = hasFlag(argc, argv, "--inbox");
    const bool wantContacts = flagContacts || !flagInbox;
    const bool wantInbox = flagInbox || !flagContacts;
    const int timeoutSec = intOption(argc, argv, "--timeout", 25, 3, 90);

    blue::Backend backend;
    if (backend.targetAddress().isEmpty()) {
        std::fprintf(stderr, "blue: no iPhone paired yet.\n");
        return 1;
    }

    bool contactsDone = !wantContacts;
    bool inboxTriggered = !wantInbox;
    int syncedContacts = 0;

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.setInterval(timeoutSec * 1000);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);

    QObject::connect(&backend, &blue::Backend::contactsSyncStatusChanged, &loop, [&] {
        if (!backend.syncingContacts() && wantContacts) {
            contactsDone = true;
            syncedContacts = backend.contactCount();
            if (inboxTriggered)
                QTimer::singleShot(1200, &loop, &QEventLoop::quit);
        }
    });
    QObject::connect(&backend, &blue::Backend::statusChanged, &loop, [&] {
        if (wantContacts && backend.pbapConnected() && !contactsDone && !backend.syncingContacts())
            backend.syncContacts();
        if (wantInbox && backend.mapConnected() && !inboxTriggered) {
            inboxTriggered = true;
            backend.syncInbox();
            if (contactsDone)
                QTimer::singleShot(1500, &loop, &QEventLoop::quit);
        }
    });

    backend.start();
    timeout.start();
    loop.exec();

    if (json) {
        QJsonObject o;
        o["mapConnected"] = backend.mapConnected();
        o["pbapConnected"] = backend.pbapConnected();
        o["contacts"] = backend.contactCount();
        o["unread"] = backend.totalUnread();
        o["contactsSyncStatus"] = backend.contactsSyncStatus();
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stdout, "%s — %d contacts, %d unread\n",
                     backend.statusSummary().toUtf8().constData(),
                     syncedContacts > 0 ? syncedContacts : backend.contactCount(),
                     backend.totalUnread());
    }
    return (backend.mapConnected() || backend.pbapConnected()) ? 0 : 1;
}

int cmdWatch(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");

    blue::Store store;
    store.open(defaultDbPath());
    const QString targetAddr = store.meta(QStringLiteral("target_address"));
    const QString targetName = store.meta(QStringLiteral("target_name"));
    if (targetAddr.isEmpty()) {
        std::fprintf(stderr, "blue: no iPhone paired yet.\n");
        return 1;
    }

    blue::BluezTransport transport;
    transport.setTargetDevice(targetAddr, targetName);
    QObject::connect(&transport, &blue::Transport::messageReceived, &app, [&](const blue::IncomingMessage &msg) {
        if (msg.fromBackfill)
            return;
        QString sender = msg.senderName;
        if (const auto c = store.findUniqueContactForAddress(blue::normalizeAddress(msg.senderAddress)))
            sender = c->displayName;
        if (sender.isEmpty())
            sender = msg.senderAddress;

        if (json) {
            QJsonObject o;
            o["senderAddress"] = blue::normalizeAddress(msg.senderAddress);
            o["senderName"] = sender;
            o["body"] = msg.body;
            o["timestampMs"] = msg.timestampMs;
            o["mapHandle"] = msg.mapHandle;
            std::fputs(QJsonDocument(o).toJson(QJsonDocument::Compact).constData(), stdout);
            std::fputc('\n', stdout);
        } else {
            std::fprintf(stdout, "[%s] %s: %s\n",
                         fmtTime(msg.timestampMs).toUtf8().constData(),
                         sender.toUtf8().constData(),
                         msg.body.toUtf8().constData());
        }
        std::fflush(stdout);
    });

    if (!json)
        std::fprintf(stderr, "blue: watching for incoming messages from %s (Ctrl+C to stop)...\n",
                     (targetName.isEmpty() ? targetAddr : targetName).toUtf8().constData());
    transport.start();
    return app.exec();
}

int cmdSkillInstall() {
    const QString dirPath = QDir::homePath() + "/.agents/skills/blue";
    QDir().mkpath(dirPath);
    QFile f(dirPath + "/SKILL.md");
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::fprintf(stderr, "blue: could not write %s/SKILL.md\n", dirPath.toUtf8().constData());
        return 1;
    }
    f.write("---\n"
            "name: blue\n"
            "description: Read, search, sync, watch, and send iPhone iMessage/SMS/RCS messages over Bluetooth with blue.\n"
            "---\n\n"
            "# Blue CLI\n\n"
            "- `blue status --json` — inspect BlueZ, OBEX, MAP, PBAP, ANCS, and unread count\n"
            "- `blue threads [--json] [--search Q] [--unread] [--limit N]` — list conversations\n"
            "- `blue messages <target> [--json] [--limit N]` — read recent messages in a conversation (target: name, phone/email, or threadKey)\n"
            "- `blue send <target> <message...> [--stdin] [--json]` — send an iMessage/SMS/RCS via paired iPhone\n"
            "- `blue read <target>` — mark a conversation as read\n"
            "- `blue search <query> [--json] [--limit N]` — search message bodies across all conversations\n"
            "- `blue contacts [--json] [--search Q] [--limit N]` — list or search synced iPhone contacts\n"
            "- `blue sync [--contacts] [--inbox] [--json]` — sync inbox and/or contacts over Bluetooth\n"
            "- `blue watch [--json]` — stream live incoming messages (NDJSON with `--json`)\n"
            "- `blue open` — launch the desktop messaging client\n");
    f.close();
    std::fprintf(stdout, "Installed skill to %s/SKILL.md\n", dirPath.toUtf8().constData());
    return 0;
}

int cmdScreenshot(int argc, char **argv) {
    if (argc < 3) {
        usage(stderr);
        return 1;
    }
    const QString outPath = QString::fromLocal8Bit(argv[2]);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("blue");
    app.setDesktopFileName("blue");
    QQuickStyle::setStyle("Material");

    QTemporaryDir tmp;
    QString langFile = tmp.filePath("language");
    if (const char *lang = optionValue(argc, argv, "--lang")) {
        QFile lf(langFile);
        if (lf.open(QIODevice::WriteOnly)) {
            lf.write(lang);
            lf.write("\n");
        }
    }

    Translator translator(langFile);
    app.installTranslator(&translator);

    // Default Omarchy accent unless --live-theme is passed, so README shots stay deterministic.
    Theme theme(hasFlag(argc, argv, "--live-theme") ? QString() : tmp.filePath("no-theme"));
    blue::Backend backend(tmp.filePath("demo.db"));
    backend.loadDemoData();

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new blue::IconProvider);
    engine.addImageProvider(QStringLiteral("avatar"), new blue::AvatarProvider(backend.avatars()));
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) {
        std::fprintf(stderr, "blue: failed to load Main.qml\n");
        return 1;
    }

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    int w = 1040, h = 680;
    if (const char *size = optionValue(argc, argv, "--size"))
        std::sscanf(size, "%dx%d", &w, &h);
    window->resize(w, h);
    if (hasFlag(argc, argv, "--setup"))
        window->setProperty("setupVisible", true);
    if (hasFlag(argc, argv, "--new-chat"))
        window->setProperty("newChatVisible", true);
    if (hasFlag(argc, argv, "--help-overlay"))
        window->setProperty("helpVisible", true);
    window->show();

    QEventLoop loop;
    QTimer::singleShot(260, &loop, &QEventLoop::quit);
    loop.exec();

    const QImage img = window->grabWindow();
    if (img.isNull() || !img.save(outPath)) {
        std::fprintf(stderr, "blue: failed to save screenshot to %s\n", outPath.toUtf8().constData());
        return 1;
    }
    std::fprintf(stdout, "Saved %s (%dx%d)\n", outPath.toUtf8().constData(), img.width(), img.height());
    return 0;
}

} // namespace

int main(int argc, char *argv[]) {
    if (argc >= 2) {
        const char *cmd = argv[1];
        if (std::strcmp(cmd, "-h") == 0 || std::strcmp(cmd, "--help") == 0 || std::strcmp(cmd, "help") == 0) {
            usage(stdout);
            return 0;
        }
        if (std::strcmp(cmd, "status") == 0)
            return cmdStatus(argc, argv);
        if (std::strcmp(cmd, "threads") == 0)
            return cmdThreads(argc, argv);
        if (std::strcmp(cmd, "messages") == 0)
            return cmdMessages(argc, argv);
        if (std::strcmp(cmd, "send") == 0)
            return cmdSend(argc, argv);
        if (std::strcmp(cmd, "read") == 0)
            return cmdRead(argc, argv);
        if (std::strcmp(cmd, "search") == 0)
            return cmdSearch(argc, argv);
        if (std::strcmp(cmd, "contacts") == 0)
            return cmdContacts(argc, argv);
        if (std::strcmp(cmd, "sync") == 0)
            return cmdSync(argc, argv);
        if (std::strcmp(cmd, "watch") == 0)
            return cmdWatch(argc, argv);
        if (std::strcmp(cmd, "screenshot") == 0)
            return cmdScreenshot(argc, argv);
        if (std::strcmp(cmd, "skill") == 0 && argc >= 3 && std::strcmp(argv[2], "install") == 0)
            return cmdSkillInstall();
        if (std::strcmp(cmd, "open") != 0 && cmd[0] != '-') {
            std::fprintf(stderr, "blue: unknown command '%s'\n\n", cmd);
            usage(stderr);
            return 1;
        }
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("blue");
    app.setApplicationVersion("0.1.1");
    app.setDesktopFileName("blue");
    app.setWindowIcon(QIcon::fromTheme("blue"));

    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    const bool demo = hasFlag(argc, argv, "--demo");
    QTemporaryDir demoDir;
    blue::Backend backend(demo ? demoDir.filePath("demo.db") : QString());
    if (demo)
        backend.loadDemoData();
    else
        backend.start();

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new blue::IconProvider);
    engine.addImageProvider(QStringLiteral("avatar"), new blue::AvatarProvider(backend.avatars()));
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
