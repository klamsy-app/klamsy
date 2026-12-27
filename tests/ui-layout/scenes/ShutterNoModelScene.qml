import QtQuick
import "../../../qml"

// In a project without a model nothing is searched for, and the shutter still takes the photo
Item {
    id: frame
    property bool ready: false
    property var collectedProblems: []
    property int asked: 0

    function problems() {
        return ready ? collectedProblems : ["ShutterNoModelScene not finished"]
    }

    QtObject {
        id: mainWindow
        property bool captureHandoff: false
        property bool captureDetectPending: false
        function beginCaptureTimeline() { captureHandoff = true }
    }

    PhotoCaptureControls {
        id: controls
        onCaptureRequested: frame.asked += 1
    }

    Component.onCompleted: {
        controls.captureNow()
        if (frame.asked !== 1)
            frame.collectedProblems = ["the shot was asked for " + frame.asked + " times"]
        frame.ready = true
    }
}
