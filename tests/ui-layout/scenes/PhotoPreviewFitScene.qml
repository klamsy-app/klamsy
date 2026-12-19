import QtQuick
import QtQuick.Controls
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Annotate photo placement: the image fills the cameraframe.js rectangle for its
// aspect (same rule as the viewfinder). Boxes use painted size inside that item.
Item {
    id: frame
    width: 412
    height: 640
    property bool ready: false
    property var collectedProblems: []
    readonly property real tol: 2

    component FramePhoto: Image {
        property real frameX: 0
        property real frameY: 0
        property real frameW: 0
        property real frameH: 0
        autoTransform: true
        asynchronous: false
        fillMode: Image.PreserveAspectFit
        x: frameX
        y: frameY
        width: frameW
        height: frameH
    }

    // Explicit landscape window (not the portrait test window).
    Item {
        id: landscapeHost
        objectName: "landscapeArea"
        width: 844
        height: 390
        x: -1000 // off-screen; geometry only
        y: 0
        readonly property int viewStart: 64
        readonly property var fr: CameraFrame.frameRect("4:3", width, height, viewStart, true)
        FramePhoto {
            id: landscapeImage
            objectName: "landscapePreview"
            frameX: landscapeHost.fr.x
            frameY: landscapeHost.fr.y
            frameW: landscapeHost.fr.width
            frameH: landscapeHost.fr.height
            source: Qt.resolvedUrl("../fixtures/landscape_4x3.jpg")
        }
    }

    Item {
        id: portraitHost
        objectName: "portraitArea"
        width: 300
        height: 500
        x: 6
        y: 6
        readonly property int viewStart: 48
        readonly property var fr: CameraFrame.frameRect("4:3", width, height, viewStart, false)
        FramePhoto {
            id: portraitImage
            objectName: "portraitPreview"
            frameX: portraitHost.fr.x
            frameY: portraitHost.fr.y
            frameW: portraitHost.fr.width
            frameH: portraitHost.fr.height
            source: Qt.resolvedUrl("../fixtures/portrait_3x4.jpg")
        }
    }

    Item {
        id: squareHost
        objectName: "squareArea"
        width: 120
        height: 200
        x: 280
        y: 400
        readonly property int viewStart: 20
        readonly property var fr: CameraFrame.frameRect("1:1", width, height, viewStart, false)
        FramePhoto {
            id: squareImage
            objectName: "squarePreview"
            frameX: squareHost.fr.x
            frameY: squareHost.fr.y
            frameW: squareHost.fr.width
            frameH: squareHost.fr.height
            source: Qt.resolvedUrl("../fixtures/square.jpg")
        }
    }

    function problems() {
        if (!ready)
            return ["PhotoPreviewFit checks not finished"]
        return collectedProblems
    }

    function nearly(a, b) {
        return Math.abs(a - b) <= tol
    }

    Timer {
        interval: 200
        running: true
        onTriggered: {
            const out = []
            if (landscapeImage.status !== Image.Ready)
                out.push("landscape image not ready (status=" + landscapeImage.status + ")")
            if (portraitImage.status !== Image.Ready)
                out.push("portrait image not ready (status=" + portraitImage.status + ")")
            if (squareImage.status !== Image.Ready)
                out.push("square image not ready (status=" + squareImage.status + ")")

            // Landscape 4:3: short side = height, length = height * 4/3, x = viewStart
            if (!nearly(landscapeImage.height, landscapeHost.height)
                    || !nearly(landscapeImage.width, landscapeHost.height * 4 / 3))
                out.push("landscape frame "
                         + Math.round(landscapeImage.width) + "x" + Math.round(landscapeImage.height)
                         + " expected "
                         + Math.round(landscapeHost.height * 4 / 3) + "x" + landscapeHost.height)
            if (!nearly(landscapeImage.x, landscapeHost.viewStart))
                out.push("landscape frame x=" + Math.round(landscapeImage.x)
                         + " expected viewStart " + landscapeHost.viewStart)

            // Portrait 4:3: full width, height = width * 4/3
            if (!nearly(portraitImage.width, portraitHost.width)
                    || !nearly(portraitImage.height, portraitHost.width * 4 / 3))
                out.push("portrait frame "
                         + Math.round(portraitImage.width) + "x" + Math.round(portraitImage.height)
                         + " expected "
                         + portraitHost.width + "x" + Math.round(portraitHost.width * 4 / 3))

            // Square 1:1: side = short side
            if (!nearly(squareImage.width, squareHost.width)
                    || !nearly(squareImage.height, squareHost.width))
                out.push("square frame "
                         + Math.round(squareImage.width) + "x" + Math.round(squareImage.height)
                         + " expected " + squareHost.width + "x" + squareHost.width)

            collectedProblems = out
            ready = true
            stop()
        }
    }
}
