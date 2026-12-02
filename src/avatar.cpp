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

double relLuminance(const RgbF &c) {
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b);
}

// HSL colour, darkened until white initials on it stay readable. Yellows and
// greens are much brighter than blues at the same HSL lightness.
RgbF readableHsl(double hDeg, double sPct, double lPct, double maxLuminance) {
    RgbF c = hslToRgb(hDeg, sPct, lPct);
    while (relLuminance(c) > maxLuminance && lPct > 10.0) {
        lPct -= 1.5;
        c = hslToRgb(hDeg, sPct, lPct);
    }
    return c;
}

RgbF lerpRgb(const RgbF &a, const RgbF &b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

inline float hash2Df(int ix, int iy, quint32 seed) {
    quint32 h = quint32(ix) * 374761393u + quint32(iy) * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFFu) * (1.0f / 65535.0f);
}

inline int fastFloor(float x) {
    const int i = int(x);
    return x < float(i) ? i - 1 : i;
}

float valueNoiseF(float x, float y, quint32 seed) {
    const int ix = fastFloor(x);
    const int iy = fastFloor(y);
    const float fx = x - float(ix);
    const float fy = y - float(iy);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);

    const float a = hash2Df(ix, iy, seed);
    const float b = hash2Df(ix + 1, iy, seed);
    const float c = hash2Df(ix, iy + 1, seed);
    const float d = hash2Df(ix + 1, iy + 1, seed);
    const float ab = a + (b - a) * ux;
    const float cd = c + (d - c) * ux;
    return ab + (cd - ab) * uy;
}

