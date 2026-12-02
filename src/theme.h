#pragma once

#include <QColor>
#include <QDBusVariant>
#include <QFileSystemWatcher>
#include <QObject>
#include <QProcess>
#include <QTimer>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool isLight READ isLight NOTIFY changed)
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(QString accentSubtle READ accentSubtle NOTIFY changed)
    Q_PROPERTY(QString background READ background NOTIFY changed)
    Q_PROPERTY(QString sidebar READ sidebar NOTIFY changed)
    Q_PROPERTY(QString surface READ surface NOTIFY changed)
    Q_PROPERTY(QString surfaceHover READ surfaceHover NOTIFY changed)
    Q_PROPERTY(QString elevated READ elevated NOTIFY changed)
    Q_PROPERTY(QString selection READ selection NOTIFY changed)
    Q_PROPERTY(QString border READ border NOTIFY changed)
    Q_PROPERTY(QString borderSubtle READ borderSubtle NOTIFY changed)
    Q_PROPERTY(QString textPrimary READ textPrimary NOTIFY changed)
    Q_PROPERTY(QString textSecondary READ textSecondary NOTIFY changed)
    Q_PROPERTY(QString textMuted READ textMuted NOTIFY changed)
    Q_PROPERTY(QString success READ success NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    Q_PROPERTY(QString danger READ danger NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY changed)
    Q_PROPERTY(QString monoFontFamily READ monoFontFamily NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(int smallRadius READ smallRadius NOTIFY changed)
    Q_PROPERTY(int materialScale READ materialScale NOTIFY changed)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    bool isLight() const { return m_isLight; }
    QString accent() const { return m_accent; }
    QString accentForeground() const;
    QString accentSubtle() const;
    QString background() const { return m_background; }
    QString sidebar() const { return m_sidebar; }
    QString surface() const { return m_surface; }
    QString surfaceHover() const { return m_surfaceHover; }
    QString elevated() const { return m_elevated; }
    QString selection() const { return m_selection; }
    QString border() const { return m_border; }
    QString borderSubtle() const { return m_borderSubtle; }
    QString textPrimary() const { return m_textPrimary; }
    QString textSecondary() const { return m_textSecondary; }
    QString textMuted() const { return m_textMuted; }
    QString success() const { return m_success; }
    QString warning() const { return m_warning; }
    QString danger() const { return m_danger; }
    QString fontFamily() const { return m_fontFamily; }
    QString monoFontFamily() const { return m_monoFontFamily; }
    int radius() const { return m_radius; }
    int smallRadius() const { return qMin(4, m_radius); }
    // Maps pixel radius to QQuickMaterialStyle::RoundedScale enum values.
    int materialScale() const;

    // Strips leading '#' for image://icon/<name>/<hex> URLs.
    Q_INVOKABLE QString hex(const QString &color) const;

    static QString readAccent(const QString &path);

signals:
    void changed();

private slots:
    void onPortalSettingChanged(const QString &ns, const QString &key, const QDBusVariant &value);

private:
    void reload();
    void readSystemAppearance();
    void applySystemValue(const QString &key, const QVariant &value);
    void refreshRounding();
    void applyPalette(const QHash<QString, QString> &tokens, bool hasTokens);
    void detectFonts();

    QString m_directory;
    // Outside Omarchy (no colors.toml) follow the desktop's light/dark
    // preference and accent from xdg-desktop-portal (GNOME, KDE, …).
    bool m_followSystem = false;
    int m_systemScheme = 0; // portal: 0 no preference, 1 dark, 2 light
    QColor m_systemAccent;
    bool m_isLight = false;
    QString m_accent = "#FFD60A";
    QString m_background = "#121212";
    QString m_sidebar = "#0d0d0d";
    QString m_surface = "#1a1a1a";
    QString m_surfaceHover = "#222222";
    QString m_elevated = "#1e1e1e";
    QString m_selection = "#2a2a2a";
    QString m_border = "#2e2e2e";
    QString m_borderSubtle = "#222222";
    QString m_textPrimary = "#f0f0f0";
    QString m_textSecondary = "#9a9a9e";
    QString m_textMuted = "#6b6b70";
    QString m_success = "#30D158";
    QString m_warning = "#FFB020";
    QString m_danger = "#E5534B";
    QString m_fontFamily;
    QString m_monoFontFamily;

    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingTimeout;
};
