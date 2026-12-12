import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The distributions as cards, or the images already downloaded.
Item {
    id: page
    property var distros: []
    property string title: ""
    property bool showDownloads: false
    property alias currentIndex: grid.currentIndex

    signal opened(var distro)
    signal useDownload(string path)

    function move(dx, dy) {
        if (showDownloads) {
            if (dy > 0) downloadList.incrementCurrentIndex()
            if (dy < 0) downloadList.decrementCurrentIndex()
            return
        }
        // A mirrored grid swaps left and right itself.
        if (dx > 0) grid.moveCurrentIndexRight()
        if (dx < 0) grid.moveCurrentIndexLeft()
        if (dy > 0) grid.moveCurrentIndexDown()
        if (dy < 0) grid.moveCurrentIndexUp()
    }
    function openCurrent() {
        if (showDownloads) {
            if (downloadList.currentIndex >= 0)
                page.useDownload(backend.downloads[downloadList.currentIndex].path)
        } else if (grid.currentIndex >= 0 && grid.currentIndex < distros.length) {
            page.opened(distros[grid.currentIndex])
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 18

        Label {
            Layout.fillWidth: true
            text: page.title
            font.pixelSize: 24
            font.bold: true
            elide: Text.ElideRight
        }

        GridView {
            id: grid
            objectName: "grid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.showDownloads
            clip: true
            model: page.distros
            readonly property int columns: Math.max(1, Math.floor(width / 250))
            cellWidth: Math.floor(width / columns)
            cellHeight: 120
            keyNavigationEnabled: false
            highlightFollowsCurrentItem: false
            boundsBehavior: Flickable.StopAtBounds

            delegate: Item {
                id: cell
                required property var modelData
                required property int index
                width: grid.cellWidth
                height: grid.cellHeight

                Rectangle {
                    id: card
                    anchors.fill: parent
                    anchors.margins: 6
                    radius: theme.radius
                    color: hover.hovered ? theme.colors.subtle : theme.colors.surface
                    border.width: cell.GridView.isCurrentItem ? 2 : 1
                    border.color: cell.GridView.isCurrentItem ? theme.accent : theme.colors.subtle

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 14

                        DistroBadge {
                            Layout.alignment: Qt.AlignTop
                            name: cell.modelData.name
                            tint: cell.modelData.color
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 4
                            Label {
                                Layout.fillWidth: true
                                text: cell.modelData.name
                                font.bold: true
                                font.pixelSize: 15
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: cell.modelData.description
                                color: theme.colors.secondary
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.fillWidth: true
                                text: cell.modelData.editions.join(" · ")
                                color: theme.colors.secondary
                                elide: Text.ElideRight
                                font.pixelSize: 11
                            }
                        }
                    }

                    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: {
                            grid.currentIndex = cell.index
                            page.opened(cell.modelData)
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.showDownloads && page.distros.length === 0
            text: qsTr("No distribution matches your search.")
            color: theme.colors.secondary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        ListView {
            id: downloadList
            objectName: "downloadList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.showDownloads
            clip: true
            spacing: 4
            model: backend.downloads
            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 52
                radius: Math.min(4, theme.radius)
                color: ListView.isCurrentItem ? theme.colors.selection : entryHover.hovered ? theme.colors.subtle : "transparent"

                HoverHandler { id: entryHover }
                TapHandler {
                    onTapped: downloadList.currentIndex = entry.index
                    onDoubleTapped: page.useDownload(entry.modelData.path)
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 8
                    spacing: 12
                    Label {
                        Layout.fillWidth: true
                        text: entry.modelData.name
                        elide: Text.ElideMiddle
                    }
                    Label {
                        text: entry.modelData.sizeText
                        color: theme.colors.secondary
                    }
                    Button {
                        text: qsTr("Use")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: page.useDownload(entry.modelData.path)
                    }
                    Button {
                        text: qsTr("Delete")
                        flat: true
                        focusPolicy: Qt.NoFocus
                        enabled: !backend.busy
                        Material.foreground: theme.colors.red
                        Material.roundedScale: theme.radius
                        onClicked: backend.deleteDownload(entry.modelData.path)
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.showDownloads && backend.downloads.length === 0
            text: qsTr("Nothing downloaded yet. Images are saved in %1").arg(backend.downloadFolder)
            color: theme.colors.secondary
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
}
