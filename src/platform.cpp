#include "platform.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStandardPaths>

namespace blue::platform {

namespace {

QHash<QString, QString> readOsRelease() {
    QHash<QString, QString> out;
    for (const QString &path : {QStringLiteral("/run/host/os-release"), QStringLiteral("/run/host/etc/os-release"),
                                QStringLiteral("/etc/os-release"), QStringLiteral("/usr/lib/os-release")}) {
        // Inside Flatpak /etc/os-release describes the runtime, not the host.
        if (inFlatpak() && !path.startsWith(QLatin1String("/run/host/")))
            continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            const int eq = line.indexOf('=');
            if (eq <= 0 || line.startsWith('#'))
                continue;
            QString value = line.mid(eq + 1).trimmed();
            if (value.size() >= 2 && (value.startsWith('"') || value.startsWith('\'')))
                value = value.mid(1, value.size() - 2);
            out.insert(line.left(eq), value);
        }
        if (!out.isEmpty())
            break;
    }
    return out;
}

enum class Family { Unknown, Arch, Debian, Fedora, Suse };

Family hostFamily() {
    const QStringList ids = hostDistroIds();
    for (const QString &id : ids) {
        if (id == "arch" || id == "manjaro" || id == "endeavouros" || id == "cachyos" || id == "garuda")
            return Family::Arch;
        if (id == "debian" || id == "ubuntu" || id == "linuxmint" || id == "pop" || id == "elementary" ||
            id == "zorin" || id == "raspbian")
            return Family::Debian;
        if (id == "fedora" || id == "rhel" || id == "centos" || id == "rocky" || id == "almalinux" || id == "nobara")
            return Family::Fedora;
        if (id.startsWith("opensuse") || id == "suse" || id == "sles")
            return Family::Suse;
    }
    return Family::Unknown;
}

QString shellQuote(const QString &s) {
    QString q = s;
    q.replace('\'', QStringLiteral("'\\''"));
    return '\'' + q + '\'';
}

struct BluezConfig {
    bool readable = false;
    QString classValue;
    QString experimentalValue;
};

BluezConfig readBluezConfig() {
    BluezConfig cfg;
    QFile f(hostPath(QStringLiteral("/etc/bluetooth/main.conf")));
    if (!f.open(QIODevice::ReadOnly))
        return cfg;
    cfg.readable = true;
    QString section;
    static const QRegularExpression kv(QStringLiteral("^([A-Za-z]+)\\s*=\\s*(.*)$"));
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith(';'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            section = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        if (section != QLatin1String("General"))
            continue;
        const auto m = kv.match(line);
        if (!m.hasMatch())
            continue;
        if (m.captured(1) == QLatin1String("Class"))
            cfg.classValue = m.captured(2).trimmed();
        else if (m.captured(1) == QLatin1String("Experimental"))
            cfg.experimentalValue = m.captured(2).trimmed();
    }
    return cfg;
}

} // namespace

bool inFlatpak() {
    static const bool v = QFileInfo::exists(QStringLiteral("/.flatpak-info")) || !qEnvironmentVariableIsEmpty("FLATPAK_ID");
    return v;
}

QStringList hostDistroIds() {
    const auto os = readOsRelease();
    QStringList ids;
    if (!os.value("ID").isEmpty())
        ids << os.value("ID").toLower();
    for (const QString &like : os.value("ID_LIKE").split(' ', Qt::SkipEmptyParts))
        ids << like.toLower();
    return ids;
}

QString hostDistroName() {
    const auto os = readOsRelease();
    return os.value("PRETTY_NAME", os.value("NAME"));
}

QString obexPackageName() {
    switch (hostFamily()) {
    case Family::Arch: return QStringLiteral("bluez-obex");
    case Family::Debian:
    case Family::Fedora:
    case Family::Suse: return QStringLiteral("bluez-obexd");
    case Family::Unknown: break;
    }
    return QStringLiteral("bluez-obex / bluez-obexd");
}

QString installCommandForObex() {
    switch (hostFamily()) {
    case Family::Arch: return QStringLiteral("sudo pacman -S --needed bluez-obex");
    case Family::Debian: return QStringLiteral("sudo apt install bluez-obexd");
    case Family::Fedora: return QStringLiteral("sudo dnf install bluez-obexd");
    case Family::Suse: return QStringLiteral("sudo zypper install bluez-obexd");
    case Family::Unknown: break;
    }
    return {};
}

