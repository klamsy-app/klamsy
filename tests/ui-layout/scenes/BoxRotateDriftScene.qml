import QtQuick
import "../../../qml"

// Image + one box: rotation 0→90→0; mapped box over the painted image stays within 1 px.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string shotDir: ""
    property string pendingShot: ""
    property bool shotCaptured: false
    property bool captureReady: false
    property var baselineRect: null

    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property bool chromeRotated: deviceRotation === 90 || deviceRotation === 270

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: photoHost
        anchors.fill: parent
        anchors.topMargin: 88
        anchors.bottomMargin: 120

        Image {
            id: photo
            objectName: "boxDriftPhoto"
            // 1×1 source; PreserveAspectFit still yields a painted rect that reflows on rotate.
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            asynchronous: false
            fillMode: Image.PreserveAspectFit
            transformOrigin: Item.Center
            width: frame.chromeRotated ? photoHost.height : photoHost.width
            height: frame.chromeRotated ? photoHost.width : photoHost.height
            x: frame.chromeRotated ? (photoHost.width - width) / 2 : 0
            y: frame.chromeRotated ? (photoHost.height - height) / 2 : 0
            rotation: frame.chromeRotated ? frame.iconRotation : 0

            property real widthScaleFactor: paintedWidth / Math.max(1, sourceSize.width)
            property real heightScaleFactor: paintedHeight / Math.max(1, sourceSize.height)
            property var boxItem: null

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
                const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/PredictionRectangle.qml"))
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
        // Stroke is a child of photo already; use local geometry relative to painted content.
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

    function requestShot(name, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        shotDelay.pendingName = name
        shotDelay.pendingDone = done
        shotDelay.start()
    }

    Timer {
        id: shotDelay
        interval: 200
        repeat: false
        property string pendingName: ""
        property var pendingDone: null
        onTriggered: {
            pendingShot = pendingName
            shotCaptured = false
            captureReady = true
            function waitCapture() {
                if (shotCaptured) {
                    captureReady = false
                    pendingShot = ""
                    const done = pendingDone
                    pendingDone = null
                    if (done)
                        done()
                    return
                }
                Qt.callLater(waitCapture)
            }
            waitCapture()
        }
    }

    function problems() {
        if (!ready)
            return ["BoxRotateDrift checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 250
        running: true
        repeat: false
        onTriggered: {
            const out = []
            if (photo.paintedWidth < 1) {
                out.push("photo has no painted size")
                collectedProblems = out
                ready = true
                return
            }
            if (!photo.makeBox()) {
                out.push("failed to create box")
                collectedProblems = out
                ready = true
                return
            }
            Qt.callLater(function() {
                baselineRect = mappedBoxOverImage()
                requestShot("box-drift-0", function() {
                    deviceOrientation.rotation = 90
                    Qt.callLater(function() {
                        requestShot("box-drift-90", function() {
                            deviceOrientation.rotation = 0
                            Qt.callLater(function() {
                                const after = mappedBoxOverImage()
                                if (!baselineRect || !after) {
                                    out.push("missing mapped box rect")
                                } else if (!nearly(baselineRect.x, after.x) || !nearly(baselineRect.y, after.y)
                                           || !nearly(baselineRect.w, after.w) || !nearly(baselineRect.h, after.h)) {
                                    out.push("box drifted after 0→90→0: "
                                             + Math.round(after.x) + "," + Math.round(after.y)
                                             + " " + Math.round(after.w) + "x" + Math.round(after.h)
                                             + " vs " + Math.round(baselineRect.x) + ","
                                             + Math.round(baselineRect.y) + " "
                                             + Math.round(baselineRect.w) + "x"
                                             + Math.round(baselineRect.h))
                                }
                                collectedProblems = out
                                requestShot("box-drift-0-after", function() {
                                    ready = true
                                })
                            })
                        })
                    })
                })
            })
        }
    }
}
