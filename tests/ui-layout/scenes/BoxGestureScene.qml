import QtQuick
import "../../../qml"
import "../../../qml/photo/boxGesture.js" as BoxGesture

// Pure boxGesture.js checks: nested hit order, tap slop, offset resize, handle priority,
// small-box move zone, axis-only min resize, overlay hit-list for moved boxes.
Item {
    id: frame
    width: 412
    height: 915
    property bool ready: false
    property var collectedProblems: []

    function nearly(a, b, tol) {
        return Math.abs(a - b) <= (tol === undefined ? 0.01 : tol)
    }

    function problems() {
        if (!ready)
            return ["BoxGesture checks not finished"]
        return collectedProblems
    }

    Component.onCompleted: {
        const out = []
        const imgW = 200
        const imgH = 200
        const paintedW = 200
        const paintedH = 200
        // Centre-based annotations: outer 100×100 at centre, inner 40×40 at same centre.
        const outer = { x: 100, y: 100, width: 100, height: 100, class: "0", confidence: 1 }
        const inner = { x: 100, y: 100, width: 40, height: 40, class: "1", confidence: 1 }
        const annotations = [outer, inner]

        const containing = BoxGesture.containingIndices(
            annotations, 100, 100, imgW, imgH, paintedW, paintedH, 1, 1)
        if (containing.length !== 2 || containing[0] !== 1 || containing[1] !== 0)
            out.push("containing order expected [inner, outer] got " + JSON.stringify(containing))

        if (BoxGesture.nextNestedIndex(containing, -1, false) !== 1)
            out.push("first tap should activate smallest")
        if (BoxGesture.nextNestedIndex(containing, 1, true) !== 0)
            out.push("second tap same spot should activate outer")
        if (BoxGesture.nextNestedIndex(containing, 0, true) !== 1)
            out.push("third tap should cycle back to inner")

        if (!BoxGesture.isSameSpotTap(containing, 1, 1, 1, false))
            out.push("same smallest under finger should count as same spot")
        if (!BoxGesture.isSameSpotTap(containing, 1, 0, 1, true))
            out.push("within slop should count as same spot even if smallest differs")
        if (BoxGesture.isSameSpotTap(containing, 1, 0, 1, false))
            out.push("different smallest without slop is not same spot")
        if (BoxGesture.isSameSpotTap([1], 0, 1, 1, true))
            out.push("active box missing from stack is not same spot")

        if (BoxGesture.pastTapSlop(0, 0, 3, 0, 10))
            out.push("3 px should be inside 10 px slop")
        if (!BoxGesture.pastTapSlop(0, 0, 11, 0, 10))
            out.push("11 px should pass 10 px slop")

        // Finding 4: at 5× zoom a 40 px screen drag is 8 local px; undivided slop (10) treats
        // it as a tap, while slop/scale (2) correctly counts it as a drag.
        const zoomScale = 5
        const screenDragPx = 40
        const localDragPx = screenDragPx / zoomScale
        const undividedSlop = BoxGesture.defaultTapSlopPx
        const scaledSlop = undividedSlop / Math.max(0.001, zoomScale)
        if (BoxGesture.pastTapSlop(0, 0, localDragPx, 0, undividedSlop))
            out.push("8 local px should stay inside undivided 10 px slop (zoom tap bug)")
        if (!BoxGesture.pastTapSlop(0, 0, localDragPx, 0, scaledSlop))
            out.push("8 local px should pass scaled slop " + scaledSlop + " at 5x")

        const handle = BoxGesture.hitHandle(50, 50, 100, 80, 50, 50, 48)
        if (handle !== "topLeft")
            out.push("corner should win at top-left, got " + handle)
        const side = BoxGesture.hitHandle(50, 50, 100, 80, 50, 90, 48)
        if (side !== "left")
            out.push("left side expected, got " + side)
        const move = BoxGesture.hitHandle(50, 50, 100, 80, 100, 90, 48)
        if (move !== "move")
            out.push("interior should be move, got " + move)

        // Finding 1: boxes at/under ~2× handle touch keep a central move zone.
        const touch = BoxGesture.defaultHandleTouchDp
        const flat = BoxGesture.hitHandle(0, 0, 100, 40, 50, 20, touch)
        if (flat !== "move")
            out.push("100×40 centre should be move, got " + flat)
        const tiny = BoxGesture.hitHandle(0, 0, 40, 40, 20, 20, touch)
        if (tiny !== "move")
            out.push("40×40 centre should be move, got " + tiny)
        const minBox = BoxGesture.hitHandle(0, 0, 48, 48, 24, 24, touch)
        if (minBox !== "move")
            out.push("48×48 centre should be move, got " + minBox)

        const bounds = BoxGesture.photoBounds(200, 200, 200, 200)
        const box = { x: 60, y: 60, width: 80, height: 70 }
        const off = BoxGesture.pressOffsetForHandle("right", box, 140, 95)
        // Finger on the right edge: offset ~0 on x.
        const moved = BoxGesture.resizeWithOffset("right", box, 146, 95, off.x, off.y, bounds, 48)
        if (!nearly(moved.width, 86, 0.1))
            out.push("right resize by 6 px → width " + moved.width + " expected 86")
        if (!nearly(moved.x, 60, 0.1) || !nearly(moved.y, 60, 0.1))
            out.push("right resize should keep origin")

        const moveOff = BoxGesture.pressOffsetForHandle("move", box, 100, 90)
        const movedBox = BoxGesture.resizeWithOffset("move", box, 106, 90, moveOff.x, moveOff.y, bounds, 48)
        if (!nearly(movedBox.x, 66, 0.1) || !nearly(movedBox.y, 60, 0.1))
            out.push("move by 6 px → " + movedBox.x + "," + movedBox.y + " expected 66,60")

        // Finding 2: min size only on the axes the handle controls.
        const shortBox = { x: 40, y: 40, width: 100, height: 30 }
        const rightOff = BoxGesture.pressOffsetForHandle("right", shortBox, 140, 55)
        const rightGrown = BoxGesture.resizeWithOffset(
            "right", shortBox, 160, 55, rightOff.x, rightOff.y, bounds, 48)
        if (!nearly(rightGrown.width, 120, 0.1))
            out.push("right drag +20 on 100×30 → width " + rightGrown.width + " expected 120")
        if (!nearly(rightGrown.height, 30, 0.1))
            out.push("right drag must not grow height, got " + rightGrown.height)
        const tinyDet = { x: 50, y: 50, width: 20, height: 20 }
        const tinyOff = BoxGesture.pressOffsetForHandle("right", tinyDet, 70, 60)
        const tinyRight = BoxGesture.resizeWithOffset(
            "right", tinyDet, 71, 60, tinyOff.x, tinyOff.y, bounds, 48)
        if (!nearly(tinyRight.height, 20, 0.1))
            out.push("first-pixel right drag on 20×20 must keep height 20, got " + tinyRight.height)
        if (tinyRight.width < 20.5)
            out.push("first-pixel right drag on 20×20 should widen, got " + tinyRight.width)

        // Finding 3: overlay geometry replaces the stale annotations entry for hit tests.
        const stale = [{ x: 50, y: 50, width: 60, height: 60, class: "0", confidence: 1 }]
        const overlay = { x: 120, y: 120, width: 60, height: 60, class: "0", confidence: 1 }
        const staleHit = BoxGesture.resolveAnnotateTap(
            stale, 120, 120, imgW, imgH, paintedW, paintedH, 1, 1,
            0, null, false, 0, 0, 10)
        if (staleHit.action !== "empty")
            out.push("stale geom at old spot: tap on moved centre without overlay should be empty")
        const overlayHit = BoxGesture.resolveAnnotateTap(
            stale, 120, 120, imgW, imgH, paintedW, paintedH, 1, 1,
            0, overlay, false, 0, 0, 10)
        if (overlayHit.action !== "keep" && !(overlayHit.action === "select" && overlayHit.index === 0))
            out.push("overlay geom: tap on moved centre should keep/select 0, got "
                     + JSON.stringify(overlayHit))

        if (BoxGesture.defaultMinBoxPx !== 48)
            out.push("defaultMinBoxPx expected 48")
        if (BoxGesture.defaultHandleTouchDp !== 48)
            out.push("defaultHandleTouchDp expected 48")

        collectedProblems = out
        ready = true
    }
}