QString sharedRuntimeDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty())
        base = QDir::tempPath();
    if (inFlatpak()) {
        // Flatpak shares exactly $XDG_RUNTIME_DIR/app/$FLATPAK_ID with the host,
        // at the same path, so obexd outside the sandbox can reach our files.
        const QString id = qEnvironmentVariable("FLATPAK_ID");
        if (!id.isEmpty())
            base += QStringLiteral("/app/") + id;
    }
    QDir dir(base + QStringLiteral("/blue"));
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QFile::setPermissions(dir.absolutePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return dir.absolutePath();
}

QString hostPath(const QString &absolutePath) {
    if (!inFlatpak())
        return absolutePath;
    if (absolutePath.startsWith(QLatin1String("/etc/")))
        return QStringLiteral("/run/host") + absolutePath;
    return absolutePath;
}

QString bluezConfigFixCommand() {
    // Upstream main.conf (Arch, Debian, Ubuntu, Fedora…) ships both keys
    // commented out in [General]; uncomment and set them.
    return QStringLiteral(
        "sudo sed -i -E 's/^[#[:space:]]*Class[[:space:]]*=.*/Class = 0x240408/; "
        "s/^[#[:space:]]*Experimental[[:space:]]*=.*/Experimental = true/' /etc/bluetooth/main.conf "
        "&& sudo systemctl restart bluetooth");
}

namespace {
// Same as bluezConfigFixCommand() but also covers a missing file or keys.
QString bluezConfigFixFor(const QString &path, bool exists, bool hasClassLine, bool hasExpLine) {
    if (!exists)
        return QStringLiteral("printf '[General]\\nClass = 0x240408\\nExperimental = true\\n' | sudo tee %1 "
                              "&& sudo systemctl restart bluetooth").arg(path);
    if (hasClassLine && hasExpLine)
        return bluezConfigFixCommand();
    QStringList exprs;
    if (hasClassLine)
        exprs << QStringLiteral("s/^[#[:space:]]*Class[[:space:]]*=.*/Class = 0x240408/");
    if (hasExpLine)
        exprs << QStringLiteral("s/^[#[:space:]]*Experimental[[:space:]]*=.*/Experimental = true/");
    QStringList adds;
    if (!hasClassLine)
        adds << QStringLiteral("Class = 0x240408");
    if (!hasExpLine)
        adds << QStringLiteral("Experimental = true");
    exprs << QStringLiteral("/^\\[General\\]/a %1").arg(adds.join(QStringLiteral("\\n")));
    return QStringLiteral("sudo sed -i -E '%1' %2 && sudo systemctl restart bluetooth")
        .arg(exprs.join(QStringLiteral("; ")), path);
}

bool fileHasKeyLine(const QString &path, const QString &key) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QRegularExpression re(QStringLiteral("^[#\\s]*%1\\s*=").arg(key), QRegularExpression::MultilineOption);
    return re.match(QString::fromUtf8(f.readAll())).hasMatch();
}
} // namespace

