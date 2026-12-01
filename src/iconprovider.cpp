#include "iconprovider.h"

#include <QFile>
#include <QMutexLocker>
#include <QPainter>
#include <QSvgRenderer>

namespace blue {

QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    const QString name = id.section('/', 0, 0);
    const QString hex = id.section('/', 1, 1);
    const QString color = (hex.size() == 6 || hex.size() == 8) ? ("#" + hex) : QStringLiteral("#ffffff");

    const int w = requestedSize.width() > 0 ? requestedSize.width() : 32;
    const int h = requestedSize.height() > 0 ? requestedSize.height() : 32;
    if (size)
        *size = QSize(w, h);

    const QString cacheKey = name + QLatin1Char('|') + color + QLatin1Char('|') +
                             QString::number(w) + QLatin1Char('x') + QString::number(h);

    QByteArray rawSvg;
    {
        QMutexLocker lock(&m_mutex);
        if (const QImage *hit = m_imageCache.object(cacheKey))
            return *hit;
        auto it = m_svgCache.constFind(name);
        if (it != m_svgCache.constEnd())
            rawSvg = it.value();
    }

    if (rawSvg.isEmpty()) {
        QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        rawSvg = file.readAll();
        QMutexLocker lock(&m_mutex);
        m_svgCache.insert(name, rawSvg);
    }

    QByteArray svg = rawSvg;
    svg.replace("currentColor", color.toUtf8());

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QSvgRenderer renderer(svg);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(0, 0, w, h));

    {
        QMutexLocker lock(&m_mutex);
        m_imageCache.insert(cacheKey, new QImage(img));
    }
    return img;
}

} // namespace blue
