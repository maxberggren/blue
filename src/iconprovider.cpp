#include "iconprovider.h"

#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

namespace blue {

QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    const QString name = id.section('/', 0, 0);
    const QString hex = id.section('/', 1, 1);
    const QString color = (hex.size() == 6 || hex.size() == 8) ? ("#" + hex) : QStringLiteral("#ffffff");

    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.toUtf8());

    const int w = requestedSize.width() > 0 ? requestedSize.width() : 32;
    const int h = requestedSize.height() > 0 ? requestedSize.height() : 32;
    if (size)
        *size = QSize(w, h);

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QSvgRenderer renderer(svg);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(0, 0, w, h));
    return img;
}

} // namespace blue
