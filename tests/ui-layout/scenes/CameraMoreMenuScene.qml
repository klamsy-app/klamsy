import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// The camera's ⋮ opens Settings at any turn of the phone; turned, its first row is the model
// under the title, which opens the picker
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int insetTop: 24
    readonly property var rotations: [0, 90, 270]
    readonly property string packName: "Everyday objects (COCO)"

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    KButton {
        id: moreButton
        objectName: "cameraMoreButton"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: Theme.space2
        anchors.topMargin: frame.insetTop
        width: Theme.tapTarget
        height: Theme.tapTarget
        variant: "icon"
        overPhoto: true
        iconSource: "qrc:/icons/material/more_vert.svg"
        rotation: deviceOrientation ? -deviceOrientation.rotation : 0
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
        context: "camera"
        showPhotoHeader: deviceOrientation && deviceOrientation.rotation !== 0
        photoHeaderTitle: qsTr("Camera")
        photoHeaderSubtitle: frame.packName
        onPhotoHeaderPackTapped: function(anchor) {
            packPicker.openFrom(anchor || moreButton)
        }
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
    }

    function settingsOpened() {
        return !!actionsMenu.settingsPage && actionsMenu.settingsPage.opened
    }

    function hasRow(id) {
        return actionsMenu.settingsPage.sections.some(section => section.id === id)
    }

    function problems() {
        if (!ready)
            return ["CameraMoreMenu checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 400
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        // 0 set rot, 1 open, 2 assert rows, 3 after the model's row, 4 closed
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]
            if (phase === 0) {
                deviceOrientation.rotation = rot
                actionsMenu.context = "camera"
                phase = 1
            } else if (phase === 1) {
                actionsMenu.openFrom(moreButton)
                phase = 2
            } else if (phase === 2) {
                if (!settingsOpened()) {
                    out.push("@" + rot + ": Settings did not open")
                    phase = 4
                    return
                }
                if (hasRow("photo") !== (rot !== 0))
                    out.push("@" + rot + ": the model's row is " + (rot ? "missing" : "there"))
                if (!hasRow("projects"))
                    out.push("@" + rot + ": Projects missing")
                if (rot !== 0) {
                    actionsMenu.settingsPage.actionRequested("photo")
                    phase = 3
                    return
                }
                actionsMenu.settingsPage.goUp()
                phase = 4
            } else if (phase === 3) {
                if (!packPicker.opened && !packPicker.overlayOpen)
                    out.push("@" + rot + ": the model's row did not open the picker")
                packPicker.close()
                phase = 4
            } else {
                if (settingsOpened())
                    out.push("@" + rot + ": Settings still open")
                rotIndex += 1
                phase = 0
                if (rotIndex >= frame.rotations.length) {
                    collectedProblems = out
                    ready = true
                    stop()
                }
            }
        }
    }
}
