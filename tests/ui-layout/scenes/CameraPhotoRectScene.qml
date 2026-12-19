import QtQuick
import QtQuick.Controls
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Camera viewfinder and the annotated photo share one media rectangle so the
// picture does not jump when switching camera → photo.
Item {
    id: frame
    width: 390
    height: 844

    readonly property int viewStart: 88
    readonly property var mediaFrame: CameraFrame.frameRect("4:3", width, height, viewStart, false)

    Rectangle {
        id: photoChrome
        objectName: "photoChrome"
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: cameraMediaStage
        objectName: "cameraMediaStage"
        x: mediaFrame.x
        y: mediaFrame.y
        width: mediaFrame.width
        height: mediaFrame.height
    }

    Item {
        id: photoMediaStage
        objectName: "photoMediaStage"
        x: mediaFrame.x
        y: mediaFrame.y
        width: mediaFrame.width
        height: mediaFrame.height
    }

    function problems() {
        const out = []
        const tol = 1
        function near(a, b) { return Math.abs(a - b) <= tol }
        if (!near(cameraMediaStage.x, photoMediaStage.x)
                || !near(cameraMediaStage.y, photoMediaStage.y)
                || !near(cameraMediaStage.width, photoMediaStage.width)
                || !near(cameraMediaStage.height, photoMediaStage.height)) {
            out.push("cameraMediaStage "
                     + Math.round(cameraMediaStage.x) + "," + Math.round(cameraMediaStage.y)
                     + " " + Math.round(cameraMediaStage.width) + "x" + Math.round(cameraMediaStage.height)
                     + " != photoMediaStage "
                     + Math.round(photoMediaStage.x) + "," + Math.round(photoMediaStage.y)
                     + " " + Math.round(photoMediaStage.width) + "x" + Math.round(photoMediaStage.height))
        }
        // 4:3 portrait frame: full width, length = width * 4/3, starts at viewStart
        if (!near(cameraMediaStage.y, viewStart)
                || !near(cameraMediaStage.width, width)
                || !near(cameraMediaStage.height, width * 4 / 3)) {
            out.push("4:3 frame expected y=" + viewStart + " "
                     + width + "x" + Math.round(width * 4 / 3)
                     + " got y=" + Math.round(cameraMediaStage.y) + " "
                     + Math.round(cameraMediaStage.width) + "x"
                     + Math.round(cameraMediaStage.height))
        }
        if (photoChrome.color !== Theme.photoChrome)
            out.push("photo chrome colour mismatch")
        return out
    }
}
