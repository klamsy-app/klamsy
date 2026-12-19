import QtQuick
import "../../../qml"

// Zoom + pan must not stick when a new photo loads. After reset, the image is fitted
// (scale 1, x/y 0) at device rotation 0 / 90 / 270 while the host keeps the turn.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int chromeStrip: 64
    readonly property int viewStart: 88
    readonly property int thumbH: 50
    readonly property int iconRow: 64
    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property bool chromeRotated: deviceRotation === 90 || deviceRotation === 270
    readonly property real freeBottom: height - thumbH - iconRow
    readonly property real freeHeight: Math.max(0, freeBottom - viewStart)
    readonly property var photoFrameUpright: {
        return { x: 0, y: viewStart, width: width, height: freeHeight }
    }
    readonly property var photoFrameTurned: {
        const freeW = width
        const freeH = freeHeight
        return {
            x: (freeW - freeH) / 2,
            y: viewStart + (freeH - freeW) / 2,
            width: freeH,
            height: freeW
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: photoTurnHost
        objectName: "photoTurnHost"
        readonly property var targetFrame: frame.chromeRotated ? frame.photoFrameTurned
                                                               : frame.photoFrameUpright
        x: targetFrame.x
        y: targetFrame.y
        width: targetFrame.width
        height: targetFrame.height
        rotation: frame.chromeRotated ? frame.iconRotation : 0
        transformOrigin: Item.Center

        Image {
            id: photo
            objectName: "photoMainImage"
            property url imageUrl: Qt.resolvedUrl("../fixtures/landscape_4x3.jpg")
            source: imageUrl
            asynchronous: false
            fillMode: Image.PreserveAspectFit
            transformOrigin: Item.Center
            width: parent.width
            height: parent.height
            x: 0
            y: 0
            scale: 1.0

            PinchHandler {
                id: imagePinch
                target: photo
                scaleAxis.minimum: 1.0
                scaleAxis.maximum: 4.0
                rotationAxis.enabled: false
            }
        }
    }

    function resetPhotoZoomPan() {
        if (imagePinch.active)
            imagePinch.enabled = false
        photo.x = 0
        photo.y = 0
        photo.scale = 1.0
        imagePinch.enabled = true
    }

    function applyZoomPan() {
        photo.scale = 2.4
        photo.x = 28
        photo.y = -16
    }

    function nearly(a, b) { return Math.abs(a - b) <= 0.5 }

    function assertFitted(label, rot, out) {
        if (!nearly(photo.scale, 1.0))
            out.push(label + " scale " + photo.scale.toFixed(2) + " want 1 @" + rot)
        if (!nearly(photo.x, 0) || !nearly(photo.y, 0))
            out.push(label + " pan " + Math.round(photo.x) + "," + Math.round(photo.y)
                     + " want 0,0 @" + rot)
        const expectedHostRot = frame.chromeRotated ? -rot : 0
        if (Math.abs(photoTurnHost.rotation - expectedHostRot) > 0.5)
            out.push(label + " host rotation " + photoTurnHost.rotation
                     + " want " + expectedHostRot + " @" + rot)
        if (Math.abs(photo.rotation) > 0.5)
            out.push(label + " image rotation " + photo.rotation + " @" + rot)
    }

    function checkResetAtRotation(rot, out) {
        deviceOrientation.rotation = rot
        applyZoomPan()
        if (nearly(photo.scale, 1.0) && nearly(photo.x, 0) && nearly(photo.y, 0))
            out.push("zoom/pan did not stick before reset @" + rot)
        // New photo (strip switch / capture): same path as Main.onImageUrlChanged.
        photo.imageUrl = Qt.resolvedUrl("../fixtures/portrait_3x4.jpg")
        resetPhotoZoomPan()
        assertFitted("after new photo", rot, out)

        // Second switch back, still fitted.
        applyZoomPan()
        photo.imageUrl = Qt.resolvedUrl("../fixtures/landscape_4x3.jpg")
        resetPhotoZoomPan()
        assertFitted("after second photo", rot, out)
    }

    function problems() {
        if (!ready)
            return ["PhotoZoomReset checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 250
        running: true
        repeat: false
        onTriggered: {
            const out = []
            function waitPainted(done) {
                if (photo.paintedWidth > 0 && photo.status === Image.Ready) {
                    done()
                    return
                }
                Qt.callLater(function() { waitPainted(done) })
            }
            waitPainted(function() {
                checkResetAtRotation(0, out)
                checkResetAtRotation(90, out)
                checkResetAtRotation(270, out)
                deviceOrientation.rotation = 0
                resetPhotoZoomPan()
                collectedProblems = out
                ready = true
            })
        }
    }
}