float fbm3(float x, float y, quint32 seed) {
    float v = 0.0f;
    float amp = 0.56f;
    float freq = 1.0f;
    for (int i = 0; i < 3; ++i) {
        v += amp * valueNoiseF(x * freq, y * freq, seed + quint32(i * 97));
        freq *= 2.03f;
        amp *= 0.5f;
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

AvatarManager::AvatarManager(const QString &dataDir)
    : m_memCache(160) {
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

    // Pre-scan existing custom photos & randomized seeds once so UI checks are O(1) in RAM.
    const QStringList entries = QDir(m_customDir).entryList(QDir::Files);
    for (const QString &name : entries) {
        if (name.endsWith(QStringLiteral(".png"))) {
            m_customHashes.insert(name.left(name.size() - 4));
        } else if (name.endsWith(QStringLiteral(".seed"))) {
            const QString h = name.left(name.size() - 5);
            m_seedHashes.insert(h);
            QFile sf(m_customDir + "/" + name);
            if (sf.open(QIODevice::ReadOnly)) {
                const QString saved = QString::fromUtf8(sf.readAll()).trimmed();
                if (!saved.isEmpty())
                    m_seedValues.insert(h, saved);
            }
        }
    }
}

void AvatarManager::evictCacheFor(const QString &key) {
    const QString canonical = canonicalAvatarKey(key);
    const QString prefix1 = key + QLatin1Char('|');
    const QString prefix2 = canonical + QLatin1Char('|');
    QMutexLocker lock(&m_mutex);
    const QStringList keys = m_memCache.keys();
    for (const QString &ck : keys) {
        if (ck.startsWith(prefix1) || ck.startsWith(prefix2))
            m_memCache.remove(ck);
    }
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
    const QString h = keyHash(key);
    QMutexLocker lock(&m_mutex);
    return m_customHashes.contains(h);
}

bool AvatarManager::hasCustomOverride(const QString &key) const {
    if (key.isEmpty())
        return false;
    const QString h = keyHash(key);
    QMutexLocker lock(&m_mutex);
    return m_customHashes.contains(h) || m_seedHashes.contains(h);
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
    {
        QMutexLocker lock(&m_mutex);
        m_customHashes.insert(keyHash(key));
    }
    evictCacheFor(key);
    return true;
}

bool AvatarManager::randomizeSmokeAvatar(const QString &key) {
    if (key.isEmpty())
        return false;
    const QString path = seedPathFor(key);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QString seedStr = QStringLiteral("seed:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    f.write(seedStr.toUtf8());
    f.close();
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    QFile::remove(customPathFor(key));
    QFile::remove(notifPathFor(key));
    {
        const QString h = keyHash(key);
        QMutexLocker lock(&m_mutex);
        m_customHashes.remove(h);
        m_seedHashes.insert(h);
        m_seedValues.insert(h, seedStr);
    }
    evictCacheFor(key);
    return true;
}

bool AvatarManager::clearCustomAvatar(const QString &key) {
    if (key.isEmpty())
        return false;
    const bool removedPng = QFile::remove(customPathFor(key));
    const bool removedSeed = QFile::remove(seedPathFor(key));
    QFile::remove(notifPathFor(key));
    {
        const QString h = keyHash(key);
        QMutexLocker lock(&m_mutex);
        m_customHashes.remove(h);
        m_seedHashes.remove(h);
        m_seedValues.remove(h);
    }
    evictCacheFor(key);
    return removedPng || removedSeed;
}

QImage AvatarManager::generateFrozenSmoke(const QString &seedKey, int sizePx, bool circularMask) {
    const int s = std::clamp(sizePx, 32, 256);
    const QString canonical = canonicalAvatarKey(seedKey);
    SeededRng rng(canonical.isEmpty() ? QStringLiteral("blue-default") : canonical);

    // One clear colour family per person, so avatars tell people apart at a
    // glance: the hue is spread evenly over the wheel, and each avatar also gets
    // its own mood (deep, vivid or soft) and accent style.
    const double baseHue = rng.pick(0.0, 360.0);
    const double side = rng.pick(0.0, 1.0) < 0.5 ? 1.0 : -1.0;
    const double scheme = rng.pick(0.0, 1.0);
    const double mood = rng.pick(0.0, 1.0);

    // Neighbouring hues keep the main colour readable; the accent decides the character.
    const double h2 = baseHue + side * rng.pick(14.0, 34.0);
    const double h3 = baseHue - side * rng.pick(8.0, 28.0);
    double h4;
    if (scheme < 0.55)
        h4 = baseHue + side * rng.pick(36.0, 62.0);          // analogous glow
    else if (scheme < 0.85)
        h4 = baseHue + 180.0 + rng.pick(-25.0, 25.0);        // complementary streak
    else
        h4 = baseHue + side * rng.pick(95.0, 130.0);         // split accent

    double sat, light;
    if (mood < 0.34) {        // deep
        sat = rng.pick(58.0, 78.0);
        light = rng.pick(34.0, 42.0);
    } else if (mood < 0.72) { // vivid
        sat = rng.pick(70.0, 90.0);
        light = rng.pick(44.0, 52.0);
    } else {                  // soft
        sat = rng.pick(40.0, 58.0);
        light = rng.pick(50.0, 58.0);
    }

    // Yellow-greens look neon at full saturation; tone them down a little.
    const double hueMod = std::fmod(std::fmod(baseHue, 360.0) + 360.0, 360.0);
    if (hueMod > 60.0 && hueMod < 160.0)
        sat *= 0.78;
    const RgbF c1 = readableHsl(baseHue, sat, light, 0.20);
    const RgbF c2 = readableHsl(h2, sat * rng.pick(0.85, 1.05), light + rng.pick(10.0, 18.0), 0.32);
    const RgbF c3 = hslToRgb(h3, sat * rng.pick(0.8, 1.0), light * rng.pick(0.45, 0.62));
    const RgbF c4 = readableHsl(h4, rng.pick(62.0, 86.0), rng.pick(54.0, 66.0), 0.40);

    const double angle = rng.pick(-3.14159, 3.14159);
    const double streakAngle = rng.pick(-3.14159, 3.14159);
    const double streakOffset = rng.pick(-0.28, 0.28);
    const double ox = rng.pick(0.0, 20.0);
    const double oy = rng.pick(0.0, 20.0);
    const quint32 noiseSeed = quint32(rng.pick(1.0, 9999.0));

    const float cosA = float(std::cos(angle));
    const float sinA = float(std::sin(angle));
    const float cosS = float(std::cos(streakAngle));
    const float sinS = float(std::sin(streakAngle));
    const float oxF = float(ox);
    const float oyF = float(oy);
    const float streakOffF = float(streakOffset);

    // Render low-frequency domain-warped smoke at compact resolution (<= 36px) in float,
    // smoothly upscale to s x s, then apply crisp monochrome grain at full resolution.
    const int lowS = std::min(s, 36);
    QImage lowImg(lowS, lowS, QImage::Format_ARGB32_Premultiplied);
    const float invLowS = 2.0f / float(lowS);

    for (int y = 0; y < lowS; ++y) {
        auto *scan = reinterpret_cast<QRgb *>(lowImg.scanLine(y));
        const float ny = float(y) * invLowS - 1.0f;
        for (int x = 0; x < lowS; ++x) {
            const float nx = float(x) * invLowS - 1.0f;

            const float rx = nx * cosA - ny * sinA;
            const float ry = nx * sinA + ny * cosA;

            const float wx = fbm3(rx * 1.45f + oxF, ry * 1.45f + oyF, noiseSeed);
            const float wy = fbm3(rx * 1.45f + oxF + 5.2f, ry * 1.45f + oyF + 1.3f, noiseSeed + 17u);
            const float wisp = fbm3(rx * 1.65f + (wx - 0.5f) * 1.85f + oxF,
                                    ry * 1.65f + (wy - 0.5f) * 1.85f + oyF,
                                    noiseSeed + 41u);

            RgbF col = lerpRgb(c3, c1, std::clamp(double(wisp) * 1.45, 0.0, 1.0));
            const double hiMask = std::clamp((double(wisp) - 0.48) * 2.2, 0.0, 1.0);
            col = lerpRgb(col, c2, hiMask * 0.82);

            const float sx = nx * cosS - ny * sinS;
            const float sy = nx * sinS + ny * cosS + (wx - 0.5f) * 0.45f - streakOffF;
            const float streak = std::exp(-(sy * sy) * 14.0f - (sx * sx) * 1.6f);
            col = lerpRgb(col, c4, std::clamp(double(streak) * 0.62, 0.0, 0.68));

            const float vig = 1.0f - std::clamp((nx * nx + ny * ny) * 0.20f, 0.0f, 0.24f);
            const int ri = std::clamp(int(col.r * vig * 255.0), 0, 255);
            const int gi = std::clamp(int(col.g * vig * 255.0), 0, 255);
            const int bi = std::clamp(int(col.b * vig * 255.0), 0, 255);
            scan[x] = qRgba(ri, gi, bi, 255);
        }
    }

    QImage img = (lowS == s)
        ? lowImg
        : lowImg.scaled(s, s, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    // Crisp monochrome film grain overlay at full target resolution.
    for (int y = 0; y < s; ++y) {
        auto *scan = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < s; ++x) {
            const int g = int((hash2Df(x, y, noiseSeed + 313u) - 0.5f) * 33.0f);
            const QRgb p = scan[x];
            scan[x] = qRgba(std::clamp(qRed(p) + g, 0, 255),
                            std::clamp(qGreen(p) + g, 0, 255),
                            std::clamp(qBlue(p) + g, 0, 255),
                            255);
        }
    }

    return circularMask ? applyCircularMask(img) : img;
}

QImage AvatarManager::renderAvatar(const QString &key, int sizePx, const QString &initials, bool drawInitials) {
    const int s = std::clamp(sizePx, 32, 256);
    const QString canonical = canonicalAvatarKey(key);
    const QString cacheKey = QStringLiteral("%1|%2|%3|%4").arg(canonical).arg(s).arg(initials).arg(drawInitials ? 1 : 0);

    bool hasCustom = false;
    QString savedSeed;
    {
        QMutexLocker lock(&m_mutex);
        if (const QImage *hit = m_memCache.object(cacheKey))
            return *hit;
        const QString h = keyHash(canonical);
        hasCustom = m_customHashes.contains(h);
        if (!hasCustom)
            savedSeed = m_seedValues.value(h);
    }

    QImage out;
    if (hasCustom) {
        QImage custom(customPathFor(canonical));
        if (!custom.isNull())
            out = applyCircularMask(centerCropSquare(custom, s));
    }

    if (out.isNull()) {
        out = generateFrozenSmoke(savedSeed.isEmpty() ? canonical : savedSeed, s, true);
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

    {
        QMutexLocker lock(&m_mutex);
        m_memCache.insert(cacheKey, new QImage(out));
    }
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
