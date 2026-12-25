import QtQuick
import QtQuick.Controls
import "../../../qml"

// The full-screen pages of Settings: the list, a project, the models, a built-in and an added one.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "list"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property string targetObjectName: "settingsVisualBox"
    readonly property string themeProbeToken: "none"

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
        aboutTitle: qsTranslate("ActionsMenu", "About %1").arg("Klamsy")
        diagnostics: [{ kind: "backup", title: qsTr("Backup") }]
    }

    Timer {
        interval: 100
        running: true
        onTriggered: {
            // A project is always open in the app
            dataController.openProject(1)
            settingsDialog.open()
            if (frame.variant === "project") {
                settingsDialog.projectId = 1
                settingsDialog.currentSection = "project"
            } else if (frame.variant === "models") {
                settingsDialog.currentSection = "models"
            } else if (frame.variant === "model-builtin") {
                settingsDialog.openModel("builtin")
            } else if (frame.variant === "model-added") {
                settingsDialog.openModel("coco")
            }
            settingsDialog.layoutTurned()
            settle.start()
        }
    }
    // The tick of a check box is drawn over time: a picture taken at once differs from the next
    Timer {
        id: settle
        interval: 700
        onTriggered: frame.ready = true
    }
}
