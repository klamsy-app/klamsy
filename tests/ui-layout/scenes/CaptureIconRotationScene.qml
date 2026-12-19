import QtQuick
import QtQuick.Controls
import "../../../qml"

// Capture while turned: annotate chrome must already sit at the settled device angle
// (no 0→−90 tween that can freeze mid-way on a busy GUI thread).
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

    // Mirrors Main.qml: iconRotation always tracks the device, even before annotate shows.
    property bool photoAnnotateActive: false
    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property int iconRotateMs: 250

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    AnnotateToolbar {
        id: toolbar
        objectName: "annotateToolbar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 64
        visible: frame.photoAnnotateActive
        iconRotation: frame.iconRotation
        iconRotateMs: frame.iconRotateMs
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
        return null
    }

    function normRot(v) {
        let r = ((Number(v) % 360) + 360) % 360
        if (r > 180)
            r -= 360
        return r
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
            return ["CaptureIconRotation checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: {
            const out = []
            deviceOrientation.rotation = 90
            // Let the always-on iconRotation binding settle while the toolbar is still hidden.
            settleTimer.out = out
            settleTimer.start()
        }
    }

    Timer {
        id: settleTimer
        interval: 300
        repeat: false
        property var out: []
        onTriggered: {
            const settled = frame.iconRotation
            if (Math.abs(normRot(settled) - (-90)) > 1)
                out.push("iconRotation not −90 before annotate show (got "
                         + settled + ")")
            if (Math.abs(normRot(toolbar.iconRotation) - (-90)) > 1)
                out.push("toolbar.iconRotation not −90 while hidden (got "
                         + toolbar.iconRotation + ")")
            // Simulate capture → annotate handoff: icons must already be at −90.
            frame.photoAnnotateActive = true
            Qt.callLater(function() {
                const btn = findNamed(toolbar, "photoInfoButton")
                if (!btn) {
                    out.push("photoInfoButton missing after annotate show")
                } else {
                    const r = normRot(btn.rotation)
                    if (Math.abs(r - (-90)) > 1)
                        out.push("annotate icon not at settled −90 after show (got "
                                 + Math.round(btn.rotation) + ")")
                }
                collectedProblems = out
                requestShot("capture-icons-90", function() {
                    ready = true
                })
            })
        }
    }
}
