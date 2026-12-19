import QtQuick
import "../../../qml"

// Turned phone (rot 90 / 270): zoom lives on the image inside a rotated host so the
// host keeps iconRotation and boxes stay mapped to the painted photo.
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
        id: photoHost
        anchors.fill: parent

        // Same split as Main.qml: host carries turn; image carries zoom/pan.
        Item {
            id: photoTurnHost
            objectName: "photoTurnHost"
            readonly property var targetFrame: frame.chromeRotated ? frame.photoFrameTurned
                                                                   : { x: 0, y: frame.viewStart,
                                                                       width: frame.width,
                                                                       height: frame.freeHeight }
            x: targetFrame.x
            y: targetFrame.y
            width: targetFrame.width
            height: targetFrame.height
            rotation: frame.chromeRotated ? frame.iconRotation : 0
            transformOrigin: Item.Center

            Image {
                id: photo
                objectName: "photoMainImage"
                source: Qt.resolvedUrl("../fixtures/landscape_4x3.jpg")
                asynchronous: false
                fillMode: Image.PreserveAspectFit
                transformOrigin: Item.Center
                width: parent.width
                height: parent.height
                x: 0
                y: 0

                property real widthScaleFactor: paintedWidth / Math.max(1, sourceSize.width)
                property real heightScaleFactor: paintedHeight / Math.max(1, sourceSize.height)
                property var boxItem: null

                PinchHandler {
                    id: imagePinch
                    target: photo
                    scaleAxis.minimum: 1.0
                    scaleAxis.maximum: 4.0
                    rotationAxis.enabled: false
                }

                function clearBox() {
                    if (boxItem) {
                        boxItem.destroy()
                        boxItem = null
                    }
                }

                function makeBox() {
                    clearBox()
                    const sw = Math.max(1, sourceSize.width)
                    const sh = Math.max(1, sourceSize.height)
                    const component = Qt.createComponent(
                                          Qt.resolvedUrl("../../../qml/photo/PredictionRectangle.qml"))
                    if (component.status !== Component.Ready)
                        return null
                    const pred = {
                        x: sw * 0.5, y: sh * 0.45,
                        width: sw * 0.35, height: sh * 0.4,
                        confidence: 0.69, class: "2"
                    }
                    const obj = component.createObject(photo, {
                        lastSelectedPrediction: pred,
                        indexInAnnotations: 0,
                        mainImage: photo,
                        names: ({ "2": "cat" }),
                        pack: ({}),
                        showConfidence: true
                    })
                    obj.widthScaleFactor = Qt.binding(function() { return photo.widthScaleFactor })
                    obj.heightScaleFactor = Qt.binding(function() { return photo.heightScaleFactor })
                    boxItem = obj
                    return obj
                }
            }
        }
    }

    function findStroke() {
        const kids = photo.children
        if (!kids)
            return null
        for (let i = 0; i < kids.length; ++i) {
            if (kids[i] && kids[i].objectName === "predictionStroke")
                return kids[i]
        }
        return null
    }

    function mappedBoxOverImage() {
        const stroke = findStroke()
        if (!stroke)
            return null
        const left = (photo.width - photo.paintedWidth) / 2
        const top = (photo.height - photo.paintedHeight) / 2
        return {
            x: stroke.x - left,
            y: stroke.y - top,
            w: stroke.width,
            h: stroke.height
        }
    }

    function nearly(a, b) { return Math.abs(a - b) <= 1 }

    function checkZoomAtRotation(rot, out) {
        deviceOrientation.rotation = rot
        photo.scale = 1.0
        photo.x = 0
        photo.y = 0
        if (!frame.chromeRotated) {
            out.push("expected chromeRotated at rot " + rot)
            return
        }
        const expectedRot = -rot
        if (Math.abs(photoTurnHost.rotation - expectedRot) > 0.5) {
            out.push("host rotation before zoom @" + rot + ": " + photoTurnHost.rotation
                     + " want " + expectedRot)
            return
        }
        if (!photo.makeBox()) {
            out.push("failed to create box @" + rot)
            return
        }
        const before = mappedBoxOverImage()
        // PinchHandler owns scale on the image; host rotation must stay put.
        photo.scale = 2.25
        photo.x = 12
        photo.y = -8
        if (Math.abs(photoTurnHost.rotation - expectedRot) > 0.5) {
            out.push("host rotation after zoom @" + rot + ": " + photoTurnHost.rotation
                     + " want " + expectedRot)
        }
        if (Math.abs(photo.rotation) > 0.5)
            out.push("image gained rotation after zoom @" + rot + ": " + photo.rotation)
        const after = mappedBoxOverImage()
        if (!before || !after) {
            out.push("missing mapped box @" + rot)
        } else if (!nearly(before.x, after.x) || !nearly(before.y, after.y)
                   || !nearly(before.w, after.w) || !nearly(before.h, after.h)) {
            out.push("box drifted after zoom @" + rot + ": "
                     + Math.round(after.x) + "," + Math.round(after.y)
                     + " " + Math.round(after.w) + "x" + Math.round(after.h)
                     + " vs " + Math.round(before.x) + "," + Math.round(before.y)
                     + " " + Math.round(before.w) + "x" + Math.round(before.h))
        }
        photo.clearBox()
        photo.scale = 1.0
        photo.x = 0
        photo.y = 0
    }

    function problems() {
        if (!ready)
            return ["PhotoLandscapeZoom checks not finished"]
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
                checkZoomAtRotation(90, out)
                checkZoomAtRotation(270, out)
                deviceOrientation.rotation = 0
                collectedProblems = out
                ready = true
            })
        }
    }
}
