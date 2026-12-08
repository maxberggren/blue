#include "avatar.h"
#include "backend.h"
#include "blueztransport.h"
#include "iconprovider.h"
#include "ipc.h"
#include "mcp.h"
#include "platform.h"
#include "protocol.h"
#include "store.h"
#include "theme.h"
#include "textfx.h"
#include "translator.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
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
#include <QDBusConnection>
#include <QDBusInterface>
#include <QSet>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTextStream>
#include <QWindow>
#include <QLocalSocket>

#include <unistd.h>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

// Draw emoji with a colour emoji font even when the UI font has its own
// black-and-white glyph for the symbol (☀️, ❤️ …).
void useColorEmojiFont() {
    const QStringList families = QFontDatabase::families();
    QStringList emoji;
    for (const char *name : {"Noto Color Emoji", "Twemoji", "JoyPixels", "Apple Color Emoji", "Segoe UI Emoji", "OpenMoji Color"})
        if (families.contains(QLatin1String(name)))
            emoji << QLatin1String(name);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0) // older Qt picks the emoji font on its own
    if (!emoji.isEmpty())
        QFontDatabase::setApplicationEmojiFontFamilies(emoji);
    // Math letters (𝗕𝗼𝗹𝗱, 𝕲𝖔𝖙𝖍𝖎𝖈, used by Remix) from a real math font, not the
    // first monospace font fontconfig finds; closest to what an iPhone shows.
    for (const char *name : {"STIX Two Math", "Noto Sans Math"})
        if (families.contains(QLatin1String(name))) {
            QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Common, QLatin1String(name));
            break;
        }
#else
    Q_UNUSED(emoji);
#endif
}

// Hyprland only focuses another app's window on request; ask it directly
// (same as `hyprctl dispatch focuswindow pid:N`, without needing hyprctl).
void hyprlandFocusPid(qint64 pid) {
    const QString sig = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (sig.isEmpty() || runtime.isEmpty() || pid <= 0)
        return;
    QLocalSocket sock;
    sock.connectToServer(runtime + "/hypr/" + sig + "/.socket.sock");
    if (!sock.waitForConnected(500))
        return;
    sock.write(QStringLiteral("dispatch focuswindow pid:%1").arg(pid).toUtf8());
    sock.waitForBytesWritten(500);
    sock.waitForReadyRead(500);
}

