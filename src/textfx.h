#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Text effects for the composer: Unicode tricks that survive the trip to an
// iPhone (its system font and fallbacks cover every character used here).
namespace blue::textfx {

struct Effect {
    QString id;
    QString name;
};

// The ten effects, in menu order.
QVector<Effect> effects();

// Applies effect `id` to `text`. Unknown ids return the text unchanged.
// Deterministic: the same input always gives the same output (also Glitch),
// so a preview is exactly what gets inserted.
QString apply(const QString &id, const QString &text);

struct BannerStyle {
    QString id;
    QString name;
    QString swatch; // one character that shows the style in the menu
};

// Big-letter styles. iPhone Messages uses a proportional font, so classic
// ASCII art falls apart there; these use characters that all have the same
// width on an iPhone: emoji squares, or Braille cells.
QVector<BannerStyle> bannerStyles();

// Renders `text` as big letters in `style`. Lines are packed to fit an iPhone
// message bubble (`maxColumns` emoji, or Braille cells, per line; 0 = default).
QString banner(const QString &text, const QString &style, int maxColumns = 0);

} // namespace blue::textfx
