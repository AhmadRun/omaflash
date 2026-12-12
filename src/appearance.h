#pragma once

#include <QColor>
#include <QObject>
#include <QVariantMap>

class Theme;

// What the window paints with: the Omarchy theme as it is (the default), or
// forced dark or light. Forcing the opposite of the theme swaps in a
// built-in palette for that mode and keeps only the theme's accent, since a
// light theme's text colors can't be read on a dark surface and vice versa.
// QML sees this as `theme`, with the same properties as Theme.
class Appearance : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    // The app icon drawn in these colors, as a data: URL for an Image.
    Q_PROPERTY(QString icon READ icon NOTIFY changed)

public:
    // settingsFile is for tests; the app keeps the choice in
    // ~/.config/omaflash/omaflash.conf.
    explicit Appearance(Theme *theme, const QString &settingsFile = {}, QObject *parent = nullptr);

    QString mode() const { return m_mode; }
    void setMode(const QString &mode);

    QColor accent() const;
    QColor accentForeground() const;
    QColor background() const { return colors().value("background").value<QColor>(); }
    QColor foreground() const { return colors().value("foreground").value<QColor>(); }
    QVariantMap colors() const;
    bool light() const;
    int radius() const;
    QString icon() const;
    // share/omaflash.svg with its Tokyo Night colors swapped for these.
    QByteArray iconSvg() const;

signals:
    void changed();

private:
    bool overridden() const;

    Theme *m_theme;
    QString m_settingsFile;
    QString m_mode = "auto";
};
