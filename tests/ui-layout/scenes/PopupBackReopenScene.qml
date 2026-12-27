import QtQuick
import QtQuick.Controls
import "../../../qml"

// Open → close → open again must show the popup, at any turn of the phone: Settings from the ⋮,
// the picker and the photo's facts
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property var rotations: [0, 90, 270]
    readonly property int insetTop: 24
    readonly property int insetBottom: 48

    Component.onCompleted: {
        if (typeof systemBarsInsets !== "undefined" && systemBarsInsets) {
            systemBarsInsets.top = insetTop
            systemBarsInsets.bottom = insetBottom
            systemBarsInsets.left = 0
            systemBarsInsets.right = 0
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Button {
        id: moreButton
        objectName: "anchorMoreButton"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: 8
        anchors.topMargin: 24
        width: 48
        height: 48
        text: "⋮"
    }

    Rectangle {
        id: packChip
        objectName: "testPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 24
        width: 160
        height: 36
        radius: Theme.radiusControl
        color: Theme.surface2
    }

    Button {
        id: infoButton
        objectName: "photoInfoButton"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 48 + Theme.space2
        width: 64
        height: 48
        text: "i"
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
    }

    // Shown, its way in still running or not
    function menuIsOpen() {
        return !!actionsMenu.settingsPage && actionsMenu.settingsPage.visible
    }

    function problems() {
        if (!ready)
            return ["PopupBackReopen checks not finished"]
        return collectedProblems
    }

    property var packPicker: null
    property var photoInfoSheet: null
    Component {
        id: packPickerComponent
        PackPickerSheet { }
    }
    Component {
        id: photoInfoComponent
        PhotoInfoSheet { objectName: "photoInfoSheet" }
    }

    function ensurePackPicker() {
        if (!packPicker)
            packPicker = packPickerComponent.createObject(frame)
        return packPicker
    }

    function ensurePhotoInfo() {
        if (!photoInfoSheet)
            photoInfoSheet = photoInfoComponent.createObject(frame)
        return photoInfoSheet
    }

    Timer {
        id: stepTimer
        interval: 60
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        // 0 set rot, 1 open, 2 back, 3 reopen, 17 picker, 18 photo info
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                deviceOrientation.rotation = rot
                phase = 1
                return
            }
            if (phase === 1) {
                actionsMenu.openFrom(moreButton)
                phase = 2
                stepTimer.interval = 400
                return
            }
            if (phase === 2) {
                if (!menuIsOpen())
                    out.push("Settings @" + rot + ": did not open")
                else
                    actionsMenu.settingsPage.goUp()
                phase = 3
                return
            }
            if (phase === 3) {
                if (menuIsOpen())
                    out.push("Settings @" + rot + ": still open after Back")
                actionsMenu.openFrom(moreButton)
                phase = 4
                return
            }
            if (phase === 4) {
                if (!menuIsOpen())
                    out.push("Settings @" + rot + ": did not reopen after Back")
                actionsMenu.closeSettings()
                phase = 17
                return
            }
            if (phase === 17) {
                stepTimer.repeat = false
                const picker = ensurePackPicker()
                picker.openFrom(packChip)
                Qt.callLater(function() {
                    if (!picker.overlayOpen)
                        out.push("packPicker @" + rot + ": did not open")
                    picker.close()
                    picker.openFrom(packChip)
                    Qt.callLater(function() {
                        if (!picker.overlayOpen)
                            out.push("packPicker @" + rot + ": did not reopen")
                        picker.close()
                        // After pack picker, ⋮ must still open.
                        actionsMenu.openFrom(moreButton)
                        Qt.callLater(function() {
                            if (!menuIsOpen())
                                out.push("menu @" + rot + ": dead after pack picker")
                            actionsMenu.closeSettings()
                            phase = 18
                            stepTimer.repeat = true
                            stepTimer.interval = 80
                            stepTimer.start()
                        })
                    })
                })
                return
            }
            if (phase === 18) {
                stepTimer.repeat = false
                const sheet = ensurePhotoInfo()
                sheet.details = {
                    name: "IMG_test.jpg",
                    width: 100,
                    height: 100,
                    bytes: 1000,
                    lastModified: new Date(),
                    folder: "/tmp"
                }
                sheet.openFrom(infoButton)
                Qt.callLater(function() {
                    if (!(sheet.opened || sheet.visible))
                        out.push("photoInfo @" + rot + ": did not open")
                    sheet.close()
                    sheet.openFrom(infoButton)
                    Qt.callLater(function() {
                        if (!(sheet.opened || sheet.visible))
                            out.push("photoInfo @" + rot + ": did not reopen after close")
                        sheet.close()
                        actionsMenu.openFrom(moreButton)
                        Qt.callLater(function() {
                            if (!menuIsOpen())
                                out.push("menu @" + rot + ": dead after photo info sheet")
                            actionsMenu.closeSettings()
                            rotIndex += 1
                            phase = 0
                            stepTimer.interval = 60
                            if (rotIndex >= frame.rotations.length) {
                                collectedProblems = out
                                ready = true
                            } else {
                                stepTimer.repeat = true
                                stepTimer.start()
                            }
                        })
                    })
                })
            }
        }
    }
}
