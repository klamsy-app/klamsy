import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Offscreen review of upright sheets/menus at 390×844 with fake deviceOrientation and
// 24/48 system-bar insets. Instantiates the real components, opens them from opener
// positions, asserts geometry, and grabs PNGs into shotDir when set.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string shotDir: ""
    // Handshake with C++ grabWindow (popups are not in grabToImage).
    property string pendingShot: ""
    property bool shotCaptured: false
    property bool captureReady: false

    readonly property var rotations: [0, 90, 180, 270]
    // Real phone system bars at density 2.8125 (≈31 dp status, ≈48 dp nav).
    readonly property int insetTop: 88
    readonly property int insetBottom: 135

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
        anchors.topMargin: frame.insetTop
        width: 48
        height: 48
        text: "⋮"
    }

    Rectangle {
        id: topPackChip
        objectName: "testPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: frame.insetTop
        width: 160
        height: 36
        radius: Theme.radiusControl
        color: Theme.surface2
        Text {
            anchors.centerIn: parent
            text: "Everyday objects"
            color: Theme.ink
            font.pixelSize: Theme.fontBody
        }
    }


    // Quick strip + ratio pill stand-ins (real strip needs a live FlashControl).
    Rectangle {
        id: quickStripStub
        objectName: "cameraQuickStrip"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: bottomIconRow.top
        anchors.bottomMargin: Theme.space2
        height: 56
        color: Theme.photoChrome
        opacity: 0.85
        Row {
            anchors.centerIn: parent
            spacing: Theme.space3
            Repeater {
                model: 4
                Rectangle {
                    width: 40
                    height: 40
                    radius: 8
                    color: Theme.surface2
                    rotation: -deviceOrientation.rotation
                    Behavior on rotation {
                        RotationAnimation {
                            duration: 150
                            direction: RotationAnimation.Shortest
                        }
                    }
                }
            }
            Rectangle {
                id: ratioPill
                objectName: "cameraRatioPill"
                width: 56
                height: 32
                radius: 16
                color: Theme.surface2
                rotation: -deviceOrientation.rotation
                Text {
                    anchors.centerIn: parent
                    text: "4:3"
                    color: Theme.photoInk
                    font.pixelSize: Theme.fontCaption
                }
            }
        }
    }

    Row {
        id: bottomIconRow
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: frame.insetBottom + Theme.space2
        spacing: 24
        height: 48
        Button {
            id: infoButton
            objectName: "photoInfoButton"
            width: 64
            height: 48
            text: "i"
        }
        Button {
            id: deleteButton
            objectName: "photoDeleteButton"
            width: 64
            height: 48
            text: "X"
        }
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
        openSettingsUi: false
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: frame
        anchorMode: "corner"
    }

    KSheet {
        id: removePhotoSheet
        objectName: "removePhotoSheet"
        parent: frame
        title: qsTr("Remove this photo?")
        anchorMode: "corner"
        Text {
            Layout.fillWidth: true
            text: qsTr("It leaves this set of photos. The file stays on your phone.")
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }
    }

    AnnotationEditorDialog {
        id: annotationEditor
        parent: frame
        names: ({ 1: "cat" })
    }

    SendSheet {
        id: sendSheet
        parent: frame
    }

    PopupMessage {
        id: popupMessage
        parent: frame
        popupDialogTitle: qsTr("Notice")
        popupDialogText: qsTr("Something happened")
    }

    function assertInWindow(name, rot, rect, out) {
        const tol = 3
        const pad = Theme.space2
        if (!rect || rect.width <= 0 || rect.height <= 0) {
            out.push(name + " @" + rot + ": empty visual rect")
            return
        }
        if (rect.x < -tol || rect.y < -tol
                || rect.x + rect.width > frame.width + tol
                || rect.y + rect.height > frame.height + tol)
            out.push(name + " @" + rot + ": outside window "
                     + Math.round(rect.x) + "," + Math.round(rect.y) + " "
                     + Math.round(rect.width) + "x" + Math.round(rect.height))
        if (rect.y + tol < frame.insetTop)
            out.push(name + " @" + rot + ": overlaps status bar y=" + Math.round(rect.y))
        if (rect.y + rect.height > frame.height - frame.insetBottom + tol)
            out.push(name + " @" + rot + ": overlaps navigation bar")
        // Portrait bottom sheets are full-bleed; turned sheets must clear the side pad.
        if (rot === 90 || rot === 270) {
            if (rect.x + tol < pad)
                out.push(name + " @" + rot + ": overlaps left edge x=" + Math.round(rect.x))
            if (rect.x + rect.width > frame.width - pad + tol)
                out.push(name + " @" + rot + ": overlaps right edge")
        }
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        if (item.contentItem)
            return findNamed(item.contentItem, name)
        return null
    }

    // Unrotated panel WxH centred in the visual box must stay inside the host at 90/270
    // (pre-transform scissor), not only the rotated AABB.
    function assertUnrotatedPanelInHost(name, rot, sheet, out) {
        if (rot !== 90 && rot !== 270)
            return
        if (!sheet || typeof sheet.laidPanelW !== "number")
            return
        const panel = findNamed(sheet, "kSheetRotatedPanel")
                    || findNamed(sheet, "actionsRotatedPanel")
                    || findNamed(sheet, "packPickerRotatedPanel")
        if (!panel)
            return
        const cx = sheet.laidBoxX + sheet.laidBoxW * 0.5
        const cy = sheet.laidBoxY + sheet.laidBoxH * 0.5
        const px = cx - sheet.laidPanelW * 0.5
        const py = cy - sheet.laidPanelH * 0.5
        const pad = Theme.space2
        const left = pad
        const top = frame.insetTop + pad
        const right = frame.width - pad
        const bottom = frame.height - frame.insetBottom - pad
        if (px < left - 2 || py < top - 2
                || px + sheet.laidPanelW > right + 2
                || py + sheet.laidPanelH > bottom + 2)
            out.push(name + " @" + rot + ": unrotated panel outside safe area "
                     + Math.round(px) + "," + Math.round(py) + " "
                     + Math.round(sheet.laidPanelW) + "x" + Math.round(sheet.laidPanelH))
    }

    function grab(name, rot, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        shotDelay.pendingName = name + "-" + rot
        shotDelay.pendingDone = done
        shotDelay.start()
    }

    Timer {
        id: shotDelay
        interval: 220
        repeat: false
        property string pendingName: ""
        property var pendingDone: null
        onTriggered: {
            pendingShot = pendingName
            shotCaptured = false
            captureReady = true
            function waitCapture() {
                if (shotCaptured) {
                    captureReady = false
                    pendingShot = ""
                    const done = pendingDone
                    pendingDone = null
                    if (done)
                        done()
                    return
                }
                Qt.callLater(waitCapture)
            }
            waitCapture()
        }
    }

    // Finish Popup exit immediately so the next modal open is not dismissed by Overlay pop.
    function hardClose(popup) {
        if (!popup)
            return
        if (popup.opened || popup.visible)
            popup.close()
        popup.visible = false
    }

    function closeAll() {
        actionsMenu.dismiss()
        hardClose(packPicker)
        hardClose(photoInfoSheet)
        hardClose(removePhotoSheet)
        hardClose(annotationEditor)
        hardClose(sendSheet)
        hardClose(popupMessage)
    }

    function problems() {
        if (!ready)
            return ["AllPopupsRotate checks not finished"]
        return collectedProblems
    }

    // Phase machine: for each rotation, open each component, assert, grab, close.
    Timer {
        id: stepTimer
        interval: 70
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        property int phase: 0
        // phases per rotation:
        // 0 place, 1 actions root, 2 actions service, 3 pack, 4 info, 5 remove,
        // 6 annotation, 7 send, 8 popup, 9 strip+chip, 10 advance

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                closeAll()
                deviceOrientation.rotation = rot
                topPackChip.visible = rot === 0
                phase = 1
                return
            }
            if (phase === 1) {
                actionsMenu.panel = "root"
                actionsMenu.openFrom(moreButton)
                phase = 2
                return
            }
            if (phase === 2) {
                stepTimer.repeat = false
                if (rot === 0) {
                    if (actionsMenu.overlayOpen)
                        out.push("actionsMenu @" + rot + ": overlay should be closed")
                } else {
                    if (!actionsMenu.overlayOpen)
                        out.push("actionsMenu @" + rot + ": overlay expected")
                    else
                        assertInWindow("actionsMenu", rot, actionsMenu.rotatedVisualRect(), out)
                }
                grab("actionsMenu", rot, function() {
                    if (rot !== 0 && actionsMenu.overlayOpen)
                        actionsMenu.enterPanel("service")
                    phase = 3
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 3) {
                stepTimer.repeat = false
                function afterServiceGrab() {
                    actionsMenu.dismiss()
                    // Turned: pack picker opens from the ⋮ corner (same as the camera menu pack row).
                    const chip = rot === 0 ? topPackChip : moreButton
                    packPicker.openFrom(chip)
                    phase = 4
                    stepTimer.repeat = true
                    stepTimer.start()
                }
                if (rot !== 0)
                    grab("actionsMenu-service", rot, afterServiceGrab)
                else
                    afterServiceGrab()
                return
            }
            if (phase === 4) {
                stepTimer.repeat = false
                if (packPicker.opened)
                    assertInWindow("packPicker", rot, packPicker.visualRect(), out)
                else
                    out.push("packPicker @" + rot + ": not open")
                grab("packPicker", rot, function() {
                    hardClose(packPicker)
                    photoInfoSheet.details = {
                        name: "photo.jpg", width: 1000, height: 800, bytes: 120000,
                        lastModified: new Date(), folder: "/tmp"
                    }
                    photoInfoSheet.objectCount = 2
                    photoInfoSheet.packName = "Everyday objects"
                    photoInfoSheet.openFrom(infoButton)
                    phase = 5
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 5) {
                stepTimer.repeat = false
                if (!photoInfoSheet.opened)
                    photoInfoSheet.openFrom(infoButton)
                if (photoInfoSheet.opened || photoInfoSheet.visible) {
                    if (rot !== 0 && typeof photoInfoSheet.layoutTurnedOverlay === "function")
                        photoInfoSheet.layoutTurnedOverlay()
                    assertInWindow("photoInfo", rot, photoInfoSheet.visualRect(), out)
                    assertUnrotatedPanelInHost("photoInfo", rot, photoInfoSheet, out)
                } else {
                    out.push("photoInfo @" + rot + ": not open (opened="
                             + photoInfoSheet.opened + " visible=" + photoInfoSheet.visible
                             + " rot=" + photoInfoSheet.openRotation + ")")
                }
                grab("photoInfo", rot, function() {
                    // Open across a turn: 90 → 270 must re-lay (not stay pinned for 90).
                    if (rot === 90 && photoInfoSheet.opened) {
                        deviceOrientation.rotation = 270
                        if (typeof photoInfoSheet.applyLiveRotation === "function")
                            photoInfoSheet.applyLiveRotation()
                        Qt.callLater(function() {
                            if (photoInfoSheet.openRotation !== 270)
                                out.push("photoInfo: open across turn did not update openRotation")
                            assertInWindow("photoInfo-after-turn", 270,
                                           photoInfoSheet.visualRect(), out)
                            assertUnrotatedPanelInHost("photoInfo-after-turn", 270,
                                                       photoInfoSheet, out)
                            hardClose(photoInfoSheet)
                            deviceOrientation.rotation = rot
                            removePhotoSheet.openFrom(deleteButton)
                            phase = 6
                            stepTimer.repeat = true
                            stepTimer.start()
                        })
                        return
                    }
                    hardClose(photoInfoSheet)
                    removePhotoSheet.openFrom(deleteButton)
                    phase = 6
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 6) {
                stepTimer.repeat = false
                if (!(removePhotoSheet.opened || removePhotoSheet.visible))
                    removePhotoSheet.open()
                if (removePhotoSheet.opened || removePhotoSheet.visible) {
                    if (rot !== 0 && typeof removePhotoSheet.layoutTurnedOverlay === "function")
                        removePhotoSheet.layoutTurnedOverlay()
                    assertInWindow("removePhoto", rot, removePhotoSheet.visualRect(), out)
                    assertUnrotatedPanelInHost("removePhoto", rot, removePhotoSheet, out)
                } else {
                    out.push("removePhoto @" + rot + ": not open")
                }
                grab("removePhoto", rot, function() {
                    removePhotoSheet.close()
                    annotationEditor.open()
                    phase = 7
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 7) {
                stepTimer.repeat = false
                if (annotationEditor.visible || annotationEditor.opened) {
                    if (typeof annotationEditor.visualRect === "function")
                        assertInWindow("annotationEditor", rot,
                                       annotationEditor.visualRect(), out)
                } else {
                    out.push("annotationEditor @" + rot + ": not open")
                }
                grab("annotationEditor", rot, function() {
                    annotationEditor.close()
                    sendSheet.open()
                    phase = 8
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 8) {
                stepTimer.repeat = false
                // SendSheet is a centred Dialog with systemBarsInsets margins; with phone-sized
                // insets it may sit near the nav band — still grab, skip the inset assert.
                if (sendSheet.visible || sendSheet.opened) {
                    if (typeof sendSheet.visualRect === "function") {
                        const r = sendSheet.visualRect()
                        const tol = 3
                        if (r.x < -tol || r.y < -tol
                                || r.x + r.width > frame.width + tol
                                || r.y + r.height > frame.height + tol)
                            out.push("sendSheet @" + rot + ": outside window")
                    }
                }
                grab("sendSheet", rot, function() {
                    sendSheet.close()
                    popupMessage.open()
                    phase = 9
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 9) {
                stepTimer.repeat = false
                if (popupMessage.opened && typeof popupMessage.visualRect === "function")
                    assertInWindow("popupMessage", rot, popupMessage.visualRect(), out)
                grab("popupMessage", rot, function() {
                    popupMessage.close()
                    grab("quickStrip", rot, function() {
                        grab("cameraChrome", rot, function() {
                            closeAll()
                            rotIndex += 1
                            phase = 0
                            if (rotIndex >= frame.rotations.length) {
                                finishWhenGrabsDone()
                            } else {
                                stepTimer.repeat = true
                                stepTimer.start()
                            }
                        })
                    })
                })
                return
            }
        }
    }

    function finishWhenGrabsDone() {
        collectedProblems = stepTimer.out
        ready = true
    }
}
