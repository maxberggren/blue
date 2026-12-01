#include "avatar.h"
#include "protocol.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace blue {

namespace {

// Deterministic FNV-1a + Murmur-style PRNG matching Soffa's per-person smoke(u).
struct SeededRng {
    quint32 state = 2166136261u;

    explicit SeededRng(const QString &seed) {
        const QByteArray bytes = seed.toUtf8();
        for (unsigned char c : bytes)
            state = (state ^ c) * 16777619u;
    }

    double pick(double lo, double hi) {
        state = (state ^ (state >> 15)) * 2246822519u;
        return lo + double(state % 10000u) / 10000.0 * (hi - lo);
    }
};

struct RgbF {
    double r = 0, g = 0, b = 0;
};

RgbF hslToRgb(double hDeg, double sPct, double lPct) {
    const double h = std::fmod(std::fmod(hDeg, 360.0) + 360.0, 360.0) / 360.0;
    const double s = std::clamp(sPct / 100.0, 0.0, 1.0);
    const double l = std::clamp(lPct / 100.0, 0.0, 1.0);
    auto hue2rgb = [](double p, double q, double t) {
        if (t < 0.0) t += 1.0;
        if (t > 1.0) t -= 1.0;
        if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
        if (t < 1.0 / 2.0) return q;
        if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
        return p;
    };
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    const double p = 2.0 * l - q;
    return {hue2rgb(p, q, h + 1.0 / 3.0), hue2rgb(p, q, h), hue2rgb(p, q, h - 1.0 / 3.0)};
}

RgbF lerpRgb(const RgbF &a, const RgbF &b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline double hash2D(int ix, int iy, quint32 seed) {
    quint32 h = quint32(ix) * 374761393u + quint32(iy) * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xFFFFu) / 65535.0;
}

double valueNoise(double x, double y, quint32 seed) {
    const int ix = int(std::floor(x));
    const int iy = int(std::floor(y));
    const double fx = x - ix;
    const double fy = y - iy;
    const double ux = fx * fx * (3.0 - 2.0 * fx);
    const double uy = fy * fy * (3.0 - 2.0 * fy);

    const double a = hash2D(ix, iy, seed);
    const double b = hash2D(ix + 1, iy, seed);
    const double c = hash2D(ix, iy + 1, seed);
    const double d = hash2D(ix + 1, iy + 1, seed);
    return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
}

double fbm(double x, double y, quint32 seed) {
    double v = 0.0;
    double amp = 0.52;
    double freq = 1.0;
    for (int i = 0; i < 4; ++i) {
        v += amp * valueNoise(x * freq, y * freq, seed + quint32(i * 97));
        freq *= 2.03;
        amp *= 0.5;
    }
    return v;
}

QImage centerCropSquare(const QImage &src, int sizePx) {
    if (src.isNull())
        return {};
    const int side = qMin(src.width(), src.height());
    const int ox = (src.width() - side) / 2;
    const int oy = (src.height() - side) / 2;
    return src.copy(ox, oy, side, side).scaled(sizePx, sizePx, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
}

QImage applyCircularMask(const QImage &src) {
    QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, src.width(), src.height()));
    p.setClipPath(clip);
    p.drawImage(0, 0, src);

    // Subtle specular glass edge to separate dark smoke from dark Omarchy surfaces.
    p.setClipping(false);
    p.setPen(QPen(QColor(255, 255, 255, 34), qMax(1.0, src.width() / 48.0)));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(0.5, 0.5, src.width() - 1.0, src.height() - 1.0));
    return out;
}

QString canonicalAvatarKey(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};
    if (trimmed.startsWith(QStringLiteral("group:")) ||
        trimmed.startsWith(QStringLiteral("contact:")) ||
        trimmed.startsWith(QStringLiteral("seed:")))
        return trimmed;
    const QString inner = trimmed.startsWith(QStringLiteral("addr:")) ? trimmed.mid(5) : trimmed;
    const QString norm = normalizeAddress(inner);
    return norm.isEmpty() ? trimmed : (QStringLiteral("addr:") + norm);
}

} // namespace

