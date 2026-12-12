import QtQuick
import QtQuick.Controls

// A distribution's mark: its initials on its color. Official logos are
// trademarks, so the app draws its own neutral badge instead.
Rectangle {
    id: badge
    property string name: ""
    property color tint: theme.accent
    property int size: 44

    implicitWidth: size
    implicitHeight: size
    radius: Math.min(size / 4, Math.max(4, theme.radius))
    color: tint

    readonly property string initials: {
        const words = name.replace(/[^A-Za-z0-9 ]/g, " ").split(" ").filter(w => w.length > 0)
        if (words.length === 0)
            return "?"
        if (words.length === 1)
            return words[0].substring(0, 2)
        return words[0][0] + words[1][0]
    }

    Label {
        anchors.centerIn: parent
        text: badge.initials
        font.pixelSize: Math.round(badge.size * 0.38)
        font.bold: true
        color: 0.2126 * badge.tint.r + 0.7152 * badge.tint.g + 0.0722 * badge.tint.b > 0.55 ? "#111111" : "#ffffff"
    }
}
