import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1100
    height: 720
    minimumWidth: 780
    minimumHeight: 540
    visible: true
    title: "Omaflash"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    property string category: "featured"
    property var openDistro: null
    property bool detailOpen: false

    readonly property var shownDistros: {
        const query = sidebar.searchText.trim().toLowerCase()
        return backend.distros.filter(d => query !== ""
            ? d.name.toLowerCase().includes(query) || d.description.toLowerCase().includes(query)
              || d.editions.join(" ").toLowerCase().includes(query)
            : win.category !== "featured" || d.featured)
    }
    // Which page fills the right side: 0 browses, 1 shows one distribution,
    // 2 follows a run until it is dismissed.
    readonly property int mode: backend.state !== "idle" ? 2 : detailOpen ? 1 : 0
    readonly property bool dialogOpen: eraseDialog.opened || restoreDialog.opened || quitDialog.opened || help.opened
    // Single-key shortcuts are off while the search field has the keyboard.
    readonly property bool typing: sidebar.searching || dialogOpen

    function showDistro(distro) {
        openDistro = distro
        detailOpen = true
        detail.edition = 0
        backend.selectEdition(distro.id, 0)
    }
    function showCategory(name) {
        category = name
        sidebar.searchText = ""
        detailOpen = false
        browse.currentIndex = 0
    }
    function requestStart() {
        if (mode === 1 && detail.ready)
            eraseDialog.open()
    }
    function requestRestore() {
        if (mode === 1 && detail.drive !== null && !backend.busy)
            restoreDialog.open()
    }
    function requestQuit() {
        if (backend.busy)
            quitDialog.open()
        else
            Qt.quit()
    }
    function cycleDrive() {
        const drives = backend.drives
        if (drives.length === 0 || backend.busy)
            return
        let index = drives.findIndex(d => d.id === backend.selectedDrive)
        backend.selectedDrive = drives[(index + 1) % drives.length].id
    }
    function cycleAppearance() {
        const modes = ["auto", "dark", "light"]
        theme.mode = modes[(modes.indexOf(theme.mode) + 1) % modes.length]
    }

    Connections {
        target: backend
        function onImageChanged() {
            if (backend.image.kind === "file") {
                win.openDistro = null
                win.detailOpen = true
            }
        }
    }

    // Closing the window mid-run asks first; the run itself keeps the app
    // alive until the drive is finished either way.
    onClosing: close => {
        if (backend.busy) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: sidebar.focusSearch() }
    Shortcut { sequences: [StandardKey.Find]; enabled: !win.dialogOpen; onActivated: sidebar.focusSearch() }
    Shortcut { sequence: "Ctrl+O"; enabled: !win.dialogOpen && !backend.busy; onActivated: backend.chooseLocalImage() }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.dialogOpen; onActivated: backend.refresh() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.requestQuit() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: win.requestQuit() }
    Shortcut { sequence: "?"; enabled: !sidebar.searching; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "D"; enabled: !win.typing; onActivated: win.cycleDrive() }
    Shortcut { sequence: "A"; enabled: !win.typing; onActivated: win.cycleAppearance() }
    Shortcut { sequence: "R"; enabled: !win.typing && win.mode === 1; onActivated: win.requestRestore() }
    Shortcut {
        sequence: "Space"
        enabled: !win.typing
        onActivated: {
            if (win.mode === 0)
                browse.openCurrent()
            else if (win.mode === 1)
                win.requestStart()
            else if (!backend.busy)
                backend.dismiss()
        }
    }
    Shortcut { sequence: "Return"; enabled: !win.typing && win.mode === 0; onActivated: browse.openCurrent() }
    Shortcut {
        sequence: "Escape"
        enabled: !win.typing
        onActivated: {
            if (win.mode === 1)
                win.detailOpen = false
            else if (win.mode === 2 && !backend.busy)
                backend.dismiss()
        }
    }
    Shortcut { sequence: "Up"; enabled: !win.typing && win.mode === 0; onActivated: browse.move(0, -1) }
    Shortcut { sequence: "Down"; enabled: !win.typing && win.mode === 0; onActivated: browse.move(0, 1) }
    Shortcut {
        sequence: "Left"
        enabled: !win.typing && win.mode !== 2
        onActivated: win.mode === 0 ? browse.move(-1, 0) : detail.chooseEdition(detail.edition + (win.rightToLeft ? 1 : -1))
    }
    Shortcut {
        sequence: "Right"
        enabled: !win.typing && win.mode !== 2
        onActivated: win.mode === 0 ? browse.move(1, 0) : detail.chooseEdition(detail.edition + (win.rightToLeft ? -1 : 1))
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Sidebar {
                id: sidebar
                objectName: "sidebar"
                Layout.preferredWidth: 270
                Layout.fillHeight: true
                category: win.category
                onCategoryChosen: name => win.showCategory(name)
                onOpenFile: backend.chooseLocalImage()
                onSearchAccepted: {
                    sidebar.leaveSearch()
                    win.detailOpen = false
                    if (win.shownDistros.length > 0)
                        win.showDistro(win.shownDistros[0])
                }
                onSearchEscaped: {
                    sidebar.searchText = ""
                    sidebar.leaveSearch()
                }
                onSearchTextChanged: {
                    if (sidebar.searchText !== "") {
                        win.detailOpen = false
                        browse.currentIndex = 0
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: theme.colors.subtle
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: win.mode

                DistroGrid {
                    id: browse
                    objectName: "browse"
                    distros: win.shownDistros
                    showDownloads: win.category === "downloads" && sidebar.searchText === ""
                    title: sidebar.searchText !== "" ? qsTr("Search results")
                         : win.category === "featured" ? qsTr("Featured")
                         : win.category === "downloads" ? qsTr("Downloaded")
                         : qsTr("All distributions")
                    onOpened: distro => win.showDistro(distro)
                    onUseDownload: path => backend.useFile(path)
                }

                DistroDetail {
                    id: detail
                    objectName: "detail"
                    distro: win.openDistro
                    onBack: win.detailOpen = false
                    onStartRequested: win.requestStart()
                    onRestoreRequested: win.requestRestore()
                }

                FlashProgress {
                    objectName: "progress"
                    onCancelRequested: backend.cancel()
                }
            }
        }
    }

    // A question with a cancel and an action button. Escape and closing it
    // take the answer that loses nothing.
    component Question: Dialog {
        id: question
        property string body: ""
        property string actionText: ""
        property bool danger: false
        signal confirmed()

        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        topPadding: 20
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.subtle
            radius: theme.radius
        }
        header: Label {
            text: question.title
            padding: 24
            bottomPadding: 0
            font.pixelSize: 18
            font.bold: true
            elide: Text.ElideRight
            LayoutMirroring.enabled: win.rightToLeft
        }
        // A dialog sizes itself to its content's implicit size.
        contentItem: Item {
            implicitWidth: 440
            implicitHeight: bodyText.implicitHeight
            Label {
                id: bodyText
                width: parent.width
                text: question.body
                wrapMode: Text.Wrap
                LayoutMirroring.enabled: win.rightToLeft
            }
        }
        footer: RowLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            spacing: 10
            Item { Layout.fillWidth: true }
            Button {
                Layout.bottomMargin: 18
                text: qsTr("Cancel")
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: question.reject()
            }
            AccentButton {
                objectName: "confirm"
                Layout.rightMargin: 24
                Layout.bottomMargin: 18
                text: question.actionText
                danger: question.danger
                onClicked: {
                    question.close()
                    question.confirmed()
                }
            }
        }
        Shortcut {
            sequence: "Return"
            enabled: question.opened
            onActivated: {
                question.close()
                question.confirmed()
            }
        }
    }

    Question {
        id: eraseDialog
        objectName: "eraseDialog"
        title: qsTr("Erase this drive?")
        body: detail.drive
              ? qsTr("Everything on %1 (%2, %3) will be erased and replaced with %4.")
                    .arg(detail.drive.name).arg(detail.drive.device).arg(detail.drive.sizeText)
                    .arg([backend.image.distroName, backend.image.edition].filter(x => !!x).join(" "))
              : ""
        actionText: qsTr("Erase and write")
        danger: true
        onConfirmed: backend.start()
    }

    Question {
        id: restoreDialog
        objectName: "restoreDialog"
        title: qsTr("Restore this drive?")
        body: detail.drive
              ? qsTr("Everything on %1 (%2, %3) will be erased, leaving one empty partition for files.")
                    .arg(detail.drive.name).arg(detail.drive.device).arg(detail.drive.sizeText)
              : ""
        actionText: qsTr("Erase and restore")
        danger: true
        onConfirmed: backend.restoreDrive()
    }

    Question {
        id: quitDialog
        objectName: "quitDialog"
        title: qsTr("Stop and quit?")
        body: qsTr("Quitting now stops the run. A drive that is only partly written won't start a computer.")
        actionText: qsTr("Stop and quit")
        danger: true
        onConfirmed: {
            backend.cancel()
            Qt.quit()
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.subtle
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Keyboard shortcuts")
                font.pixelSize: 18
                font.bold: true
                Layout.bottomMargin: 6
            }
            Repeater {
                model: [
                    { keys: "/", action: qsTr("Search distributions") },
                    { keys: "↑ ↓ ← →", action: qsTr("Move between distributions, or between editions") },
                    { keys: "Return", action: qsTr("Open the selected distribution") },
                    { keys: "Space", action: qsTr("Main action: open, write, or finish") },
                    { keys: "Esc", action: qsTr("Back") },
                    { keys: "D", action: qsTr("Choose the next USB drive") },
                    { keys: "R", action: qsTr("Restore the drive to an empty one") },
                    { keys: "Ctrl+O", action: qsTr("Open an image file") },
                    { keys: "Ctrl+R", action: qsTr("Look for new releases again") },
                    { keys: "A", action: qsTr("Switch appearance: Omarchy, dark, light") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 90
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
