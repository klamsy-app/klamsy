import QtQuick
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Portrait photo rect with a non-zero left cutout and bottom nav inset must match the
// pre-zoom-host formula: viewStart = top + chromeStrip (left cutout does not shift x).
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int insetTop: 28
    readonly property int insetLeft: 36
    readonly property int insetBottom: 48
    readonly property int insetRight: 0
    readonly property int chromeStrip: 64
    // Pre-e7ff230 / current Main.qml: portrait viewStart ignores left cutout.
    readonly property int viewStart: insetTop + chromeStrip
    readonly property int imgW: 1080
    readonly property int imgH: 1920
    readonly property var expectedPhoto: CameraFrame.frameRectForImage(
                                             imgW, imgH, width, height, viewStart, false)

    Component.onCompleted: {
        systemBarsInsets.top = insetTop
        systemBarsInsets.bottom = insetBottom
        systemBarsInsets.left = insetLeft
        systemBarsInsets.right = insetRight
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    // Same split as Main.qml: host carries frame geometry; image fills the host.
    Item {
        id: photoTurnHost
        objectName: "photoTurnHost"
        readonly property var targetFrame: frame.expectedPhoto
        x: targetFrame.x
        y: targetFrame.y
        width: targetFrame.width
        height: targetFrame.height

        Image {
            id: photo
            objectName: "photoMainImage"
            source: Qt.resolvedUrl("../fixtures/portrait_3x4.jpg")
            asynchronous: false
            fillMode: Image.PreserveAspectFit
            width: parent.width
            height: parent.height
            x: 0
            y: 0
        }
    }

    // Bottom chrome stand-in (thumbs + icons) above the nav inset.
    Item {
        id: photoBottomStack
        objectName: "photoBottomStack"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: frame.insetBottom
        height: 50 + 64
        Rectangle {
            anchors.fill: parent
            color: Qt.alpha(Theme.photoChrome, Theme.photoUnderChromeScrimOpacity)
        }
    }

    function nearly(a, b) { return Math.abs(a - b) <= 1 }

    function problems() {
        if (!ready)
            return ["PhotoPortraitInsets checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: {
            const out = []
            const exp = frame.expectedPhoto

            // Left cutout must not become a left gutter on the photo.
            if (!nearly(exp.x, 0))
                out.push("expected photo x 0 with left cutout, got " + Math.round(exp.x))
            if (!nearly(photoTurnHost.x, exp.x) || !nearly(photoTurnHost.y, exp.y)
                    || !nearly(photoTurnHost.width, exp.width)
                    || !nearly(photoTurnHost.height, exp.height)) {
                out.push("photoTurnHost "
                         + Math.round(photoTurnHost.x) + "," + Math.round(photoTurnHost.y)
                         + " " + Math.round(photoTurnHost.width) + "x"
                         + Math.round(photoTurnHost.height)
                         + " != pre-e7ff230 "
                         + Math.round(exp.x) + "," + Math.round(exp.y)
                         + " " + Math.round(exp.width) + "x" + Math.round(exp.height))
            }
            if (!nearly(photo.x, 0) || !nearly(photo.y, 0))
                out.push("image pan offset inside host: "
                         + Math.round(photo.x) + "," + Math.round(photo.y))
            if (!nearly(photoTurnHost.y, frame.viewStart))
                out.push("photo y " + Math.round(photoTurnHost.y)
                         + " != viewStart " + frame.viewStart)

            // Same inputs as the camera viewfinder for this aspect.
            const vf = CameraFrame.frameRect("16:9", frame.width, frame.height,
                                             frame.viewStart, false)
            const named = CameraFrame.ratioForImage(frame.imgW, frame.imgH,
                                                    frame.width, frame.height)
            if (named === "16:9") {
                if (!nearly(photoTurnHost.x, vf.x) || !nearly(photoTurnHost.y, vf.y)
                        || !nearly(photoTurnHost.width, vf.width)
                        || !nearly(photoTurnHost.height, vf.height)) {
                    out.push("photo rect != viewfinder 16:9 for same inputs: photo "
                             + Math.round(photoTurnHost.width) + "x"
                             + Math.round(photoTurnHost.height)
                             + " vf " + Math.round(vf.width) + "x" + Math.round(vf.height))
                }
            }

            if (systemBarsInsets.left !== frame.insetLeft)
                out.push("systemBarsInsets.left not applied")
            if (systemBarsInsets.bottom !== frame.insetBottom)
                out.push("systemBarsInsets.bottom not applied")

            collectedProblems = out
            ready = true
        }
    }
}
