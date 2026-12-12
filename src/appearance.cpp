#include "appearance.h"

#include <QFile>
#include <QSettings>

#include <memory>

#include "theme.h"

namespace {

std::unique_ptr<QSettings> settingsAt(const QString &file) {
    return file.isEmpty() ? std::make_unique<QSettings>("omaflash", "omaflash")
                          : std::make_unique<QSettings>(file, QSettings::IniFormat);
}

// A color part way from one to another.
QColor mix(const QColor &from, const QColor &to, double amount) {
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * amount,
                            from.greenF() + (to.greenF() - from.greenF()) * amount,
                            from.blueF() + (to.blueF() - from.blueF()) * amount);
}

const QVariantMap &darkPalette() {
    static const QVariantMap colors{
        {"background", QColor("#0e0e10")}, {"foreground", QColor("#e6e6e9")}, {"selection", QColor("#2c2c33")},
        {"muted", QColor("#7a7a85")},      {"red", QColor("#f7768e")},        {"green", QColor("#9ece6a")},
        {"yellow", QColor("#e0af68")},     {"orange", QColor("#ff9e64")},     {"blue", QColor("#7aa2f7")},
        {"magenta", QColor("#bb9af7")},    {"cyan", QColor("#7dcfff")},
    };
    return colors;
}

const QVariantMap &lightPalette() {
    static const QVariantMap colors{
        {"background", QColor("#f7f7f8")}, {"foreground", QColor("#1d1d21")}, {"selection", QColor("#dcdce3")},
        {"muted", QColor("#7c7c88")},      {"red", QColor("#c4314b")},        {"green", QColor("#3d7a28")},
        {"yellow", QColor("#a8741a")},     {"orange", QColor("#c25e12")},     {"blue", QColor("#2a5fc4")},
        {"magenta", QColor("#8a4fc7")},    {"cyan", QColor("#167a99")},
    };
    return colors;
}

} // namespace

Appearance::Appearance(Theme *theme, const QString &settingsFile, QObject *parent)
    : QObject(parent), m_theme(theme), m_settingsFile(settingsFile) {
    const QString saved = settingsAt(m_settingsFile)->value("appearance", "auto").toString();
    if (saved == "dark" || saved == "light")
        m_mode = saved;
    connect(theme, &Theme::changed, this, &Appearance::changed);
}

void Appearance::setMode(const QString &mode) {
    const QString valid = mode == "dark" || mode == "light" ? mode : QString("auto");
    if (valid == m_mode)
        return;
    m_mode = valid;
    settingsAt(m_settingsFile)->setValue("appearance", m_mode);
    emit changed();
}

bool Appearance::overridden() const {
    return m_mode != "auto" && (m_mode == "light") != m_theme->light();
}

bool Appearance::light() const {
    return m_mode == "auto" ? m_theme->light() : m_mode == "light";
}

int Appearance::radius() const {
    return m_theme->radius();
}

QColor Appearance::accent() const {
    return m_theme->accent();
}

QColor Appearance::accentForeground() const {
    return m_theme->accentForeground();
}

QVariantMap Appearance::colors() const {
    QVariantMap colors = m_theme->colors();
    if (overridden()) {
        const QVariantMap &palette = light() ? lightPalette() : darkPalette();
        for (auto it = palette.begin(); it != palette.end(); ++it)
            colors.insert(it.key(), it.value());
        // The theme's own shades belong to the other mode.
        for (const char *key : {"lighter_background", "dark_background", "darker_background", "dark_foreground",
                                "light_foreground", "bright_foreground"})
            colors.remove(key);
    }
    const QColor background = colors.value("background").value<QColor>();
    const QColor foreground = colors.value("foreground").value<QColor>();
    // A raised surface for the sidebar and cards, from the theme when it has one.
    if (!colors.contains("lighter_background"))
        colors.insert("lighter_background", mix(background, foreground, light() ? 0.04 : 0.05));
    colors.insert("surface", colors.value("lighter_background"));
    colors.insert("subtle", mix(background, foreground, light() ? 0.10 : 0.12));
    // Secondary text: always readable, unlike some themes' muted color,
    // which is meant for borders and comments.
    colors.insert("secondary", mix(background, foreground, light() ? 0.62 : 0.60));
    return colors;
}

QByteArray Appearance::iconSvg() const {
    QFile file(":/omaflash.svg");
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray svg = file.readAll();
    const QVariantMap c = colors();
    const QColor back = background();
    const QColor shadow = light() ? mix(back, foreground(), 0.75) : back.darker(160);
    const auto hex = [](const QColor &color) { return color.name().toLatin1(); };
    const QList<std::pair<const char *, QColor>> swaps = {
        {"#7aa2f7", accent()},
        {"#7dcfff", mix(accent(), c.value("cyan").value<QColor>(), 0.45)},
        {"#0e0f17", shadow},
        {"#c0caf5", light() ? mix(back, foreground(), 0.25) : foreground()},
        {"#565f89", c.value("muted").value<QColor>()},
        {"#bb9af7", c.value("magenta").value<QColor>()},
        {"#1a1b26", accentForeground()},
    };
    // Placeholders first, so one swapped color can't be swapped again.
    for (int i = 0; i < swaps.size(); ++i)
        svg.replace(swaps[i].first, "@" + QByteArray::number(i) + "@");
    for (int i = 0; i < swaps.size(); ++i)
        svg.replace("@" + QByteArray::number(i) + "@", hex(swaps[i].second));
    return svg;
}

QString Appearance::icon() const {
    return "data:image/svg+xml;base64," + QString::fromLatin1(iconSvg().toBase64());
}
