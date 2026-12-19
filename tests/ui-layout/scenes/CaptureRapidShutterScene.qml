import QtQuick
import QtQuick.Controls
import "../../../qml"

// Five rapid shutter taps while locked: one capture only; flags clear after completion;
// camera chrome stays visible (disabled) through handoff; photo chrome shows afterward.
Item {
    id: mainWindow
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    property bool captureHandoff: false
    property bool captureDetectPending: false
    property string captureHandoffPath: ""
    property int beginCount: 0
    property int captureRequestedCount: 0
    property string cameraState: "PhotoCapture"
    property bool photoAnnotateActive: cameraState === "PhotoAnnotate"
    readonly property bool captureCameraOverlayActive: {
        if (!captureHandoff)
            return false
        if (photoAnnotateActive && !captureDetectPending)
            return false
        return true
    }

    function beginCaptureTimeline() {
        if (captureHandoff || captureDetectPending)
            return
        beginCount += 1
        captureHandoff = true
        captureDetectPending = true
        captureHandoffPath = ""
    }

    function clearCaptureHandoffFlags() {
        captureHandoff = false
        captureDetectPending = false
        captureHandoffPath = ""
        if (typeof capture.endShutterCaptureFeedback === "function")
            capture.endShutterCaptureFeedback()
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    // Photo chrome stand-in (header / thumbs / toolbar).
    Item {
        id: photoTopChrome
        objectName: "photoTopChrome"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 64
        visible: mainWindow.photoAnnotateActive && !mainWindow.captureCameraOverlayActive
        z: 20
        Rectangle {
            anchors.fill: parent
            color: Theme.photoChrome
        }
        Text {
            anchors.centerIn: parent
            text: qsTr("Found 0 things")
            color: Theme.photoInk
            font.pixelSize: Theme.fontBody
        }
    }

    Item {
        id: photoBottomStack
        objectName: "photoBottomStack"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 114
        visible: mainWindow.photoAnnotateActive && !mainWindow.captureCameraOverlayActive
        z: 19
        Rectangle {
            anchors.fill: parent
            color: Qt.alpha(Theme.photoChrome, 0.9)
        }
        AnnotateToolbar {
            id: annotateToolbar
            objectName: "annotateToolbar"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 64
            visible: parent.visible
        }
    }

    PhotoCaptureControls {
        id: capture
        objectName: "cameraCaptureControls"
        anchors.fill: parent
        z: 2
        visible: (mainWindow.cameraState === "PhotoCapture")
                 || ((mainWindow.cameraState === "PhotoAnnotate")
                     && mainWindow.captureCameraOverlayActive)
        onCaptureRequested: mainWindow.captureRequestedCount += 1
    }

    function problems() {
        if (!ready)
            return ["CaptureRapidShutter checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property int phase: 0
        onTriggered: {
            if (phase === 0) {
                // Five rapid shutter presses while the first capture is still locked.
                for (let i = 0; i < 5; ++i)
                    capture.onShutterClicked()
                phase = 1
                return
            }
            if (phase === 1) {
                const out = []
                if (mainWindow.beginCount !== 1)
                    out.push("expected one beginCaptureTimeline, got " + mainWindow.beginCount)
                if (mainWindow.captureRequestedCount !== 1)
                    out.push("expected one captureRequested, got "
                             + mainWindow.captureRequestedCount)
                if (!mainWindow.captureHandoff || !mainWindow.captureDetectPending)
                    out.push("handoff flags must stay set after the first shutter")
                if (!capture.visible)
                    out.push("camera controls must stay visible during handoff")
                if (!capture.captureBusy)
                    out.push("shutter must stay locked during handoff")

                // Annotate handoff: camera overlay still covers; controls stay up (disabled).
                mainWindow.cameraState = "PhotoAnnotate"
                phase = 2
                collectedProblems = out
                return
            }
            if (phase === 2) {
                const out = collectedProblems.slice()
                if (!capture.visible)
                    out.push("camera controls must stay visible on PhotoAnnotate while overlay active")
                if (photoTopChrome.visible)
                    out.push("photo chrome must stay covered while captureCameraOverlayActive")

                // More taps while still locked must remain no-ops.
                for (let i = 0; i < 5; ++i)
                    capture.onShutterClicked()
                if (mainWindow.beginCount !== 1)
                    out.push("locked shutter taps must not re-arm beginCaptureTimeline, beginCount="
                             + mainWindow.beginCount)
                if (mainWindow.captureRequestedCount !== 1)
                    out.push("locked shutter taps must not re-fire captureRequested, count="
                             + mainWindow.captureRequestedCount)

                // Inference finished: clear every handoff flag (same as predictionsReady).
                mainWindow.clearCaptureHandoffFlags()
                phase = 3
                collectedProblems = out
                return
            }
            if (phase === 3) {
                const out = collectedProblems.slice()
                if (mainWindow.captureHandoff || mainWindow.captureDetectPending)
                    out.push("flags must be cleared after completion")
                if (mainWindow.captureCameraOverlayActive)
                    out.push("captureCameraOverlayActive must be false after completion")
                if (capture.visible)
                    out.push("camera controls must hide once photo chrome can show")
                if (!photoTopChrome.visible)
                    out.push("photo chrome must be visible after completion")
                if (!photoBottomStack.visible)
                    out.push("photo toolbar stack must be visible after completion")

                collectedProblems = out
                stepTimer.repeat = false
                ready = true
            }
        }
    }
}
