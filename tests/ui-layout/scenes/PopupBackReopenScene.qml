import QtQuick
import QtQuick.Controls
import "../../../qml"

// Open → close (Back / outside / item / submenu+outside / rotation) → open again must
// show the popup. Catches Qt Menu stuck visible-after-close and pack picker / sheet reopen.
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
        openSettingsUi: false
    }

    function menuIsOpen() {
        return actionsMenu.opened || actionsMenu.overlayOpen || actionsMenu.visible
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
        // 0 set rot, 1 open, 2 back, 3 reopen, 4 dismiss+outside, 5 item, 6 submenu+outside,
        // 7 rotation-while-open, 8 pack picker, 9 photo info
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                actionsMenu.dismiss()
                deviceOrientation.rotation = rot
                phase = 1
                return
            }
            if (phase === 1) {
                actionsMenu.forceOpenFrom(moreButton)
                phase = 2
                stepTimer.interval = 280
                return
            }
            if (phase === 2) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not open (opened="
                             + actionsMenu.opened + " overlay="
                             + actionsMenu.overlayOpen + " visible="
                             + actionsMenu.visible + ")")
                if (menuIsOpen())
                    actionsMenu.handleBack()
                phase = 3
                stepTimer.interval = 120
                return
            }
            if (phase === 3) {
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after Back")
                actionsMenu.forceOpenFrom(moreButton)
                phase = 4
                stepTimer.interval = 280
                return
            }
            if (phase === 4) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen after Back")
                // Outside / dismiss close, then reopen.
                actionsMenu.dismiss()
                phase = 5
                stepTimer.interval = 100
                return
            }
            if (phase === 5) {
                // visible can linger through an exit transition; opened/overlay are the stuck state.
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after dismiss/outside")
                actionsMenu.forceOpenFrom(moreButton)
                phase = 6
                stepTimer.interval = 280
                return
            }
            if (phase === 6) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen after outside close")
                // Choose an item (settings counts without UI).
                actionsMenu.activateEntry("settings")
                phase = 7
                stepTimer.interval = 120
                return
            }
            if (phase === 7) {
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after choosing an item")
                actionsMenu.forceOpenFrom(moreButton)
                phase = 8
                stepTimer.interval = 280
                return
            }
            if (phase === 8) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen after choosing an item")
                // Submenu then outside.
                if (actionsMenu.panel === "root")
                    actionsMenu.enterPanel("service")
                phase = 9
                stepTimer.interval = 200
                return
            }
            if (phase === 9) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": submenu did not stay open")
                actionsMenu.dismiss()
                phase = 10
                stepTimer.interval = 100
                return
            }
            if (phase === 10) {
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after submenu outside")
                actionsMenu.forceOpenFrom(moreButton)
                phase = 11
                stepTimer.interval = 280
                return
            }
            if (phase === 11) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen after submenu outside")
                // Turn while open (0→90, 90→0, 90→270 covered across rotIndex passes).
                const nextRot = rot === 0 ? 90 : (rot === 90 ? 0 : 90)
                deviceOrientation.rotation = nextRot
                phase = 12
                stepTimer.interval = 220
                return
            }
            if (phase === 12) {
                // Menu may close or re-lay out on turn; ⋮ must still open unconditionally.
                actionsMenu.forceOpenFrom(moreButton)
                phase = 13
                stepTimer.interval = 280
                return
            }
            if (phase === 13) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": dead after rotation-while-open (forceOpen failed)")
                actionsMenu.dismiss()
                // Settings path: open → settings item → close → ⋮ again.
                actionsMenu.forceOpenFrom(moreButton)
                phase = 14
                stepTimer.interval = 280
                return
            }
            if (phase === 14) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": did not reopen before settings path")
                actionsMenu.activateEntry("settings")
                phase = 15
                stepTimer.interval = 120
                return
            }
            if (phase === 15) {
                if (actionsMenu.opened || actionsMenu.overlayOpen)
                    out.push("menu @" + rot + ": still open after settings")
                actionsMenu.forceOpenFrom(moreButton)
                phase = 16
                stepTimer.interval = 280
                return
            }
            if (phase === 16) {
                if (!menuIsOpen())
                    out.push("menu @" + rot + ": dead after Settings close")
                deviceOrientation.rotation = rot
                actionsMenu.dismiss()
                phase = 17
                stepTimer.interval = 80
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
                        actionsMenu.forceOpenFrom(moreButton)
                        Qt.callLater(function() {
                            if (!menuIsOpen())
                                out.push("menu @" + rot + ": dead after pack picker")
                            actionsMenu.dismiss()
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
                        actionsMenu.forceOpenFrom(moreButton)
                        Qt.callLater(function() {
                            if (!menuIsOpen())
                                out.push("menu @" + rot + ": dead after photo info sheet")
                            actionsMenu.dismiss()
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
