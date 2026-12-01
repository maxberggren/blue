#pragma once

#include <QQuickImageProvider>

namespace blue {

// Renders crisp monochrome SVGs from :/icons/<name>.svg tinted with any hex
// color via image://icon/<name>/<rrggbb>, matching Omarchy's live theme.
class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

} // namespace blue
