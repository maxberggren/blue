// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace {

QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(
        a.redF() * (1.0 - t) + b.redF() * t,
        a.greenF() * (1.0 - t) + b.greenF() * t,
        a.blueF() * (1.0 - t) + b.blueF() * t);
}

QHash<QString, QString> parseColorsToml(const QString &path) {
    QHash<QString, QString> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QString text = QString::fromUtf8(file.readAll());
    static const QRegularExpression re(R"re(^\s*([a-zA-Z0-9_]+)\s*=\s*["']([^"']+)["'])re",
                                       QRegularExpression::MultilineOption);
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        out.insert(m.captured(1).trimmed(), m.captured(2).trimmed());
    }
    return out;
}

QString validHexOr(const QHash<QString, QString> &tokens, const QString &key, const QString &fallback) {
    const QString v = tokens.value(key);
    return QColor::isValidColorName(v) ? QColor(v).name(QColor::HexRgb) : fallback;
}

} // namespace

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    detectFonts();

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
              : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                  ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
            return;
        if (value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
    });
    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if (!m_hyprctl.isEmpty())
        m_roundingPoll.start();
    reload();
}

Theme::~Theme() {
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::detectFonts() {
    m_fontFamily = QGuiApplication::font().family();
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_monoFontFamily = mono.family().isEmpty() ? QStringLiteral("monospace") : mono.family();
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

QString Theme::readAccent(const QString &path) {
    const auto tokens = parseColorsToml(path);
    return validHexOr(tokens, QStringLiteral("accent"), QStringLiteral("#FFD60A"));
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QString Theme::accentForeground() const {
    const QColor c(m_accent);
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double luminance = .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
    return luminance > .179 ? QStringLiteral("#0d0d0d") : QStringLiteral("#ffffff");
}

QString Theme::accentSubtle() const {
    const QColor a(m_accent);
    const QColor bg(m_background);
    return mix(bg, a, m_isLight ? 0.12 : 0.14).name(QColor::HexRgb);
}

int Theme::materialScale() const {
    // QQuickMaterialStyle::RoundedScale: NotRounded=0, ExtraSmall=1, Small=2, Medium=3
    if (m_radius <= 0) return 0;
    if (m_radius <= 4) return 1;
    if (m_radius <= 8) return 2;
    return 3;
}

QString Theme::hex(const QString &color) const {
    QColor c(color);
    if (!c.isValid())
        return QStringLiteral("ffffff");
    return c.name(QColor::HexRgb).mid(1);
}

void Theme::applyPalette(const QHash<QString, QString> &tokens, bool hasTokens) {
    const bool light = tokens.value(QStringLiteral("mode")).compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0;
    m_isLight = light;
    m_accent = validHexOr(tokens, QStringLiteral("accent"), QStringLiteral("#FFD60A"));

    if (!hasTokens) {
        m_background = QStringLiteral("#121212");
        m_sidebar = QStringLiteral("#0d0d0d");
        m_surface = QStringLiteral("#1c1c1c");
        m_surfaceHover = QStringLiteral("#242424");
        m_elevated = QStringLiteral("#181818");
        m_selection = QStringLiteral("#262626");
        m_border = QStringLiteral("#2e2e2e");
        m_borderSubtle = QStringLiteral("#202020");
        m_textPrimary = QStringLiteral("#f0f0f0");
        m_textSecondary = QStringLiteral("#9c9ca0");
        m_textMuted = QStringLiteral("#6a6a70");
        m_success = QStringLiteral("#30D158");
        m_warning = QStringLiteral("#FFB020");
        m_danger = QStringLiteral("#E5534B");
        return;
    }

    const QColor bg(validHexOr(tokens, QStringLiteral("background"), light ? "#f6f6f7" : "#121212"));
    const QColor fg(validHexOr(tokens, QStringLiteral("foreground"), light ? "#1a1a1c" : "#e5e5e7"));
    const QColor darkBg(validHexOr(tokens, QStringLiteral("dark_background"),
                                   mix(bg, light ? QColor("#e6e6e8") : QColor("#000000"), 0.30).name()));
    const QColor lightBg(validHexOr(tokens, QStringLiteral("lighter_background"),
                                    mix(bg, fg, 0.08).name()));
    const QColor sel(validHexOr(tokens, QStringLiteral("selection"),
                                mix(bg, fg, 0.12).name()));
    const QColor muted(validHexOr(tokens, QStringLiteral("muted"),
                                  mix(bg, fg, 0.16).name()));

    m_background = bg.name();
    m_sidebar = darkBg.name();
    m_surface = lightBg.name();
    m_surfaceHover = mix(lightBg, fg, light ? 0.06 : 0.08).name();
    m_elevated = mix(bg, lightBg, 0.72).name();
    m_selection = sel.name();
    m_border = mix(muted, fg, light ? 0.12 : 0.10).name();
    m_borderSubtle = mix(bg, muted, 0.75).name();

    const QColor primary = light ? fg : mix(fg, QColor("#ffffff"), 0.45);
    m_textPrimary = primary.name();
    m_textSecondary = validHexOr(tokens, QStringLiteral("light_foreground"),
                                 mix(bg, primary, 0.65).name());
    m_textMuted = mix(bg, primary, 0.45).name();

    m_success = light ? QStringLiteral("#1f883d") : QStringLiteral("#34C759");
    m_warning = light ? QStringLiteral("#b56a00") : QStringLiteral("#FFB020");
    m_danger = validHexOr(tokens, QStringLiteral("red"), light ? "#cf222e" : "#E5534B");
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const QString colorsPath = m_directory + "/theme/colors.toml";
    const auto tokens = parseColorsToml(colorsPath);
    applyPalette(tokens, !tokens.isEmpty());
    emit changed();
}
