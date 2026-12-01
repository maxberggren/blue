#include "portalfilepicker.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QUrl>
#include <QUuid>

namespace blue {

void PortalFilePicker::pickImage(const QString &contextKey, const QString &title) {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit failed(tr("Session D-Bus is not available for the file chooser."));
        return;
    }

    if (!m_activeRequestPath.isEmpty()) {
        bus.disconnect("org.freedesktop.portal.Desktop", m_activeRequestPath,
                       "org.freedesktop.portal.Request", "Response",
                       this, SLOT(onPortalResponse(uint,QVariantMap)));
        m_activeRequestPath.clear();
    }

    m_activeContextKey = contextKey;
    const QString token = QStringLiteral("blue_%1").arg(QUuid::createUuid().toString(QUuid::Id128));

    QVariantMap options;
    options.insert(QStringLiteral("handle_token"), token);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("accept_label"), tr("Use Photo"));

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"),
        QStringLiteral("OpenFile"));
    call << QString() << title << options;

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        if (reply.isError()) {
            emit failed(tr("Could not open file chooser: %1").arg(reply.error().message()));
            return;
        }
        m_activeRequestPath = reply.value().path();
        QDBusConnection::sessionBus().connect(
            QStringLiteral("org.freedesktop.portal.Desktop"),
            m_activeRequestPath,
            QStringLiteral("org.freedesktop.portal.Request"),
            QStringLiteral("Response"),
            this,
            SLOT(onPortalResponse(uint,QVariantMap)));
    });
}

void PortalFilePicker::onPortalResponse(uint response, const QVariantMap &results) {
    if (!m_activeRequestPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            QStringLiteral("org.freedesktop.portal.Desktop"),
            m_activeRequestPath,
            QStringLiteral("org.freedesktop.portal.Request"),
            QStringLiteral("Response"),
            this,
            SLOT(onPortalResponse(uint,QVariantMap)));
        m_activeRequestPath.clear();
    }
    if (response != 0)
        return; // User cancelled.
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty())
        return;
    const QString localPath = QUrl(uris.first()).toLocalFile();
    if (!localPath.isEmpty())
        emit imagePicked(m_activeContextKey, localPath);
}

} // namespace blue
