import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The run: download, write, check, each step marked as it is reached, with
// what is happening now and what to do when it ends.
Item {
    id: page
    signal cancelRequested()

    readonly property string runState: backend.state
    readonly property int step: ({ preparing: 0, downloading: 0, unmounting: 1, authorizing: 1, writing: 1,
                                   checking: 2, done: 3, ejected: 3 })[runState] ?? -1
    readonly property bool restoring: runState === "restoring" || runState === "restored"
    readonly property bool failed: runState === "failed"
    readonly property bool finished: !backend.busy

    readonly property string heading: {
        switch (runState) {
        case "preparing": return qsTr("Checking the downloaded image")
        case "downloading": return qsTr("Downloading")
        case "unmounting": return qsTr("Unmounting the drive")
        case "authorizing": return qsTr("Waiting for permission to write to the drive")
        case "writing": return qsTr("Writing to the drive")
        case "checking": return qsTr("Checking what was written")
        case "done": return qsTr("Done")
        case "ejected": return qsTr("Drive ejected")
        case "restoring": return qsTr("Restoring the drive")
        case "restored": return qsTr("Drive restored")
        case "cancelled": return qsTr("Cancelled")
        case "failed": return qsTr("Something went wrong")
        }
        return ""
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 64, 560)
        spacing: 22

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 14
            DistroBadge {
                size: 56
                name: backend.image.kind === "file" ? "ISO" : (backend.image.distroName || "")
                tint: backend.image.kind === "file" || page.restoring ? theme.colors.muted : (backend.image.color || theme.accent)
            }
            ColumnLayout {
                spacing: 2
                Label {
                    text: page.restoring ? qsTr("Restore drive") : (backend.image.distroName || "")
                    font.pixelSize: 20
                    font.bold: true
                }
                Label {
                    text: page.restoring ? "" : [backend.image.edition, backend.image.version].filter(x => !!x).join(" · ")
                    color: theme.colors.secondary
                    visible: text !== ""
                }
            }
        }

        // The three steps of a run.
        RowLayout {
            Layout.fillWidth: true
            visible: !page.restoring
            spacing: 8
            Repeater {
                model: [qsTr("Download"), qsTr("Write"), qsTr("Check")]
                delegate: RowLayout {
                    id: stepItem
                    required property string modelData
                    required property int index
                    readonly property bool reached: page.step >= index
                    readonly property bool current: page.step === index && backend.busy
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                        implicitWidth: 26
                        implicitHeight: 26
                        radius: 13
                        color: stepItem.reached ? theme.accent : "transparent"
                        border.color: stepItem.reached ? theme.accent : theme.colors.secondary
                        border.width: 2
                        Label {
                            anchors.centerIn: parent
                            text: page.step > stepItem.index ? "✓" : (stepItem.index + 1).toLocaleString(Qt.locale(), "f", 0)
                            color: stepItem.reached ? theme.accentForeground : theme.colors.secondary
                            font.bold: true
                            font.pixelSize: 12
                        }
                    }
                    Label {
                        text: stepItem.modelData
                        font.bold: stepItem.current
                        color: stepItem.reached ? theme.foreground : theme.colors.secondary
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        visible: stepItem.index < 2
                        implicitHeight: 2
                        color: page.step > stepItem.index ? theme.accent : theme.colors.subtle
                    }
                }
            }
        }

        Label {
            objectName: "heading"
            Layout.fillWidth: true
            text: page.heading
            font.pixelSize: 22
            font.bold: true
            color: page.failed ? theme.colors.red : theme.foreground
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        ProgressBar {
            Layout.fillWidth: true
            visible: backend.busy
            from: 0
            to: 1
            value: Math.max(0, backend.progress)
            indeterminate: backend.progress < 0
            Material.accent: theme.accent
        }

        Label {
            Layout.fillWidth: true
            visible: backend.busy && text !== ""
            text: backend.state === "authorizing" ? qsTr("Enter your password in the prompt to allow writing to the drive.")
                                                   : backend.progressText
            color: theme.colors.secondary
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        Label {
            objectName: "message"
            Layout.fillWidth: true
            visible: !backend.busy && text !== ""
            text: backend.message
            color: page.failed ? theme.colors.red : theme.colors.secondary
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 12
            Button {
                visible: backend.busy && backend.state !== "restoring"
                text: qsTr("Cancel")
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: page.cancelRequested()
            }
            AccentButton {
                visible: backend.state === "done" || backend.state === "restored"
                text: qsTr("Eject")
                onClicked: backend.ejectDrive()
            }
            Button {
                objectName: "dismiss"
                visible: page.finished
                text: page.failed ? qsTr("Back") : qsTr("Done")
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: backend.dismiss()
            }
        }
    }
}
