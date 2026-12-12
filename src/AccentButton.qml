import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// The window's main action: filled with the accent, or the theme's red for
// something that erases a drive, with a caption that reads on either.
Button {
    id: control
    property bool danger: false
    readonly property color fill: danger ? theme.colors.red : theme.accent

    highlighted: true
    focusPolicy: Qt.NoFocus
    Material.accent: fill
    // Material.roundedScale isn't inherited, and takes a binding, not a
    // literal number.
    Material.roundedScale: theme.radius
    leftPadding: 22
    rightPadding: 22
    font.bold: true

    // A highlighted button colors its caption by Material's own rule, not
    // Material.foreground, so it can't read on every accent.
    contentItem: Label {
        text: control.text
        font: control.font
        color: control.danger
               ? (0.2126 * control.fill.r + 0.7152 * control.fill.g + 0.0722 * control.fill.b > 0.5 ? "black" : "white")
               : theme.accentForeground
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
