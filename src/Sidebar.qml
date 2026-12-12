import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The left pane, as in Folio: search, where to look, the USB drives as they
// come and go, and the appearance switch.
Rectangle {
    id: sidebar
    property string category: "featured"
    property alias searchText: search.text
    readonly property bool searching: search.activeFocus

    signal categoryChosen(string category)
    signal openFile()
    signal searchAccepted()
    signal searchEscaped()

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }
    function leaveSearch() {
        search.focus = false
    }

    color: theme.colors.surface

    component SectionTitle: Label {
        Layout.fillWidth: true
        Layout.topMargin: 14
        Layout.leftMargin: 10
        font.pixelSize: 11
        font.bold: true
        font.capitalization: Font.AllUppercase
        color: theme.colors.secondary
        elide: Text.ElideRight
    }

    // One row to click: an icon glyph, a label, and an optional count or key.
    component Row_: ItemDelegate {
        id: row
        property string glyph: ""
        property string hint: ""
        property bool current: false
        Layout.fillWidth: true
        implicitHeight: 36
        Material.roundedScale: theme.radius
        padding: 0
        background: Rectangle {
            radius: Math.min(4, theme.radius)
            color: row.current ? theme.colors.selection : row.hovered ? theme.colors.subtle : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Label {
                Layout.leftMargin: 10
                Layout.preferredWidth: 18
                text: row.glyph
                color: row.current ? theme.accent : theme.colors.secondary
                horizontalAlignment: Text.AlignHCenter
            }
            Label {
                Layout.fillWidth: true
                text: row.text
                elide: Text.ElideRight
                font.bold: row.current
            }
            Label {
                Layout.rightMargin: 10
                visible: row.hint !== ""
                text: row.hint
                color: theme.colors.secondary
                font.pixelSize: 11
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.bottomMargin: 8
            spacing: 10
            Image {
                source: "qrc:/omaflash.svg"
                sourceSize.width: 26
                sourceSize.height: 26
            }
            Label {
                Layout.fillWidth: true
                text: "Omaflash"
                font.pixelSize: 17
                font.bold: true
                elide: Text.ElideRight
            }
        }

        TextField {
            id: search
            objectName: "search"
            Layout.fillWidth: true
            Layout.bottomMargin: 6
            placeholderText: qsTr("Search distributions")
            Material.roundedScale: theme.radius
            Material.containerStyle: Material.Outlined
            onAccepted: sidebar.searchAccepted()
            Keys.onEscapePressed: sidebar.searchEscaped()
        }

        SectionTitle { text: qsTr("Library") }
        Row_ {
            objectName: "featured"
            glyph: "★"
            text: qsTr("Featured")
            current: sidebar.category === "featured" && sidebar.searchText === ""
            onClicked: sidebar.categoryChosen("featured")
        }
        Row_ {
            objectName: "all"
            glyph: "◎"
            text: qsTr("All distributions")
            hint: backend.distros.length.toLocaleString(Qt.locale(), "f", 0)
            current: sidebar.category === "all" || sidebar.searchText !== ""
            onClicked: sidebar.categoryChosen("all")
        }
        Row_ {
            objectName: "downloads"
            glyph: "↓"
            text: qsTr("Downloaded")
            hint: backend.downloads.length > 0 ? backend.downloads.length.toLocaleString(Qt.locale(), "f", 0) : ""
            current: sidebar.category === "downloads" && sidebar.searchText === ""
            onClicked: sidebar.categoryChosen("downloads")
        }
        Row_ {
            glyph: "▣"
            text: qsTr("Open image file…")
            hint: "Ctrl+O"
            onClicked: sidebar.openFile()
        }

        SectionTitle { text: qsTr("Drives") }
        Repeater {
            model: backend.drives
            delegate: Row_ {
                required property var modelData
                objectName: "drive"
                glyph: "▮"
                text: modelData.name
                hint: modelData.sizeText
                current: backend.selectedDrive === modelData.id
                enabled: !backend.busy
                onClicked: backend.selectedDrive = modelData.id
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: modelData.device
            }
        }
        // An empty list says what to do, never a blank pane.
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.topMargin: 4
            visible: backend.drives.length === 0
            text: backend.driveError !== "" ? backend.driveError : qsTr("Plug in a USB drive.")
            color: backend.driveError !== "" ? theme.colors.red : theme.colors.secondary
            wrapMode: Text.Wrap
        }

        Item { Layout.fillHeight: true }

        SectionTitle { text: qsTr("Appearance") }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: [
                    { mode: "auto", label: qsTr("Omarchy") },
                    { mode: "dark", label: qsTr("Dark") },
                    { mode: "light", label: qsTr("Light") }
                ]
                delegate: ItemDelegate {
                    id: choice
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 32
                    padding: 0
                    checked: theme.mode === modelData.mode
                    onClicked: theme.mode = modelData.mode
                    background: Rectangle {
                        radius: Math.min(4, theme.radius)
                        color: choice.checked ? theme.colors.selection : choice.hovered ? theme.colors.subtle : "transparent"
                        border.color: theme.colors.subtle
                    }
                    contentItem: Label {
                        text: choice.modelData.label
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: choice.checked ? theme.accent : theme.foreground
                    }
                }
            }
        }
    }
}
