#pragma once

#include <QCache>
#include <QHash>
#include <QMutex>
#include <QQuickImageProvider>

namespace blue {

// Renders crisp monochrome SVGs from :/icons/<name>.svg tinted with any hex
// color via image://icon/<name>/<rrggbb>, matching Omarchy's live theme.
// Both raw SVG templates and rasterized QImages are cached in memory.
class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image), m_imageCache(256) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    QMutex m_mutex;
    QHash<QString, QByteArray> m_svgCache;
    QCache<QString, QImage> m_imageCache;
};

} // namespace blue