QVector<SystemCheck> runSystemChecks() {
    QVector<SystemCheck> checks;

    // 1. BlueZ daemon.
    QDBusConnection sys = QDBusConnection::systemBus();
    const bool bluezUp = sys.isConnected() && sys.interface() &&
                         sys.interface()->isServiceRegistered(QStringLiteral("org.bluez")).value();
    checks.append({QStringLiteral("bluez"), QObject::tr("Bluetooth service (BlueZ)"), bluezUp, false,
                   bluezUp ? QObject::tr("Running") : QObject::tr("Not running"),
                   bluezUp ? QString() : QStringLiteral("sudo systemctl enable --now bluetooth")});

    // 2. Adapter present & powered.
    bool hasAdapter = false;
    bool powered = false;
    if (bluezUp) {
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.bluez"), QStringLiteral("/"),
                                                           QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                                           QStringLiteral("GetManagedObjects"));
        const QDBusMessage reply = sys.call(call, QDBus::Block, 3000);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
            arg.beginMap();
            while (!arg.atEnd()) {
                QDBusObjectPath path;
                QMap<QString, QVariantMap> ifaces;
                arg.beginMapEntry();
                arg >> path >> ifaces;
                arg.endMapEntry();
                if (ifaces.contains(QStringLiteral("org.bluez.Adapter1"))) {
                    hasAdapter = true;
                    powered = powered || ifaces.value(QStringLiteral("org.bluez.Adapter1")).value("Powered").toBool();
                }
            }
            arg.endMap();
        }
    }
    if (bluezUp) {
        const bool ok = hasAdapter && powered;
        checks.append({QStringLiteral("adapter"), QObject::tr("Bluetooth adapter"), ok, false,
                       !hasAdapter ? QObject::tr("No Bluetooth adapter found")
                                   : powered ? QObject::tr("Powered on") : QObject::tr("Powered off"),
                       !hasAdapter ? QObject::tr("Plug in or enable a Bluetooth adapter.")
                                   : powered ? QString() : QStringLiteral("bluetoothctl power on")});
    }

    // 3. OBEX daemon (MAP messages + PBAP contacts).
    QDBusConnection session = QDBusConnection::sessionBus();
    bool obex = false;
    if (session.isConnected() && session.interface()) {
        const QString name = QStringLiteral("org.bluez.obex");
        obex = session.interface()->isServiceRegistered(name).value();
        if (!obex) {
            const auto activatable = session.interface()->activatableServiceNames();
            obex = activatable.isValid() && activatable.value().contains(name);
        }
    }
    if (!obex) {
        for (const char *p : {"/usr/lib/bluetooth/obexd", "/usr/libexec/bluetooth/obexd", "/usr/lib/bluez/obexd"})
            obex = obex || QFileInfo::exists(QString::fromLatin1(p));
    }
    {
        QString fix = installCommandForObex();
        if (fix.isEmpty())
            fix = QObject::tr("Install your distribution's BlueZ OBEX package (%1).").arg(obexPackageName());
        checks.append({QStringLiteral("obex"), QObject::tr("Bluetooth OBEX service (messages & contacts)"), obex, false,
                       obex ? QObject::tr("Available") : QObject::tr("Not installed"),
                       obex ? QString() : fix});
    }

    // 4. BlueZ settings iOS needs to offer Messages and notifications.
    const BluezConfig cfg = readBluezConfig();
    if (!cfg.readable) {
        const bool missingFile = !inFlatpak();
        checks.append({QStringLiteral("bluez-config"), QObject::tr("BlueZ settings for iPhone"), false, !missingFile,
                       missingFile ? QObject::tr("/etc/bluetooth/main.conf does not exist")
                                   : QObject::tr("Cannot read /etc/bluetooth/main.conf from the Flatpak sandbox"),
                       missingFile ? bluezConfigFixFor(QStringLiteral("/etc/bluetooth/main.conf"), false, false, false)
                                   : bluezConfigFixCommand()});
    } else {
        bool classOk = false;
        const uint cls = cfg.classValue.toUInt(&classOk, 16);
        classOk = classOk && (cls & 0x240408u) == 0x240408u;
        const bool expOk = cfg.experimentalValue.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
        QStringList missing;
        if (!classOk)
            missing << QStringLiteral("Class = 0x240408");
        if (!expOk)
            missing << QStringLiteral("Experimental = true");
        const bool ok = missing.isEmpty();
        const QString conf = hostPath(QStringLiteral("/etc/bluetooth/main.conf"));
        checks.append({QStringLiteral("bluez-config"), QObject::tr("BlueZ settings for iPhone"), ok, false,
                       ok ? QObject::tr("Class and Experimental are set")
                          : QObject::tr("Not set in /etc/bluetooth/main.conf: %1 (needed for group chat names and notifications)")
                                .arg(missing.join(QStringLiteral(", "))),
                       ok ? QString()
                          : bluezConfigFixFor(QStringLiteral("/etc/bluetooth/main.conf"), true,
                                              fileHasKeyLine(conf, QStringLiteral("Class")),
                                              fileHasKeyLine(conf, QStringLiteral("Experimental")))});
    }

    return checks;
}

} // namespace blue::platform