void usage(FILE *out) {
    std::fputs(
        "Usage: blue-messages [command] [options]\n"
        "\n"
        "Commands:\n"
        "  open [--demo]                                 Launch the messaging window (default)\n"
        "  status [--json]                               Show Bluetooth, OBEX, MAP, PBAP, ANCS & unread status\n"
        "  doctor [--json]                               Check this computer is set up for Blue, with fix commands\n"
        "  threads [--json] [--search Q] [--unread] [--limit N]\n"
        "                                                List conversations\n"
        "  messages <target> [--json] [--limit N]        Show recent messages in a conversation\n"
        "  send <target> <message...> [--stdin] [--json] [--timeout S]\n"
        "                                                Send a message via your paired iPhone (MAP)\n"
        "  draft <target> <message...>                   Pre-fill a draft in the running Blue window\n"
        "  read <target>                                 Mark a conversation as read\n"
        "  search <query> [--json] [--limit N]           Search across all stored message bodies\n"
        "  contacts [--json] [--search Q] [--limit N]    List or search synced iPhone contacts\n"
        "  sync [--contacts] [--inbox] [--timeout S] [--json]\n"
        "                                                Sync inbox and/or contacts from iPhone\n"
        "  watch [--json]                                Stream incoming messages live (NDJSON with --json)\n"
        "  mcp [--allow-send]                            Run an MCP (Model Context Protocol) JSON-RPC stdio server\n"
        "  screenshot <out.png> [--live-theme] [--setup] [--new-chat] [--help-overlay] [--lang CODE] [--size WxH] [--zoom Z] [--menu thread|rename]\n"
        "                                                [--remix TEXT [--remix-row N] [--remix-select A:B] [--chip]]\n"
        "                                                Render the window offscreen with demo data\n"
        "  remix <text...> [--banner STYLE] [--json]      Show the text effects (or big letters) for some text\n"
        "  iphone-preview <out.png> <text...> [--effect ID] [--banner STYLE] [--dark] [--sent]\n"
        "                                                Render text as it would look in iPhone Messages\n"
        "  skill install                                 Install the Blue agent skill to ~/.agents/skills/blue-messages/\n"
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

void printTargetError(const blue::ResolvedTarget &res, bool json) {
    if (json) {
        QJsonObject o;
        o["ok"] = false;
        o["error"] = res.error;
        if (!res.ambiguousCandidates.isEmpty())
            o["candidates"] = QJsonArray::fromStringList(res.ambiguousCandidates);
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stderr, "blue-messages: %s\n", res.error.toUtf8().constData());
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
        std::fprintf(stderr, "Usage: blue-messages messages <target> [--json] [--limit N]\n");
        return 1;
    }

    blue::Store store;
    store.open(defaultDbPath());
    const blue::ResolvedTarget target = blue::resolveTarget(store, args.first(), false);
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
        std::fprintf(stderr, "Usage: blue-messages search <query> [--json] [--limit N]\n");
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
        std::fprintf(stderr, "Usage: blue-messages read <target>\n");
        return 1;
    }

    blue::Store store;
    store.open(defaultDbPath());
    const blue::ResolvedTarget target = blue::resolveTarget(store, args.first(), false);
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

// The name the iPhone shows for this computer (the Bluetooth adapter's alias).
static QString bluetoothName() {
    QDBusInterface adapter(QStringLiteral("org.bluez"), QStringLiteral("/org/bluez/hci0"),
                           QStringLiteral("org.bluez.Adapter1"), QDBusConnection::systemBus());
    const QString alias = adapter.isValid() ? adapter.property("Alias").toString() : QString();
    return alias.isEmpty() ? QSysInfo::machineHostName() : alias;
}

int cmdDoctor(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");
    namespace pf = blue::platform;

    auto checks = pf::runSystemChecks();

    // iPhone pairing/connection, from the open window if there is one.
    pf::SystemCheck phone{QStringLiteral("iphone"), QStringLiteral("iPhone"), false, false, {}, {}};
    if (const auto reply = blue::ipcRequest({{"op", "status"}}, 2000)) {
        phone.ok = reply->value("mapConnected").toBool();
        phone.detail = reply->value("statusSummary").toString();
        if (!phone.ok)
            phone.fix = reply->value("diagnostic").toString();
        // Group chats: the iPhone only tells which group a message belongs to in
        // its notifications (ANCS). Without them every group message lands in the
        // sender's direct conversation.
        if (phone.ok) {
            pf::SystemCheck groups{QStringLiteral("groups"), QStringLiteral("Group chats (iPhone notifications)"), true, false, {}, {}};
            const QString state = reply->value("groupChatsState").toString();
            if (state == QLatin1String("silenced")) {
                groups.warning = true;
                groups.detail = QStringLiteral("Connected, but the iPhone sent no notification for the last few messages");
                groups.fix = QStringLiteral("On the iPhone: turn off Focus / Do Not Disturb and check Settings > Notifications > Messages is on.");
            } else if (state == QLatin1String("noPreviews")) {
                groups.warning = true;
                groups.detail = QStringLiteral("Connected, but notifications arrive without the message text");
                groups.fix = QStringLiteral("On the iPhone: Settings > Notifications > Show Previews > Always.");
            } else if (reply->value("ancsConnected").toBool()) {
                groups.detail = QStringLiteral("Connected");
            } else {
                groups.warning = true;
                groups.detail = QStringLiteral("Not connected: group messages land in the sender's direct conversation");
                groups.fix = QStringLiteral("With Blue open, go to Settings > Bluetooth on the iPhone. A second entry named \"%1\" "
                                            "appears (the first is the Messages connection). Tap it, pair, and allow notifications.")
                                 .arg(bluetoothName());
            }
            checks.append(phone);
            phone = groups;
        }
    } else {
        blue::Store store;
        const bool opened = store.open(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/blue.db");
        const QString name = opened ? store.meta(QStringLiteral("target_name")) : QString();
        const QString addr = opened ? store.meta(QStringLiteral("target_address")) : QString();
        phone.ok = !addr.isEmpty();
        phone.warning = phone.ok; // paired, but the window is not running so the link is unknown
        phone.detail = addr.isEmpty() ? QStringLiteral("Not paired yet")
                                      : QStringLiteral("Paired with %1 (open Blue to connect)").arg(name.isEmpty() ? addr : name);
        if (addr.isEmpty())
            phone.fix = QStringLiteral("Open Blue, press S, click Scan and pick your iPhone. Then on the iPhone: "
                                       "Settings > Bluetooth > (i) > turn on Show Notifications and Sync Contacts.");
    }
    checks.append(phone);

    const int failing = int(std::count_if(checks.begin(), checks.end(),
                                          [](const pf::SystemCheck &c) { return !c.ok; }));
    if (json) {
        QJsonArray arr;
        for (const auto &c : checks)
            arr.append(QJsonObject{{"id", c.id}, {"title", c.title}, {"ok", c.ok}, {"warning", c.warning},
                                   {"detail", c.detail}, {"fix", c.fix}});
        QJsonObject o{{"ok", failing == 0}, {"system", pf::hostDistroName()}, {"flatpak", pf::inFlatpak()}, {"checks", arr}};
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
        return failing == 0 ? 0 : 1;
    }

    // Colour only on a terminal, and never when NO_COLOR is set (no-color.org).
    const bool color = isatty(STDOUT_FILENO) && qEnvironmentVariableIsEmpty("NO_COLOR")
                       && qgetenv("TERM") != "dumb";
    auto sgr = [color](const char *code) { return color ? code : ""; };
    const char *reset = sgr("\033[0m"), *bold = sgr("\033[1m"), *dim = sgr("\033[2m");
    const char *green = sgr("\033[1;32m"), *yellow = sgr("\033[1;33m"), *red = sgr("\033[1;31m");
    const char *cyan = sgr("\033[36m"), *blue = sgr("\033[1;34m");

    std::printf("%sBlue doctor%s %s— %s%s%s\n\n", blue, reset, dim, pf::hostDistroName().toUtf8().constData(),
                pf::inFlatpak() ? " (Flatpak)" : "", reset);
    for (const auto &c : checks) {
        const char *mark = c.ok ? (c.warning ? "!" : "\u2713") : (c.warning ? "?" : "\u2717");
        const char *tone = c.ok ? (c.warning ? yellow : green) : (c.warning ? yellow : red);
        std::printf("  %s%s%s %s%-46s%s %s%s%s\n", tone, mark, reset,
                    bold, c.title.toUtf8().constData(), reset,
                    c.ok && !c.warning ? dim : tone, c.detail.toUtf8().constData(), reset);
        if (!c.fix.isEmpty())
            std::printf("      %sfix:%s %s%s%s\n", bold, reset, cyan, c.fix.toUtf8().constData(), reset);
    }
    const bool warnings = std::any_of(checks.begin(), checks.end(),
                                      [](const pf::SystemCheck &c) { return c.ok && c.warning; });
    if (failing == 0)
        std::printf("\n%s%s%s\n", green, warnings ? "Everything is set up (see the note above)." : "Everything looks good.", reset);
    else
        std::printf("\n%s%d problem%s.%s Run the fix commands above, then run %sblue-messages doctor%s again.\n",
                    red, failing, failing == 1 ? "" : "s", reset, bold, reset);
    return failing == 0 ? 0 : 1;
}

int cmdStatus(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool json = hasFlag(argc, argv, "--json");

    // Fast path: query running Blue GUI over local IPC socket (<5ms, zero extra D-Bus).
    if (const auto reply = blue::ipcRequest({{"op", "status"}}, 2000)) {
        if (json) {
            std::fputs(QJsonDocument(*reply).toJson(QJsonDocument::Indented).constData(), stdout);
        } else {
            std::fprintf(stdout, "%s\n", reply->value("statusSummary").toString().toUtf8().constData());
            const QString diag = reply->value("diagnostic").toString();
            if (!diag.isEmpty())
                std::fprintf(stdout, "%s\n", diag.toUtf8().constData());
            std::fprintf(stdout, "Unread: %d  ·  Contacts: %d\n",
                         reply->value("unreadCount").toInt(),
                         reply->value("contactCount").toInt());
        }
        return 0;
    }

    blue::Backend backend;
    backend.start();

    QEventLoop loop;
    QTimer::singleShot(450, &loop, &QEventLoop::quit);
    loop.exec();

    if (json) {
        QJsonObject o;
        o["bluetoothAvailable"] = backend.bluetoothAvailable();
        o["adapterPowered"] = backend.adapterPowered();
        o["obexAvailable"] = backend.obexAvailable();
        o["classicConnected"] = backend.classicConnected();
        o["mapConnected"] = backend.mapConnected();
        o["pbapConnected"] = backend.pbapConnected();
        o["ancsConnected"] = backend.ancsConnected();
        o["groupChatsState"] = backend.groupChatsState();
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
        std::fprintf(stderr, "Usage: blue-messages send <target> <message...> [--stdin] [--json] [--timeout S]\n");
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
            std::fprintf(stderr, "blue-messages: %s\n", err.toUtf8().constData());
        }
        return 1;
    };

    if (body.isEmpty())
        return fail(QStringLiteral("Message body is empty."));

    // Fast path: if Blue GUI is running, route send through its active MAP session!
    bool reachedGui = false;
    if (const auto reply = blue::ipcRequest({{"op", "send"}, {"target", targetArg}, {"body", body}},
                                            qMax(timeoutSec * 1000, blue::kIpcSendTimeoutMs), {}, &reachedGui)) {
        const bool ok = reply->value(QStringLiteral("ok")).toBool();
        if (json) {
            std::fputs(QJsonDocument(*reply).toJson(QJsonDocument::Indented).constData(), stdout);
        } else if (ok) {
            std::fprintf(stdout, "Sent to %s\n", reply->value(QStringLiteral("title")).toString().toUtf8().constData());
        } else {
            std::fprintf(stderr, "blue-messages: %s\n", reply->value(QStringLiteral("error")).toString().toUtf8().constData());
        }
        return ok ? 0 : 1;
    }
    if (reachedGui) {
        // The open window accepted the request; sending again here could duplicate it.
        if (json)
            std::fputs("{\"ok\": false, \"status\": \"uncertain\", \"error\": \"No reply from the open Blue window; check Messages on your iPhone before retrying.\"}\n", stdout);
        else
            std::fprintf(stderr, "blue-messages: no reply from the open Blue window; check Messages on your iPhone before retrying.\n");
        return 1;
    }

    blue::Store store;
    if (!store.open(defaultDbPath()))
        return fail(QStringLiteral("Could not open local database."));

    const blue::ResolvedTarget target = blue::resolveTarget(store, targetArg, true);
    if (!target.error.isEmpty()) {
        printTargetError(target, json);
        return 1;
    }
    if (target.recipients.isEmpty())
        return fail(QStringLiteral("Conversation '%1' has no reply address.").arg(target.title));

    const QString targetAddr = store.meta(QStringLiteral("target_address"));
    const QString targetName = store.meta(QStringLiteral("target_name"));
    if (targetAddr.isEmpty())
        return fail(QStringLiteral("No iPhone paired yet. Run 'blue-messages' and pair your iPhone in Setup (S)."));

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
        std::fprintf(stderr, "blue-messages: %s (%s)\n", sendError.toUtf8().constData(), outcome.toUtf8().constData());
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

    // The open window owns the iPhone's single MAP session; ask it to sync.
    if (const auto reply = blue::ipcRequest({{"op", "sync"}, {"inbox", wantInbox}, {"contacts", wantContacts}}, 5000)) {
        if (json) {
            std::fputs(QJsonDocument(*reply).toJson(QJsonDocument::Indented).constData(), stdout);
        } else {
            std::fprintf(stdout, "%s — sync requested in open Blue window (%d contacts, %d unread)\n",
                         reply->value("statusSummary").toString().toUtf8().constData(),
                         reply->value("contacts").toInt(), reply->value("unread").toInt());
        }
        return reply->value("ok").toBool() ? 0 : 1;
    }

    blue::Backend backend;
    if (backend.targetAddress().isEmpty()) {
        std::fprintf(stderr, "blue-messages: no iPhone paired yet.\n");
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
        std::fprintf(stderr, "blue-messages: no iPhone paired yet.\n");
        return 1;
    }

    blue::BluezTransport transport;
    transport.setTargetDevice(targetAddr, targetName);
    QObject::connect(&transport, &blue::Transport::messageReceived, &app, [&](const blue::IncomingMessage &msg) {
        if (msg.fromBackfill)
            return;
        QString sender = msg.senderName;
        if (const auto c = store.findContactForAddress(blue::normalizeAddress(msg.senderAddress)))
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
        std::fprintf(stderr, "blue-messages: watching for incoming messages from %s (Ctrl+C to stop)...\n",
                     (targetName.isEmpty() ? targetAddr : targetName).toUtf8().constData());
    transport.start();
    return app.exec();
}

int cmdDraft(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const QStringList args = positionalArgs(argc, argv, 2);
    if (args.size() < 2) {
        std::fprintf(stderr, "Usage: blue-messages draft <target> <message...>\n");
        return 1;
    }
    const QString targetArg = args.first();
    const QString body = args.mid(1).join(QLatin1Char(' ')).trimmed();
    const auto reply = blue::ipcRequest({{"op", "draft"}, {"target", targetArg}, {"body", body}}, 5000);
    if (!reply) {
        std::fprintf(stderr, "blue-messages: Blue desktop window is not running — open Blue first to stage a draft.\n");
        return 1;
    }
    if (!reply->value(QStringLiteral("ok")).toBool()) {
        std::fprintf(stderr, "blue-messages: %s\n", reply->value(QStringLiteral("error")).toString().toUtf8().constData());
        return 1;
    }
    std::fprintf(stdout, "Drafted for %s\n", reply->value(QStringLiteral("title")).toString().toUtf8().constData());
    return 0;
}

int cmdMcp(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    const bool allowSend = hasFlag(argc, argv, "--allow-send");
    blue::McpServer server(defaultDbPath(), allowSend);
    return server.runStdio();
}

int cmdSkillInstall() {
    const QString dirPath = QDir::homePath() + "/.agents/skills/blue-messages";
    QDir().mkpath(dirPath);
    QFile f(dirPath + "/SKILL.md");
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        std::fprintf(stderr, "blue-messages: could not write %s/SKILL.md\n", dirPath.toUtf8().constData());
        return 1;
    }
    f.write("---\n"
            "name: blue-messages\n"
            "description: Read, search, sync, watch, and send iPhone iMessage/SMS/RCS messages over Bluetooth with the blue-messages command.\n"
            "---\n\n"
            "# Blue CLI\n\n"
            "- `blue-messages status --json` — inspect BlueZ, OBEX, MAP, PBAP, ANCS, and unread count\n"
            "- `blue-messages threads [--json] [--search Q] [--unread] [--limit N]` — list conversations\n"
            "- `blue-messages messages <target> [--json] [--limit N]` — read recent messages in a conversation (target: name, phone/email, or threadKey)\n"
            "- `blue-messages send <target> <message...> [--stdin] [--json]` — send an iMessage/SMS/RCS via paired iPhone\n"
            "- `blue-messages draft <target> <message...>` — pre-fill a draft in the running Blue window\n"
            "- `blue-messages read <target>` — mark a conversation as read\n"
            "- `blue-messages search <query> [--json] [--limit N]` — search message bodies across all conversations\n"
            "- `blue-messages contacts [--json] [--search Q] [--limit N]` — list or search synced iPhone contacts\n"
            "- `blue-messages sync [--contacts] [--inbox] [--json]` — sync inbox and/or contacts over Bluetooth\n"
            "- `blue-messages watch [--json]` — stream live incoming messages (NDJSON with `--json`)\n"
            "- `blue-messages mcp [--allow-send]` — run an MCP JSON-RPC stdio server for local AI agents\n"
            "- `blue-messages open` — launch the desktop messaging client\n");
    f.close();
    // The skill used to live in skills/blue, from before the command was renamed.
    const QString oldDir = QDir::homePath() + "/.agents/skills/blue";
    QFile oldSkill(oldDir + "/SKILL.md");
    if (oldSkill.open(QIODevice::ReadOnly) && oldSkill.readAll().contains("# Blue CLI")) {
        oldSkill.close();
        QDir(oldDir).removeRecursively();
    }
    std::fprintf(stdout, "Installed skill to %s/SKILL.md\n", dirPath.toUtf8().constData());
    return 0;
}

QString joinedText(int argc, char **argv, int from) {
    // Words after the command, skipping --flags and their values.
    static const QSet<QByteArray> valued{"--banner", "--effect"};
    QStringList words;
    for (int i = from; i < argc; ++i) {
        if (valued.contains(QByteArray(argv[i]))) { ++i; continue; }
        if (argv[i][0] == '-' && argv[i][1] == '-') continue;
        words << QString::fromLocal8Bit(argv[i]);
    }
    return words.join(' ').replace(QLatin1String("\\n"), QLatin1String("\n"));
}

int cmdRemix(int argc, char **argv) {
    const QString text = joinedText(argc, argv, 2);
    if (text.isEmpty()) {
        usage(stderr);
        return 1;
    }
    if (const char *style = optionValue(argc, argv, "--banner")) {
        std::fprintf(stdout, "%s\n", blue::textfx::banner(text, QString::fromLatin1(style)).toUtf8().constData());
        return 0;
    }
    QJsonArray arr;
    for (const auto &e : blue::textfx::effects()) {
        const QString out = blue::textfx::apply(e.id, text);
        if (hasFlag(argc, argv, "--json"))
            arr.append(QJsonObject{{"id", e.id}, {"name", e.name}, {"text", out}});
        else
            std::fprintf(stdout, "%-12s %s\n", e.name.toUtf8().constData(), out.toUtf8().constData());
    }
    if (hasFlag(argc, argv, "--json"))
        std::fprintf(stdout, "%s\n", QJsonDocument(arr).toJson(QJsonDocument::Compact).constData());
    return 0;
}

// Renders text the way iPhone Messages would show it, as a PNG (2x, like a
// Retina screen). --effect and --banner apply a remix first.
int cmdIphonePreview(int argc, char **argv) {
    if (argc < 4) {
        usage(stderr);
        return 1;
    }
    const QString outPath = QString::fromLocal8Bit(argv[2]);
    QString text = joinedText(argc, argv, 3);
    if (const char *effect = optionValue(argc, argv, "--effect"))
        text = blue::textfx::apply(QString::fromLatin1(effect), text);
    if (const char *style = optionValue(argc, argv, "--banner"))
        text = blue::textfx::banner(text, QString::fromLatin1(style));
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_SCALE_FACTOR", "2");
    QGuiApplication app(argc, argv);
    useColorEmojiFont();

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("previewText", text);
    engine.rootContext()->setContextProperty("previewDark", hasFlag(argc, argv, "--dark"));
    engine.rootContext()->setContextProperty("previewIncoming",
        hasFlag(argc, argv, "--bare") ? QString() : QStringLiteral("Hur gick det idag? 😊"));
    engine.rootContext()->setContextProperty("previewChrome", !hasFlag(argc, argv, "--bare"));
    engine.loadData(QByteArrayLiteral(
        "import QtQuick\n"
        "Window {\n"
        "  width: s.width; height: s.height; color: s.color; visible: true\n"
        "  IphoneScreen { id: s; text: previewText; dark: previewDark; incoming: previewIncoming; showChrome: previewChrome }\n"
        "}\n"), QUrl(QStringLiteral("qrc:/iphone-preview.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QEventLoop loop;
    QTimer::singleShot(200, &loop, &QEventLoop::quit);
    loop.exec();
    const QImage img = window->grabWindow();
    if (img.isNull() || !img.save(outPath)) {
        std::fprintf(stderr, "blue-messages: failed to save %s\n", outPath.toUtf8().constData());
        return 1;
    }
    std::fprintf(stdout, "Saved %s (%dx%d)\n", outPath.toUtf8().constData(), img.width(), img.height());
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
    useColorEmojiFont();
    app.setApplicationName("blue");
    app.setDesktopFileName("blue-messages");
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
        std::fprintf(stderr, "blue-messages: failed to load Main.qml\n");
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
    if (const char *zoom = optionValue(argc, argv, "--zoom"))
        backend.setUiZoom(QString::fromLatin1(zoom).toDouble());
    window->show();
    // --menu thread opens the conversation right-click menu (for checking its look).
    if (const char *menu = optionValue(argc, argv, "--menu")) {
        if (auto *popup = window->findChild<QObject *>(QStringLiteral("threadMenu"))) {
            if (std::strcmp(menu, "thread") == 0) {
                popup->setProperty("x", 60);
                popup->setProperty("y", 90);
                QMetaObject::invokeMethod(popup, "open");
            }
        }
        if (std::strcmp(menu, "rename") == 0)
            if (auto *edit = window->findChild<QObject *>(QStringLiteral("titleEdit")))
                QMetaObject::invokeMethod(edit, "begin");
    }

    // --remix TEXT [--remix-row N] [--remix-select A:B] opens Remix on that text
    // (--chip shows the floating chip instead of the panel).
    if (const char *remix = optionValue(argc, argv, "--remix")) {
        QEventLoop settle;
        QTimer::singleShot(120, &settle, &QEventLoop::quit);
        settle.exec();
        if (auto *edit = window->findChild<QObject *>(QStringLiteral("composer"))) {
            const QString t = QString::fromUtf8(remix).replace(QLatin1String("\\n"), QLatin1String("\n"));
            edit->setProperty("text", t);
            int a = 0, b = int(t.size());
            if (const char *sel = optionValue(argc, argv, "--remix-select"))
                std::sscanf(sel, "%d:%d", &a, &b);
            QMetaObject::invokeMethod(edit, "forceActiveFocus");
            QMetaObject::invokeMethod(edit, "select", Q_ARG(int, a), Q_ARG(int, b));
            if (!hasFlag(argc, argv, "--chip")) {
                QMetaObject::invokeMethod(window, "openRemix");
                if (const char *row = optionValue(argc, argv, "--remix-row"))
                    if (auto *panel = window->findChild<QObject *>(QStringLiteral("remixPanel")))
                        panel->setProperty("current", QString::fromLatin1(row).toInt());
            }
        }
    }

    QEventLoop loop;
    QTimer::singleShot(260, &loop, &QEventLoop::quit);
    loop.exec();

    const QImage img = window->grabWindow();
    if (img.isNull() || !img.save(outPath)) {
        std::fprintf(stderr, "blue-messages: failed to save screenshot to %s\n", outPath.toUtf8().constData());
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
        if (std::strcmp(cmd, "doctor") == 0)
            return cmdDoctor(argc, argv);
        if (std::strcmp(cmd, "status") == 0)
            return cmdStatus(argc, argv);
        if (std::strcmp(cmd, "threads") == 0)
            return cmdThreads(argc, argv);
        if (std::strcmp(cmd, "messages") == 0)
            return cmdMessages(argc, argv);
        if (std::strcmp(cmd, "send") == 0)
            return cmdSend(argc, argv);
        if (std::strcmp(cmd, "draft") == 0)
            return cmdDraft(argc, argv);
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
        if (std::strcmp(cmd, "mcp") == 0)
            return cmdMcp(argc, argv);
        if (std::strcmp(cmd, "screenshot") == 0)
            return cmdScreenshot(argc, argv);
        if (std::strcmp(cmd, "remix") == 0)
            return cmdRemix(argc, argv);
        if (std::strcmp(cmd, "iphone-preview") == 0)
            return cmdIphonePreview(argc, argv);
        if (std::strcmp(cmd, "skill") == 0 && argc >= 3 && std::strcmp(argv[2], "install") == 0)
            return cmdSkillInstall();
        if (std::strcmp(cmd, "open") != 0 && cmd[0] != '-') {
            std::fprintf(stderr, "blue-messages: unknown command '%s'\n\n", cmd);
            usage(stderr);
            return 1;
        }
    }

    const bool demo = hasFlag(argc, argv, "--demo");

    // One window only: if Blue is already running, bring it forward and exit
    // (before this process starts its own Bluetooth connection).
    if (!demo) {
        QCoreApplication probe(argc, argv);
        probe.setApplicationName("blue");
        QJsonObject req{{"op", "activate"}};
        const QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
        if (!token.isEmpty())
            req["activationToken"] = token;
        if (const auto reply = blue::ipcRequest(req, 2000); reply && reply->value("ok").toBool()) {
            hyprlandFocusPid(reply->value("pid").toInteger());
            return 0;
        }
    }

    QGuiApplication app(argc, argv);
    useColorEmojiFont();
    app.setApplicationName("blue");
    app.setApplicationVersion("0.2.34");
    // The Wayland app_id must match the installed .desktop file for the dock icon.
    app.setDesktopFileName(blue::platform::inFlatpak() && !qEnvironmentVariableIsEmpty("FLATPAK_ID")
                               ? qEnvironmentVariable("FLATPAK_ID") : QStringLiteral("blue-messages"));
    app.setWindowIcon(QIcon::fromTheme(app.desktopFileName()));

    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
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

    blue::IpcServer ipcServer(&backend);
    if (!demo) {
        QObject *rootObj = engine.rootObjects().first();
        QObject::connect(&ipcServer, &blue::IpcServer::draftRequested, rootObj,
                         [rootObj](const QString &key, const QString &body) {
                             QMetaObject::invokeMethod(rootObj, "applyDraft",
                                                       Q_ARG(QVariant, key),
                                                       Q_ARG(QVariant, body));
                         });
        if (auto *window = qobject_cast<QWindow *>(rootObj)) {
            QObject::connect(&ipcServer, &blue::IpcServer::activateRequested, window,
                             [window](const QString &token) {
                                 // Qt's Wayland backend uses this token for the next
                                 // activation request (xdg-activation).
                                 if (!token.isEmpty())
                                     qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
                                 if (window->visibility() == QWindow::Minimized || !window->isVisible())
                                     window->showNormal();
                                 window->raise();
                                 window->requestActivate();
                             });
        }
        ipcServer.start();
    }

    return app.exec();
}
