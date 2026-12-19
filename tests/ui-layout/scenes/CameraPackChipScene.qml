import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Pack chip at rotation 0: top-centre. At rotation 90/270: chip hidden; ⋮ stays at
// top-right (counter-rotated). No edge pack chip — the pack row lives in the menu.
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []

    readonly property string packName: "Everyday objects (COCO)"
    readonly property int chipHeight: 36
    readonly property int iconRotateMs: 250
    readonly property int fadeOutMs: 150
    readonly property int fadeInMs: 200

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    PhotoCaptureControls {
        id: capture
        anchors.fill: parent
        captureSession: null
    }

    // Drive the pack chip label through the same packManager the real chrome reads.
    Timer {
        id: packSeed
        interval: 1
        running: true
        repeat: false
        onTriggered: {
            if (packManager && packManager.activate)
                packManager.activate("coco")
        }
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

    function nearly(a, b, eps) {
        return Math.abs(a - b) <= (eps === undefined ? 1 : eps)
    }

    function normRot(v) {
        let r = ((v % 360) + 360) % 360
        if (r > 180)
            r -= 360
        return r
    }

    function problems() {
        if (!ready)
            return ["CameraPackChip checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 50
        running: true
        repeat: false
        property int step: 0
        property var out: []
        property real moreX: 0
        property real moreY: 0

        onTriggered: {
            if (step === 0) {
                const chip = findNamed(frame, "cameraPackChip")
                const label = findNamed(frame, "cameraPackChipLabel")
                const more = findNamed(frame, "cameraMoreButton")
                if (!chip) {
                    out.push("cameraPackChip missing")
                } else {
                    if (chip.width <= 0)
                        out.push("pack chip width is 0")
                    if (Math.abs(chip.height - frame.chipHeight) > 1)
                        out.push("pack chip height " + chip.height + " expected " + frame.chipHeight)
                    const expectedCenter = frame.width / 2
                    const chipCenter = chip.mapToItem(frame, chip.width / 2, 0).x
                    if (Math.abs(chipCenter - expectedCenter) > 2)
                        out.push("pack chip not centred: center " + Math.round(chipCenter)
                                 + " expected " + Math.round(expectedCenter))
                    if (chip.opacity < 0.9)
                        out.push("top pack chip should be visible at rotation 0")
                }
                if (!label) {
                    out.push("cameraPackChipLabel missing")
                } else if (label.text !== frame.packName) {
                    out.push("pack chip label '" + label.text + "' expected '" + frame.packName + "'")
                }
                if (!more) {
                    out.push("cameraMoreButton missing at rotation 0")
                } else {
                    moreX = more.x
                    moreY = more.y
                    if (more.width !== Theme.tapTarget || more.height !== Theme.tapTarget)
                        out.push("cameraMoreButton size " + more.width + "x" + more.height
                                 + " expected " + Theme.tapTarget)
                }
                if (findNamed(frame, "cameraPackChipEdge"))
                    out.push("cameraPackChipEdge must not exist")
                function findPhotoTag(root) {
                    if (!root)
                        return false
                    if (root.text === "PHOTO" || root.text === qsTr("PHOTO"))
                        return true
                    const kids = root.children
                    if (!kids)
                        return false
                    for (let i = 0; i < kids.length; ++i) {
                        if (findPhotoTag(kids[i]))
                            return true
                    }
                    return false
                }
                if (findPhotoTag(frame))
                    out.push("PHOTO tag must not be on the camera shutter band")

                deviceOrientation.rotation = 90
                step = 1
                interval = frame.fadeOutMs + frame.iconRotateMs + 80
                restart()
                return
            }
            if (step === 1) {
                const top = findNamed(frame, "cameraPackChip")
                const more = findNamed(frame, "cameraMoreButton")
                if (!top || top.opacity > 0.1)
                    out.push("top pack chip should be hidden at rotation 90")
                if (findNamed(frame, "cameraPackChipEdge"))
                    out.push("cameraPackChipEdge must not appear at rotation 90")
                if (!more) {
                    out.push("cameraMoreButton missing at rotation 90")
                } else {
                    if (!nearly(normRot(more.rotation), -90))
                        out.push("cameraMoreButton rotation " + Math.round(more.rotation)
                                 + " expected -90")
                    if (!nearly(more.x, moreX) || !nearly(more.y, moreY))
                        out.push("cameraMoreButton moved on device rotation")
                }
                collectedProblems = out
                ready = true
            }
        }
    }
}
