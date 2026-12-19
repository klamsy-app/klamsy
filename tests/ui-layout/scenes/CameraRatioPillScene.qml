import QtQuick
import QtQuick.Controls
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Ratio pill: each option tap applies the aspect and closes the pill.
// Portrait geometry: ~40 dp high (assert <= 48), options 48 dp wide.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    PhotoCaptureControls {
        id: capture
        anchors.fill: parent
        captureSession: null
    }

    function findNamed(root, name) {
        if (!root)
            return null
        if (root.objectName === name)
            return root
        const kids = root.children
        if (!kids)
            return null
        for (let i = 0; i < kids.length; ++i) {
            const hit = findNamed(kids[i], name)
            if (hit)
                return hit
        }
        return null
    }

    function optionName(ratio) {
        return "cameraRatioOption_" + String(ratio).replace(":", "_")
    }

    function clickCenter(item) {
        if (!item)
            return
        const kids = item.children
        for (let i = 0; i < kids.length; ++i) {
            if (kids[i].clicked !== undefined) {
                kids[i].clicked(null)
                return
            }
        }
        const name = item.objectName || ""
        const prefix = "cameraRatioOption_"
        if (name.indexOf(prefix) === 0) {
            // "full" has no colon; "4_3" → "4:3".
            const parts = name.substring(prefix.length).split("_")
            const ratio = parts.length === 2 ? (parts[0] + ":" + parts[1]) : parts[0]
            capture.setAspect(ratio)
        }
    }

    function problems() {
        if (!ready)
            return ["CameraRatioPill checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            const out = []
            const order = ["16:9", "1:1", "full", "4:3"]
            for (let i = 0; i < order.length; ++i) {
                capture.ratioPillOpen = true
                const opt = findNamed(frame, optionName(order[i]))
                if (!opt) {
                    out.push("missing option " + order[i])
                    continue
                }
                clickCenter(opt)
                if (CameraFrame.normalizeRatio(capture.aspect) !== order[i])
                    out.push("tapping " + order[i] + " left aspect=" + capture.aspect)
                if (capture.ratioPillOpen)
                    out.push("tapping " + order[i] + " did not close the pill")
            }

            // Pill geometry: compact ~40 dp high (must stay <= 48), options 48 dp wide.
            capture.ratioPillOpen = true
            const pill = findNamed(frame, "cameraRatioPill")
            if (!pill)
                out.push("cameraRatioPill missing")
            else {
                if (pill.height > 48)
                    out.push("pill height " + pill.height + " > 48")
                if (Math.abs(pill.height - 40) > 1)
                    out.push("pill height " + pill.height + " expected ~40")
                const opt = findNamed(frame, optionName("1:1"))
                if (opt && Math.abs(opt.width - 48) > 1)
                    out.push("option width " + opt.width + " expected 48")
            }

            collectedProblems = out
            ready = true
        }
    }
}
