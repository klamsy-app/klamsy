import QtQuick
import "../../../qml"

// Label placement at the photo edges: above when there is room, below when the box
// is at the top, inside when the box fills the photo height.
Item {
    id: frame
    property bool ready: false
    property var collectedProblems: []

    function problems() {
        return collectedProblems
    }

    Image {
        id: photo
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        // 1×1 pixel so painted size follows the item
        source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
        asynchronous: false

        property var rects: []

        function clearRects() {
            for (let i = 0; i < rects.length; ++i)
                if (rects[i])
                    rects[i].destroy()
            rects = []
        }
    }

    function makeBox(pred) {
        const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/PredictionRectangle.qml"))
        if (component.status !== Component.Ready)
            return { error: component.errorString() }
        const obj = component.createObject(photo, {
            lastSelectedPrediction: pred,
            indexInAnnotations: 0,
            widthScaleFactor: photo.paintedWidth / Math.max(1, photo.sourceSize.width),
            heightScaleFactor: photo.paintedHeight / Math.max(1, photo.sourceSize.height),
            mainImage: photo,
            names: ({ "0": "cup", "2": "cat" }),
            pack: ({})
        })
        photo.rects.push(obj)
        return obj
    }

    Timer {
        interval: 200
        running: true
        onTriggered: {
            const out = []
            // Wait until the image has a painted size
            if (photo.paintedWidth < 10 || photo.paintedHeight < 10) {
                out.push("photo has no painted size")
                collectedProblems = out
                frame.ready = true
                return
            }

            const w = photo.sourceSize.width || 1
            const h = photo.sourceSize.height || 1
            // Prediction coords are centre-based in this app (x,y = centre)
            // Top-edge box: centre near the top so the label cannot sit above
            photo.clearRects()
            const topBox = makeBox({
                x: w / 2, y: h * 0.08, width: w * 0.5, height: h * 0.12,
                confidence: 0.9, class: "0"
            })
            if (topBox.error) {
                out.push("create top box: " + topBox.error)
            } else if (topBox.labelPlacement === "above") {
                out.push("top-edge box still places label above (got " + topBox.labelPlacement + ")")
            } else if (topBox.labelPlacement !== "below" && topBox.labelPlacement !== "inside") {
                out.push("top-edge box unexpected placement " + topBox.labelPlacement)
            }

            // Mid box: enough room above → above
            photo.clearRects()
            const midBox = makeBox({
                x: w / 2, y: h * 0.5, width: w * 0.4, height: h * 0.2,
                confidence: 0.9, class: "2"
            })
            if (midBox.error) {
                out.push("create mid box: " + midBox.error)
            } else if (midBox.labelPlacement !== "above") {
                out.push("mid box should place label above, got " + midBox.labelPlacement)
            }

            // Full-height box: only inside fits
            photo.clearRects()
            const tallBox = makeBox({
                x: w / 2, y: h / 2, width: w * 0.6, height: h * 0.98,
                confidence: 0.9, class: "0"
            })
            if (tallBox.error) {
                out.push("create tall box: " + tallBox.error)
            } else if (tallBox.labelPlacement !== "inside") {
                out.push("full-height box should place label inside, got " + tallBox.labelPlacement)
            }

            collectedProblems = out
            frame.ready = true
        }
    }
}
