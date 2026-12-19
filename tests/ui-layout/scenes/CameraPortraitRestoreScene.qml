import QtQuick
import QtQuick.Controls
import "../../../qml"

// Window 844×390 (landscape) then back to 390×844: camera chrome must return to the
// same portrait-locked positions (four-dots / shutter / last-photo).
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string shotDir: ""
    property string pendingShot: ""
    property bool shotCaptured: false
    property bool captureReady: false
    property var portraitSnap: null

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    PhotoCaptureControls {
        id: capture
        anchors.fill: parent
        objectName: "cameraCaptureControls"
    }

    function findNamed(root, name) {
        if (!root)
            return null
        if (root.objectName === name)
            return root
        const kids = root.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        return null
    }

    function controlSnap() {
        const names = ["cameraQuickSettingsButton", "cameraShutter", "cameraLastPhotoTile",
                       "cameraPackChip"]
        const out = {}
        for (let i = 0; i < names.length; ++i) {
            const item = findNamed(capture, names[i])
            if (!item || !item.visible) {
                out[names[i]] = null
                continue
            }
            const p = item.mapToItem(frame, 0, 0)
            out[names[i]] = {
                x: Math.round(p.x), y: Math.round(p.y),
                w: Math.round(item.width), h: Math.round(item.height)
            }
        }
        return out
    }

    function compareSnaps(a, b, out) {
        const keys = Object.keys(a)
        for (let i = 0; i < keys.length; ++i) {
            const k = keys[i]
            const left = a[k]
            const right = b[k]
            if (!left && !right)
                continue
            if (!left || !right) {
                out.push(k + ": visibility changed after landscape cycle")
                continue
            }
            if (Math.abs(left.x - right.x) > 1 || Math.abs(left.y - right.y) > 1
                    || Math.abs(left.w - right.w) > 1 || Math.abs(left.h - right.h) > 1)
                out.push(k + ": " + right.x + "," + right.y + " " + right.w + "x" + right.h
                         + " != portrait " + left.x + "," + left.y + " " + left.w + "x" + left.h)
        }
    }

    function requestShot(name, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        shotDelay.pendingName = name
        shotDelay.pendingDone = done
        shotDelay.start()
    }

    Timer {
        id: shotDelay
        interval: 180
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

    function problems() {
        if (!ready)
            return ["CameraPortraitRestore checks not finished"]
        return collectedProblems
    }

    // phases: 0 settle portrait, 1 snap+go landscape, 2 mid landscape, 3 back portrait,
    // 4 settle portrait, 5 compare
    Timer {
        id: stepTimer
        interval: 220
        running: true
        repeat: true
        property int phase: 0
        onTriggered: {
            if (phase === 0) {
                deviceOrientation.rotation = 0
                phase = 1
                return
            }
            if (phase === 1) {
                portraitSnap = controlSnap()
                stepTimer.repeat = false
                requestShot("camera-portrait-before", function() {
                    frame.width = 844
                    frame.height = 390
                    phase = 2
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 2) {
                stepTimer.repeat = false
                requestShot("camera-landscape-mid", function() {
                    frame.width = 390
                    frame.height = 844
                    phase = 3
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 3) {
                // Extra settle after returning to portrait.
                phase = 4
                return
            }
            if (phase === 4) {
                const after = controlSnap()
                const out = []
                compareSnaps(portraitSnap, after, out)
                if (Theme.dialogBackdrop.a < 0.99)
                    out.push("Theme.dialogBackdrop must be opaque")
                collectedProblems = out
                stepTimer.repeat = false
                requestShot("camera-portrait-after", function() {
                    ready = true
                })
            }
        }
    }
}
