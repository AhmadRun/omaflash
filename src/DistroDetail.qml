import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One distribution (or a local image file): its editions, the latest
// release found for the chosen one, the target drive, and the main action.
Item {
    id: page
    property var distro: null
    property int edition: 0

    signal back()
    signal startRequested()
    signal restoreRequested()

    readonly property var image: backend.image
    readonly property bool isFile: image.kind === "file"
    readonly property var drive: {
        for (const d of backend.drives)
            if (d.id === backend.selectedDrive)
                return d
        return null
    }
    readonly property bool ready: !backend.resolving && backend.resolveError === "" && image.path !== undefined
                                  && drive !== null && !backend.busy

    function chooseEdition(index) {
        if (!distro || index < 0 || index >= distro.editions.length)
            return
        edition = index
        backend.selectEdition(distro.id, index)
    }

    component Fact: ColumnLayout {
        property string title: ""
        property string value: ""
        Layout.fillWidth: true
        spacing: 2
        Label {
            text: parent.title
            color: theme.colors.secondary
            font.pixelSize: 11
            font.bold: true
            font.capitalization: Font.AllUppercase
        }
        Label {
            Layout.fillWidth: true
            text: parent.value
            elide: Text.ElideMiddle
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.implicitHeight + 56
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: column
            x: 28
            y: 28
            width: parent.width - 56
            spacing: 18

            ToolButton {
                text: (Qt.application.layoutDirection === Qt.RightToLeft ? "→  " : "←  ") + qsTr("Back")
                focusPolicy: Qt.NoFocus
                onClicked: page.back()
                Material.roundedScale: theme.radius
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 18
                DistroBadge {
                    size: 64
                    name: page.isFile ? "ISO" : (page.distro ? page.distro.name : "")
                    tint: page.isFile ? theme.colors.muted : (page.distro ? page.distro.color : theme.accent)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        Layout.fillWidth: true
                        text: page.isFile ? page.image.fileName : (page.distro ? page.distro.name : "")
                        font.pixelSize: 26
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.isFile ? qsTr("A disk image from your computer.") : (page.distro ? page.distro.description : "")
                        color: theme.colors.secondary
                        wrapMode: Text.Wrap
                    }
                }
            }

            // Editions, as chips.
            Flow {
                Layout.fillWidth: true
                spacing: 8
                visible: !page.isFile && page.distro !== null && page.distro.editions.length > 1
                Repeater {
                    model: page.distro ? page.distro.editions : []
                    delegate: Button {
                        id: chip
                        required property string modelData
                        required property int index
                        text: modelData
                        checkable: true
                        checked: page.edition === index
                        flat: !checked
                        focusPolicy: Qt.NoFocus
                        enabled: !backend.busy
                        Material.roundedScale: theme.radius
                        Material.background: checked ? theme.colors.selection : "transparent"
                        Material.foreground: checked ? theme.accent : theme.foreground
                        onClicked: page.chooseEdition(index)
                    }
                }
            }

            // What will be written.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: facts.implicitHeight + 32
                radius: theme.radius
                color: theme.colors.surface
                border.color: theme.colors.subtle

                ColumnLayout {
                    id: facts
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        visible: backend.resolving
                        spacing: 10
                        BusyIndicator { running: backend.resolving; implicitWidth: 28; implicitHeight: 28 }
                        Label { text: qsTr("Finding the latest release…"); color: theme.colors.secondary }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: backend.resolveError !== ""
                        spacing: 10
                        Label {
                            Layout.fillWidth: true
                            text: backend.resolveError
                            color: theme.colors.red
                            wrapMode: Text.Wrap
                        }
                        Button {
                            text: qsTr("Try again")
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: backend.refresh()
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        visible: !backend.resolving && backend.resolveError === ""
                        columns: 2
                        columnSpacing: 24
                        rowSpacing: 12
                        Fact {
                            title: page.isFile ? qsTr("Type") : qsTr("Version")
                            value: page.isFile ? qsTr("Local image") : (page.image.version || "—") + " · " + (page.image.edition || "")
                        }
                        Fact {
                            title: qsTr("Size")
                            value: page.image.sizeText || qsTr("Unknown")
                        }
                        Fact {
                            visible: !page.isFile
                            title: qsTr("Checksum")
                            value: page.image.checksum ? page.image.checksum : qsTr("None published: the image can't be verified")
                        }
                        Fact {
                            title: page.isFile ? qsTr("File") : qsTr("Download")
                            value: page.isFile ? page.image.path
                                               : page.image.downloaded ? qsTr("Already downloaded") : (page.image.fileName || "")
                        }
                    }
                }
            }

            // Where it goes.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: target.implicitHeight + 28
                radius: theme.radius
                color: theme.colors.surface
                border.color: page.drive ? theme.colors.subtle : theme.colors.red

                RowLayout {
                    id: target
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 16
                    spacing: 12
                    Label { text: "▮"; color: page.drive ? theme.accent : theme.colors.red; font.pixelSize: 18 }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: page.drive ? page.drive.name : qsTr("No USB drive chosen")
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: page.drive ? qsTr("%1 · %2 · everything on it will be erased").arg(page.drive.device).arg(page.drive.sizeText)
                                             : qsTr("Plug in a USB drive, then pick it in the sidebar or press D.")
                            color: theme.colors.secondary
                            wrapMode: Text.Wrap
                        }
                    }
                    Button {
                        visible: page.drive !== null
                        text: qsTr("Restore drive…")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        enabled: !backend.busy
                        Material.roundedScale: theme.radius
                        onClicked: page.restoreRequested()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                AccentButton {
                    objectName: "startButton"
                    text: page.isFile || page.image.downloaded ? qsTr("Write to drive") : qsTr("Download and write")
                    enabled: page.ready
                    onClicked: page.startRequested()
                }
                Label {
                    text: "Space"
                    color: theme.colors.secondary
                    font.pixelSize: 12
                }
            }
        }
    }
}