AvatarManager::AvatarManager(const QString &dataDir) {
    QString base = dataDir;
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty())
            base = QDir::homePath() + "/.local/share/blue";
    }
    m_customDir = base + "/avatars";
    QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheBase.isEmpty())
        cacheBase = QDir::homePath() + "/.cache/blue";
    m_cacheDir = cacheBase + "/avatars";

    QDir().mkpath(m_customDir);
    QDir().mkpath(m_cacheDir);
    QFile::setPermissions(m_customDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile::setPermissions(m_cacheDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

QString AvatarManager::keyHash(const QString &key) {
    const QString canonical = canonicalAvatarKey(key);
    return QString::fromLatin1(QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
}

QString AvatarManager::customPathFor(const QString &key) const {
    return m_customDir + "/" + keyHash(key) + ".png";
}

QString AvatarManager::seedPathFor(const QString &key) const {
    return m_customDir + "/" + keyHash(key) + ".seed";
}

QString AvatarManager::notifPathFor(const QString &key) const {
    return m_cacheDir + "/notif-" + keyHash(key) + ".png";
}

bool AvatarManager::hasCustomAvatar(const QString &key) const {
    if (key.isEmpty())
        return false;
    return QFileInfo::exists(customPathFor(key));
}

bool AvatarManager::hasCustomOverride(const QString &key) const {
    if (key.isEmpty())
        return false;
    return QFileInfo::exists(customPathFor(key)) || QFileInfo::exists(seedPathFor(key));
}

bool AvatarManager::setCustomAvatar(const QString &key,
                                    const QString &sourceImagePath,
                                    QString *errorOut,
                                    const QRectF &normalizedCrop) {
    if (key.isEmpty() || sourceImagePath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid conversation or image path.");
        return false;
    }

    QImageReader reader(sourceImagePath);
    reader.setAutoTransform(true);
    const QImage loaded = reader.read();
    if (loaded.isNull()) {
        if (errorOut) *errorOut = QStringLiteral("Could not read image: %1").arg(reader.errorString());
        return false;
    }

    QImage cropped;
    if (normalizedCrop.isValid() && normalizedCrop.width() > 0.001 && normalizedCrop.height() > 0.001) {
        const int w = loaded.width();
        const int h = loaded.height();
        int x = std::clamp(int(std::lround(normalizedCrop.x() * w)), 0, qMax(0, w - 1));
        int y = std::clamp(int(std::lround(normalizedCrop.y() * h)), 0, qMax(0, h - 1));
        int cw = std::clamp(int(std::lround(normalizedCrop.width() * w)), 1, w - x);
        int ch = std::clamp(int(std::lround(normalizedCrop.height() * h)), 1, h - y);
        cropped = centerCropSquare(loaded.copy(x, y, cw, ch), 256);
    } else {
        cropped = centerCropSquare(loaded, 256);
    }
    const QString dest = customPathFor(key);
    const QString tmp = dest + ".tmp";
    if (!cropped.save(tmp, "PNG")) {
        if (errorOut) *errorOut = QStringLiteral("Could not save profile picture.");
        return false;
    }
    QFile::setPermissions(tmp, QFile::ReadOwner | QFile::WriteOwner);
    QFile::remove(dest);
    if (!QFile::rename(tmp, dest)) {
        QFile::remove(tmp);
        if (errorOut) *errorOut = QStringLiteral("Could not finalize profile picture.");
        return false;
    }

    QFile::remove(notifPathFor(key));
    QMutexLocker lock(&m_mutex);
    m_memCache.clear();
    return true;
}

bool AvatarManager::randomizeSmokeAvatar(const QString &key) {
    if (key.isEmpty())
        return false;
    const QString path = seedPathFor(key);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray seed = ("seed:" + QUuid::createUuid().toString(QUuid::WithoutBraces)).toUtf8();
    f.write(seed);
    f.close();
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    QFile::remove(customPathFor(key));
    QFile::remove(notifPathFor(key));
    QMutexLocker lock(&m_mutex);
    m_memCache.clear();
    return true;
}

bool AvatarManager::clearCustomAvatar(const QString &key) {
    if (key.isEmpty())
        return false;
    const bool removedPng = QFile::remove(customPathFor(key));
    const bool removedSeed = QFile::remove(seedPathFor(key));
    QFile::remove(notifPathFor(key));
    QMutexLocker lock(&m_mutex);
    m_memCache.clear();
    return removedPng || removedSeed;
}

QImage AvatarManager::generateFrozenSmoke(const QString &seedKey, int sizePx, bool circularMask) {
    const int s = std::clamp(sizePx, 32, 256);
    const QString canonical = canonicalAvatarKey(seedKey);
    SeededRng rng(canonical.isEmpty() ? QStringLiteral("blue-default") : canonical);

    // Soffa-inspired 4-color per-person palette: rich, moody, non-neon hues +
    // one distant accent streak.
    const double baseHue = rng.pick(0.0, 360.0);
    const double side = rng.pick(0.0, 1.0) < 0.5 ? 1.0 : -1.0;
    const double h2 = baseHue + side * rng.pick(28.0, 135.0);
    const double h3 = baseHue - side * rng.pick(55.0, 175.0);
    const double h4 = baseHue + side * rng.pick(150.0, 210.0);

    const RgbF c1 = hslToRgb(baseHue, rng.pick(52.0, 72.0), rng.pick(46.0, 56.0));
    const RgbF c2 = hslToRgb(h2, rng.pick(44.0, 64.0), rng.pick(60.0, 72.0));
    const RgbF c3 = hslToRgb(h3, rng.pick(46.0, 68.0), rng.pick(22.0, 34.0));
    const RgbF c4 = hslToRgb(h4, rng.pick(72.0, 88.0), rng.pick(58.0, 68.0));

    const double angle = rng.pick(-3.14159, 3.14159);
    const double streakAngle = rng.pick(-3.14159, 3.14159);
    const double streakOffset = rng.pick(-0.28, 0.28);
    const double ox = rng.pick(0.0, 20.0);
    const double oy = rng.pick(0.0, 20.0);
    const quint32 noiseSeed = quint32(rng.pick(1.0, 9999.0));

    const double cosA = std::cos(angle);
    const double sinA = std::sin(angle);
    const double cosS = std::cos(streakAngle);
    const double sinS = std::sin(streakAngle);

    QImage img(s, s, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < s; ++y) {
        auto *scan = reinterpret_cast<QRgb *>(img.scanLine(y));
        const double ny = (double(y) / double(s) - 0.5) * 2.0;
        for (int x = 0; x < s; ++x) {
            const double nx = (double(x) / double(s) - 0.5) * 2.0;

            // Rotate coordinates per person so wisps flow along a unique axis.
            const double rx = nx * cosA - ny * sinA;
            const double ry = nx * sinA + ny * cosA;

            // Domain-warped fBM creates silky, frozen-smoke tendrils.
            const double wx = fbm(rx * 1.45 + ox, ry * 1.45 + oy, noiseSeed);
            const double wy = fbm(rx * 1.45 + ox + 5.2, ry * 1.45 + oy + 1.3, noiseSeed + 17u);
            const double wisp = fbm(rx * 1.65 + (wx - 0.5) * 1.85 + ox,
                                    ry * 1.65 + (wy - 0.5) * 1.85 + oy,
                                    noiseSeed + 41u);

            // Base blend: deep shadow c3 -> main body c1 -> luminous wisp c2.
            RgbF col = lerpRgb(c3, c1, std::clamp(wisp * 1.45, 0.0, 1.0));
            const double hiMask = std::clamp((wisp - 0.48) * 2.2, 0.0, 1.0);
            col = lerpRgb(col, c2, hiMask * 0.82);

            // Distant-hue accent streak (Soffa's s4 wisp) warped softly by smoke.
            const double sx = nx * cosS - ny * sinS;
            const double sy = nx * sinS + ny * cosS + (wx - 0.5) * 0.45 - streakOffset;
            const double streak = std::exp(-(sy * sy) * 14.0) * std::exp(-(sx * sx) * 1.6);
            col = lerpRgb(col, c4, std::clamp(streak * 0.62, 0.0, 0.68));

            // Gentle vignette for depth + readability of centered initials.
            const double r2 = nx * nx + ny * ny;
            const double vig = 1.0 - std::clamp(r2 * 0.20, 0.0, 0.24);

            // Crisp monochrome film grain overlay.
            const double grain = (hash2D(x, y, noiseSeed + 313u) - 0.5) * 0.13;

            const int ri = std::clamp(int((col.r * vig + grain) * 255.0), 0, 255);
            const int gi = std::clamp(int((col.g * vig + grain) * 255.0), 0, 255);
            const int bi = std::clamp(int((col.b * vig + grain) * 255.0), 0, 255);
            scan[x] = qRgba(ri, gi, bi, 255);
        }
    }

    return circularMask ? applyCircularMask(img) : img;
}

QImage AvatarManager::renderAvatar(const QString &key, int sizePx, const QString &initials, bool drawInitials) {
    const int s = std::clamp(sizePx, 32, 256);
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4").arg(key).arg(s).arg(initials).arg(drawInitials ? 1 : 0);

    {
        QMutexLocker lock(&m_mutex);
        if (m_memCache.contains(cacheKey))
            return m_memCache.value(cacheKey);
    }

    QImage out;
    const QString customPath = customPathFor(key);
    if (QFileInfo::exists(customPath)) {
        QImage custom(customPath);
        if (!custom.isNull())
            out = applyCircularMask(centerCropSquare(custom, s));
    }

    if (out.isNull()) {
        QString smokeSeed = key;
        const QString sp = seedPathFor(key);
        if (QFileInfo::exists(sp)) {
            QFile sf(sp);
            if (sf.open(QIODevice::ReadOnly)) {
                const QString saved = QString::fromUtf8(sf.readAll()).trimmed();
                if (!saved.isEmpty())
                    smokeSeed = saved;
            }
        }
        out = generateFrozenSmoke(smokeSeed, s, true);
        if (drawInitials && !initials.isEmpty()) {
            QPainter p(&out);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            QFont f;
            f.setPixelSize(int(s * 0.37));
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            // Soft shadow behind crisp white initials so every smoke palette reads cleanly.
            p.setPen(QColor(0, 0, 0, 110));
            p.drawText(QRect(0, 1, s, s), Qt::AlignCenter, initials);
            p.setPen(QColor(255, 255, 255, 242));
            p.drawText(QRect(0, 0, s, s), Qt::AlignCenter, initials);
        }
    }

    QMutexLocker lock(&m_mutex);
    if (m_memCache.size() > 160)
        m_memCache.clear();
    m_memCache.insert(cacheKey, out);
    return out;
}

QString AvatarManager::notificationIconPath(const QString &key, const QString &initials) {
    const QString path = notifPathFor(key);
    if (QFileInfo::exists(path))
        return path;
    const QImage img = renderAvatar(key, 128, initials, true);
    if (!img.isNull() && img.save(path, "PNG")) {
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        return path;
    }
    return {};
}

QVector<QColor> AvatarManager::sampleColors(const QString &key) {
    QVector<QColor> fallback = { QColor(214, 190, 160), QColor(168, 120, 96), QColor(120, 112, 128) };
    if (key.isEmpty())
        return fallback;
    const QImage img = renderAvatar(key, 32, {}, false).scaled(4, 4, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if (img.isNull())
        return fallback;
    QVector<QColor> cols;
    cols.reserve(16);
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() > 40)
                cols.append(c);
        }
    }
    if (cols.isEmpty())
        return fallback;
    std::sort(cols.begin(), cols.end(), [](const QColor &a, const QColor &b) {
        const int satA = qMax(a.red(), qMax(a.green(), a.blue())) - qMin(a.red(), qMin(a.green(), a.blue()));
        const int satB = qMax(b.red(), qMax(b.green(), b.blue())) - qMin(b.red(), qMin(b.green(), b.blue()));
        return satA > satB;
    });
    if (cols.size() > 6)
        cols.resize(6);
    return cols;
}

QImage AvatarProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    if (!m_manager)
        return {};
    const QString rawKey = id.section('?', 0, 0);
    const QString key = QUrl::fromPercentEncoding(rawKey.toUtf8());
    const int s = requestedSize.width() > 0 ? requestedSize.width() : 72;
    if (size)
        *size = QSize(s, s);
    return m_manager->renderAvatar(key, s, {}, false);
}

} // namespace blue
