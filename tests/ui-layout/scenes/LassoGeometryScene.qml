import QtQuick
import "../../../qml/photo/lasso.js" as Lasso

// Pure geometry for free-hand outlines: bounding box, clamp to painted rect, reject tiny gestures.
Item {
    id: frame
    width: 412
    height: 640
    property bool ready: false
    property var collectedProblems: []

    function nearly(a, b) {
        return Math.abs(a - b) <= 0.01
    }

    function problems() {
        if (!ready)
            return ["LassoGeometry checks not finished"]
        return collectedProblems
    }

    Component.onCompleted: {
        const out = []

        // Square path → its bounding box
        const square = [
            { x: 10, y: 10 },
            { x: 50, y: 10 },
            { x: 50, y: 50 },
            { x: 10, y: 50 },
            { x: 10, y: 10 }
        ]
        const squareBox = Lasso.boundingRectFromPoints(square, 1)
        if (!squareBox)
            out.push("square path rejected")
        else if (!nearly(squareBox.x, 10) || !nearly(squareBox.y, 10)
                 || !nearly(squareBox.width, 40) || !nearly(squareBox.height, 40))
            out.push("square path box=" + JSON.stringify(squareBox) + " expected 10,10 40x40")

        // Path partly outside → clamped into the painted rect
        const painted = Lasso.paintedRect(100, 100, 80, 60) // letterbox: x=10,y=20,w=80,h=60
        const outside = [
            { x: 0, y: 0 },
            { x: 120, y: 5 },
            { x: 90, y: 90 },
            { x: -5, y: 40 }
        ]
        const clamped = Lasso.clampPoints(outside, painted)
        if (clamped.length !== 4)
            out.push("clampPoints length=" + clamped.length)
        else {
            const expect = [
                { x: 10, y: 20 },
                { x: 90, y: 20 },
                { x: 90, y: 80 },
                { x: 10, y: 40 }
            ]
            for (let i = 0; i < 4; ++i) {
                if (!nearly(clamped[i].x, expect[i].x) || !nearly(clamped[i].y, expect[i].y)) {
                    out.push("clamped[" + i + "]=" + JSON.stringify(clamped[i])
                             + " expected " + JSON.stringify(expect[i]))
                    break
                }
            }
            const clampedBox = Lasso.boundingRectFromPoints(clamped, 1)
            if (!clampedBox)
                out.push("clamped path rejected")
            else if (!nearly(clampedBox.x, 10) || !nearly(clampedBox.y, 20)
                     || !nearly(clampedBox.width, 80) || !nearly(clampedBox.height, 60))
                out.push("clamped path box=" + JSON.stringify(clampedBox)
                         + " expected 10,20 80x60")
        }

        // 3-point path → rejected
        const three = [
            { x: 0, y: 0 },
            { x: 40, y: 0 },
            { x: 40, y: 40 }
        ]
        if (Lasso.boundingRectFromPoints(three, 1) !== null)
            out.push("3-point path should be rejected")

        // 5x5 path → rejected (under 12x12 on screen at scale 1)
        const tiny = [
            { x: 0, y: 0 },
            { x: 5, y: 0 },
            { x: 5, y: 5 },
            { x: 0, y: 5 },
            { x: 0, y: 0 }
        ]
        if (Lasso.boundingRectFromPoints(tiny, 1) !== null)
            out.push("5x5 path should be rejected at scale 1")

        // Same 5x5 path at high zoom counts as large enough on screen
        if (!Lasso.boundingRectFromPoints(tiny, 3))
            out.push("5x5 path at scale 3 should be accepted")

        collectedProblems = out
        ready = true
    }
}
