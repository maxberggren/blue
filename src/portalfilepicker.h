#pragma once

#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace blue {

// Opens an image file via org.freedesktop.portal.FileChooser over session D-Bus
// (never QFileDialog), matching Omarchy desktop conventions.
class PortalFilePicker : public QObject {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr) : QObject(parent) {}

    void pickImage(const QString &contextKey, const QString &title);

signals:
    void imagePicked(const QString &contextKey, const QString &localPath);
    void failed(const QString &error);

private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

private:
    QString m_activeRequestPath;
    QString m_activeContextKey;
};

} // namespace blue
