// blue — iMessage, SMS and RCS over Bluetooth from your iPhone on Omarchy.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <cstdio>
#include <cstring>

#include "avatar.h"
#include "backend.h"
#include "iconprovider.h"
#include "theme.h"
#include "translator.h"

namespace {

void usage(FILE *out) {
    std::fputs("Usage:\n"
               "  blue [open] [--demo]                    open the messaging window\n"
               "  blue status [--json]                    print Bluetooth & iPhone link status\n"
               "  blue threads [--json]                   list locally stored conversations\n"
               "  blue contacts [--json]                  list synced iPhone contacts\n"
               "  blue screenshot <out.png> [--demo] [--setup] [--help-overlay] [--lang CODE] [--size WxH]\n"
               "                                          render the window offscreen to a PNG\n"
               "  blue skill install                      install the bundled agent skill\n",
               out);
}

bool hasFlag(int argc, char **argv, const char *flag) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0)
            return true;
    return false;
}

const char *optionValue(int argc, char **argv, const char *name) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], name) == 0)
            return argv[i + 1];
    return nullptr;
}

QString defaultDbPath() {
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDir.isEmpty())
        dataDir = QDir::homePath() + "/.local/share/blue";
    return dataDir + "/blue.db";
}

int cmdThreads(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("blue");
    blue::Store store;
    store.open(defaultDbPath());
    const bool json = hasFlag(argc, argv, "--json");
    const auto threads = store.listThreads();
    if (json) {
        QJsonArray arr;
        for (const auto &t : threads) {
            QJsonObject o;
            o["threadKey"] = t.threadKey;
            o["title"] = t.title;
            o["isGroup"] = t.isGroup;
            o["unreadCount"] = t.unreadCount;
            o["lastPreview"] = t.lastPreview;
            o["lastMessageMs"] = t.lastMessageMs;
            arr.append(o);
        }
        std::fputs(QJsonDocument(arr).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        for (const auto &t : threads) {
            std::fprintf(stdout, "%s\t(%d unread)\t%s\n",
                         t.title.toUtf8().constData(), t.unreadCount, t.lastPreview.toUtf8().constData());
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
    const auto contacts = store.listContacts();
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

int cmdStatus(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("blue");
    blue::Backend backend;
    backend.start();

    // Let initial async BlueZ/OBEX D-Bus replies settle briefly.
    QEventLoop loop;
    QTimer::singleShot(350, &loop, &QEventLoop::quit);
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
        std::fputs(QJsonDocument(o).toJson(QJsonDocument::Indented).constData(), stdout);
    } else {
        std::fprintf(stdout, "%s\n", backend.statusSummary().toUtf8().constData());
        if (!backend.diagnostic().isEmpty())
            std::fprintf(stdout, "%s\n", backend.diagnostic().toUtf8().constData());
    }
    return 0;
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
            "description: Inspect Bluetooth iPhone messaging status, synced contacts, and local conversations with blue.\n"
            "---\n\n"
            "# Blue CLI\n\n"
            "- `blue status --json` — inspect BlueZ, OBEX, MAP, PBAP, and ANCS state\n"
            "- `blue threads --json` — list conversations stored locally\n"
            "- `blue contacts --json` — list contacts synced from the paired iPhone\n"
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
        if (std::strcmp(cmd, "-h") == 0 || std::strcmp(cmd, "--help") == 0) {
            usage(stdout);
            return 0;
        }
        if (std::strcmp(cmd, "status") == 0)
            return cmdStatus(argc, argv);
        if (std::strcmp(cmd, "threads") == 0)
            return cmdThreads(argc, argv);
        if (std::strcmp(cmd, "contacts") == 0)
            return cmdContacts(argc, argv);
        if (std::strcmp(cmd, "screenshot") == 0)
            return cmdScreenshot(argc, argv);
        if (std::strcmp(cmd, "skill") == 0 && argc >= 3 && std::strcmp(argv[2], "install") == 0)
            return cmdSkillInstall();
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("blue");
    app.setApplicationVersion("0.1.0");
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
