#pragma once

#include <QCache>
#include <QColor>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QRectF>
#include <QSet>
#include <QString>

namespace blue {

// Generates deterministic, Soffa-inspired frozen-smoke-with-grain avatars and
// manages user-uploaded custom profile photos (plus cached PNGs for desktop
// notifications).
class AvatarManager {
public:
    explicit AvatarManager(const QString &dataDir = {});

    // Returns true if the given thread/contact key has a custom uploaded photo.
    bool hasCustomAvatar(const QString &key) const;
    // Returns true if the key has either an uploaded photo or a randomized smoke seed.
    bool hasCustomOverride(const QString &key) const;

    // Imports an image file, crops (using normalized [0..1] rect if valid, else
    // center-square) & scales it to 256x256, and stores it under the user's blue
    // data directory. Returns false on error.
    bool setCustomAvatar(const QString &key,
                         const QString &sourceImagePath,
                         QString *errorOut = nullptr,
                         const QRectF &normalizedCrop = {});
    // Generates and persists a fresh random frozen-smoke seed for this key
    // (removing any uploaded photo so the new smoke displays immediately).
    bool randomizeSmokeAvatar(const QString &key);
    bool clearCustomAvatar(const QString &key);

    // Renders a circular avatar (custom photo if present, otherwise deterministic
    // frozen-smoke-with-grain). When drawInitials is true and no custom photo
    // exists, crisp initials are drawn centered on the smoke (used for desktop
    // notification icons).
    QImage renderAvatar(const QString &key, int sizePx, const QString &initials = {}, bool drawInitials = false);

    // Ensures a 128x128 circular PNG exists on disk and returns its path for
    // org.freedesktop.Notifications image-path hints.
    QString notificationIconPath(const QString &key, const QString &initials);

    // Samples up to 6 most-saturated RGB triples from the contact's current avatar
    // (custom photo or frozen smoke) for particle/poof animations.
    QVector<QColor> sampleColors(const QString &key);

    static QImage generateFrozenSmoke(const QString &seedKey, int sizePx, bool circularMask = true);
    static QString keyHash(const QString &key);

private:
    QString customPathFor(const QString &key) const;
    QString seedPathFor(const QString &key) const;
    QString notifPathFor(const QString &key) const;
    void evictCacheFor(const QString &key);

    QString m_customDir;
    QString m_cacheDir;
    mutable QMutex m_mutex;
    QCache<QString, QImage> m_memCache;
    QSet<QString> m_customHashes;
    QSet<QString> m_seedHashes;
    QHash<QString, QString> m_seedValues;
};

// QML image provider: image://avatar/<percent-encoded-key>?v=<version>
class AvatarProvider : public QQuickImageProvider {
public:
    explicit AvatarProvider(AvatarManager *manager)
        : QQuickImageProvider(QQuickImageProvider::Image), m_manager(manager) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    AvatarManager *m_manager = nullptr;
};

} // namespace blue
