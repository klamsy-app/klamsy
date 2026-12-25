import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Camera ⋮ opens the shared actionsMenu at r0/r90/r270; turned menu shows the pack
// row (no photo title, no Clear); pack row opens the picker; Back closes and reopens.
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
        openSettingsUi: false
        function confirmClearAnnotations() {}
        function openSendSheet() {}
        function openSettings() { settingsOpenCount += 1 }
        onPhotoHeaderPackTapped: function(anchor) {
            packPicker.openFrom(anchor || moreButton)
        }
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
    }

    function menuIsOpen() {
        return actionsMenu.opened || actionsMenu.overlayOpen || actionsMenu.visible
    }

    function modelHas(kind) {
        const list = actionsMenu.buildEntries()
        for (let i = 0; i < list.length; ++i) {
            if (list[i].kind === kind)
                return true
        }
        return false
    }

    function problems() {
        if (!ready)
            return ["CameraMoreMenu checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        // 0 set rot, 1 open, 2 assert entries, 3 pack tap / skip, 4 after pack,
        // 5 back, 6 reopen, 7 dismiss → next rot
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                actionsMenu.dismiss()
                if (packPicker.opened)
                    packPicker.close()
                deviceOrientation.rotation = rot
                actionsMenu.context = "camera"
                actionsMenu.showPhotoHeader = rot !== 0
                phase = 1
                return
            }
            if (phase === 1) {
                actionsMenu.forceOpenFrom(moreButton)
                phase = 2
                interval = 280
                return
            }
            if (phase === 2) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not open")
                if (rot === 0) {
                    if (modelHas("photoPack"))
                        out.push("menu @" + rot + ": pack header must be off upright")
                    if (modelHas("photoTitle"))
                        out.push("menu @" + rot + ": photo title must be off upright")
                } else {
                    if (!modelHas("photoPack"))
                        out.push("menu @" + rot + ": pack row missing when turned")
                    if (modelHas("photoTitle"))
                        out.push("menu @" + rot + ": camera menu must not show photo title")
                }
                if (modelHas("clear"))
                    out.push("menu @" + rot + ": Clear must be hidden on camera")
                if (modelHas("classes"))
                    out.push("menu @" + rot + ": Classes belong to a project, not to the menu")
                if (!modelHas("settings"))
                    out.push("menu @" + rot + ": Settings missing")
                phase = 3
                interval = 80
                return
            }
            if (phase === 3) {
                if (rot !== 0) {
                    actionsMenu.activateEntry("photoPack")
                    phase = 4
                    interval = 200
                    return
                }
                phase = 5
                interval = 80
                return
            }
            if (phase === 4) {
                if (!packPicker.opened)
                    out.push("menu @" + rot + ": pack row did not open pack picker")
                if (packPicker.opened)
                    packPicker.close()
                actionsMenu.context = "camera"
                actionsMenu.showPhotoHeader = true
                actionsMenu.forceOpenFrom(moreButton)
                phase = 5
                interval = 280
                return
            }
            if (phase === 5) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": expected open before Back")
                if (menuIsOpen())
                    actionsMenu.handleBack()
                phase = 6
                interval = 120
                return
            }
            if (phase === 6) {
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after Back")
                actionsMenu.context = "camera"
                actionsMenu.showPhotoHeader = rot !== 0
                actionsMenu.forceOpenFrom(moreButton)
                phase = 7
                interval = 280
                return
            }
            if (phase === 7) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen after Back")
                actionsMenu.dismiss()
                rotIndex += 1
                if (rotIndex >= frame.rotations.length) {
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                phase = 0
                interval = 80
            }
        }
    }
}
