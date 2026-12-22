import QtQuick
import QtQuick.Controls
import "../../../qml"

// The camera covers the start screen, so a finger on an empty part of its chrome must not reach
// the buttons that lie under it, while the camera's own buttons still answer.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property bool touchPending: false
    property bool touchDone: false
    property var touchRequest: ({})

    // Empty chrome: beside the flash button, between the top buttons and the pack chip, and
    // the bottom strip under the offline line.
    property var points: [ { x: 75, y: 6 }, { x: 320, y: 6 }, { x: 20, y: 838 } ]
    property int next: 0
    property int tappedBelow: 0
    property bool ownButtonTapped: false
    property bool capturing: false
    property int menuOpens: 0

    // The camera's ⋮ button asks this to open the menu.
    property var actionsMenu: QtObject {
        property string context: ""
        function forceOpenFrom(button) { frame.menuOpens += 1 }
    }

    // Parts of the camera controller the screen touches while it is only being shown.
    property var cameraController: QtObject {
        property bool saveCaptureInProgress: false
        signal imageCropped()
        signal previewFrameSaved()
        function getCameraResolutionForQuality() { return Qt.size(0, 0) }
        function getCameraFormat() { return null }
        function logVideoSinkFrameRotation() { }
    }

    property var permissionsManager: QtObject {
        signal checkAndRequestPermissionFinished()
        function checkAndRequestPermission() { }
    }

    AbstractButton {
        anchors.fill: parent
        onClicked: frame.tappedBelow += 1
    }

    Loader {
        id: camera
        anchors.fill: parent
        source: "../../../qml/camera/CameraScreen.qml"
    }

    function findByName(item, name) {
        if (item.objectName === name)
            return item
        for (let i = 0; i < item.children.length; ++i) {
            const found = findByName(item.children[i], name)
            if (found)
                return found
        }
        return null
    }

    function fingerTap(x, y) {
        touchRequest = { op: "fingerTap", x: x, y: y }
        touchPending = true
    }

    function problems() {
        if (!ready)
            return ["CameraTapThrough checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 300
        running: true
        repeat: true
        onTriggered: {
            if (frame.touchPending)
                return
            const out = frame.collectedProblems
            if (camera.status !== Loader.Ready) {
                out.push("camera screen did not load")
                stop()
                frame.ready = true
                return
            }
            if (!frame.capturing) {
                camera.item.state = "PhotoCapture"
                frame.capturing = true
                return
            }
            if (frame.next > 0 && frame.tappedBelow > 0) {
                const p = frame.points[frame.next - 1]
                out.push("tap at " + p.x + "," + p.y + " reached the item under the camera")
                frame.tappedBelow = 0
            }
            if (frame.next < frame.points.length) {
                const p = frame.points[frame.next]
                frame.next += 1
                frame.fingerTap(p.x, p.y)
                return
            }
            if (!frame.ownButtonTapped) {
                const more = frame.findByName(camera.item, "cameraMoreButton")
                const center = more.mapToItem(frame, more.width / 2, more.height / 2)
                frame.ownButtonTapped = true
                frame.fingerTap(center.x, center.y)
                return
            }
            if (frame.menuOpens !== 1)
                out.push("the camera's own ⋮ button did not answer a finger")
            stop()
            frame.ready = true
        }
    }
}
