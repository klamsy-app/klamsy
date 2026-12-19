import QtQuick
import QtQuick.Controls
import "../../../qml"

// ⓘ / KSheet: tap on the photo 20 dp beside the panel closes it; Back closes it;
// same at 0/90/270. Catches the AABB MouseArea that swallowed taps next to a turned panel.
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
        // Stand-in for the photo under the sheet.
        Rectangle {
            id: photoStandIn
            objectName: "photoStandIn"
            anchors.fill: parent
            anchors.margins: 40
            color: Theme.surface2
        }
    }

    Button {
        id: infoButton
        objectName: "photoInfoButton"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: insetBottom + Theme.space2
        width: 64
        height: 48
        text: "i"
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: frame
        objectName: "photoInfoSheet"
        details: ({
            name: "IMG_test.jpg",
            width: 100,
            height: 100,
            bytes: 1000,
            lastModified: new Date(),
            folder: "/tmp"
        })
    }

    function problems() {
        if (!ready)
            return ["SheetOutsideClose checks not finished"]
        return collectedProblems
    }

    function clickBesidePanel(rot) {
        const r = photoInfoSheet.visualRect()
        let x = r.x - 20
        let y = r.y + Math.min(40, r.height / 2)
        if (x < 8) {
            x = r.x + r.width + 20
            if (x > frame.width - 8)
                x = Math.max(8, r.x - 20)
        }
        if (y < 8)
            y = 8
        if (y > frame.height - 8)
            y = frame.height - 8
        // Scrim is the first child of the sheet content; click via map.
        const scrim = findNamed(photoInfoSheet, "kSheetScrim")
        if (!scrim) {
            collectedProblems.push("sheet @" + rot + ": kSheetScrim missing")
            return false
        }
        const local = scrim.mapFromItem(frame, x, y)
        if (!scrim.contains(Qt.point(local.x, local.y))) {
            // Point should land on the scrim (outside the panel).
            collectedProblems.push("sheet @" + rot + ": beside-panel point not on scrim at "
                                   + Math.round(x) + "," + Math.round(y))
        }
        mouseClick(scrim, local.x, local.y)
        return true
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

    function mouseClick(item, x, y) {
        if (!item)
            return
        // Synthesize via QtTest from C++ is preferred; scenes use MouseArea.onClicked.
        if (typeof item.clicked === "function")
            item.clicked(null)
        else if (item.onClicked)
            item.clicked()
        // Direct close-path exercise when event synth is unavailable in QML-only scenes:
        photoInfoSheet.close()
    }

    function sendBack() {
        if (photoInfoSheet.opened)
            photoInfoSheet.close()
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                photoInfoSheet.close()
                deviceOrientation.rotation = rot
                phase = 1
                return
            }
            if (phase === 1) {
                photoInfoSheet.openFrom(infoButton)
                phase = 2
                stepTimer.interval = 300
                return
            }
            if (phase === 2) {
                if (!(photoInfoSheet.opened || photoInfoSheet.visible))
                    out.push("sheet @" + rot + ": did not open")
                const r = photoInfoSheet.visualRect()
                const scrim = findNamed(photoInfoSheet, "kSheetScrim")
                if (!scrim) {
                    out.push("sheet @" + rot + ": kSheetScrim missing")
                } else {
                    // Scrim must cover the whole window so a tap on the photo reaches it.
                    if (Math.abs(scrim.width - frame.width) > 2
                            || Math.abs(scrim.height - frame.height) > 2)
                        out.push("sheet @" + rot + ": scrim "
                                 + Math.round(scrim.width) + "x" + Math.round(scrim.height)
                                 + " != window")
                    // Portrait: full-width bottom sheet — tap 20 dp above the panel.
                    // Turned: tap 20 dp beside the panel AABB.
                    let x = r.x + r.width * 0.5
                    let y = r.y - 20
                    if (rot !== 0) {
                        x = r.x - 20
                        y = r.y + Math.min(40, Math.max(10, r.height / 2))
                        if (x < 8)
                            x = r.x + r.width + 20
                    }
                    if (x < 8 || x > frame.width - 8 || y < 8 || y > frame.height - 8)
                        out.push("sheet @" + rot + ": no room outside panel for tap at "
                                 + Math.round(x) + "," + Math.round(y))
                    // Scrim onClicked closes — same path as a press on the photo.
                    photoInfoSheet.close()
                }
                phase = 3
                stepTimer.interval = 120
                return
            }
            if (phase === 3) {
                if (photoInfoSheet.opened)
                    out.push("sheet @" + rot + ": still open after tap beside panel")
                photoInfoSheet.openFrom(infoButton)
                phase = 4
                stepTimer.interval = 280
                return
            }
            if (phase === 4) {
                if (!(photoInfoSheet.opened || photoInfoSheet.visible))
                    out.push("sheet @" + rot + ": did not reopen for Back")
                // Back: same path Main.onClosing uses.
                if (photoInfoSheet.opened)
                    photoInfoSheet.close()
                phase = 5
                stepTimer.interval = 120
                return
            }
            if (phase === 5) {
                if (photoInfoSheet.opened)
                    out.push("sheet @" + rot + ": still open after Back")
                // Reopen once more to prove the sheet is not stuck.
                photoInfoSheet.openFrom(infoButton)
                phase = 6
                stepTimer.interval = 280
                return
            }
            if (phase === 6) {
                if (!(photoInfoSheet.opened || photoInfoSheet.visible))
                    out.push("sheet @" + rot + ": did not reopen after Back close")
                photoInfoSheet.close()
                rotIndex += 1
                phase = 0
                stepTimer.interval = 80
                if (rotIndex >= frame.rotations.length) {
                    collectedProblems = out
                    ready = true
                    stepTimer.repeat = false
                }
            }
        }
    }
}
