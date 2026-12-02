#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Distro / packaging awareness so Blue runs the same on Arch, Debian, Ubuntu,
// Fedora, openSUSE… natively or as a Flatpak.
namespace blue::platform {

bool inFlatpak();

// os-release ID plus ID_LIKE ("ubuntu", "debian", …) of the host system,
// read from /run/host/os-release inside Flatpak.
QStringList hostDistroIds();
QString hostDistroName();

// "sudo apt install bluez-obexd" etc. for the host's package manager, or an
// empty string when the distro is unknown.
QString installCommandForObex();
QString obexPackageName();

// A directory that both Blue and the host's obexd can read and write:
// $XDG_RUNTIME_DIR/blue natively, $XDG_RUNTIME_DIR/app/<id>/blue in Flatpak
// (the only runtime path shared with the host). Created 0700.
QString sharedRuntimeDir();

// Host file path as visible from Blue (/etc/… natively, /run/host/etc/… in
// Flatpak with --filesystem=host-etc).
QString hostPath(const QString &absolutePath);

// One-shot shell snippet that makes BlueZ advertise what iOS needs for
// Messages/notifications: Class = 0x240408 and Experimental = true in
// /etc/bluetooth/main.conf, then restarts bluetoothd.
QString bluezConfigFixCommand();

struct SystemCheck {
    QString id;        // stable key: bluez, adapter, obex, bluez-config, iphone
    QString title;     // short human label
    bool ok = false;
    bool warning = false; // not fatal, e.g. cannot verify inside Flatpak
    QString detail;    // what was found
    QString fix;       // copy-paste command or instruction, empty when ok
};

// Checks the host for everything Blue needs. Synchronous; keep off hot paths.
QVector<SystemCheck> runSystemChecks();

} // namespace blue::platform
