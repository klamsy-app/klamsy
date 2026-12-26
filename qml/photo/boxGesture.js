.pragma library

// Photo-annotate box gestures: tap vs drag, nested hit order, knob zones, offset resize.
// Coordinates are in the Image item's local space (same as paintedWidth / ResizableRectangle).

var defaultTapSlopPx = 10
var defaultHandleTouchDp = 48
var defaultMinBoxPx = 48
// When a box is narrower/shorter than 2× handle touch, each knob half-size on that axis
// shrinks to this fraction of the box so a central move zone remains.
var smallBoxKnobHalfFraction = 1 / 3

// Prediction class chip under the finger (objectName "predictionClassLabel" on the image).
// Shared by Main.qml and ui-layout annotate scenes.
function predictionLabelAt(imageItem, imageX, imageY) {
    if (!imageItem || !imageItem.children)
        return null
    for (let i = 0; i < imageItem.children.length; ++i) {
        const child = imageItem.children[i]
        if (!child || child.objectName !== "predictionClassLabel" || !child.visible)
            continue
        const local = child.mapFromItem(imageItem, imageX, imageY)
        if (local.x >= 0 && local.y >= 0 && local.x <= child.width && local.y <= child.height)
            return child
    }
    return null
}

// Label-first annotate routing: a class chip opens "What is it?" (openEditor true).
// action: "none" | "label"; index is the annotation index when action is "label".
function resolveAnnotateLabelTap(imageItem, imageX, imageY) {
    const label = predictionLabelAt(imageItem, imageX, imageY)
    if (!label)
        return { action: "none", index: -1, openEditor: false }
    const idx = label.annotationIndex
    if (idx === undefined || idx === null || idx < 0)
        return { action: "none", index: -1, openEditor: false }
    return { action: "label", index: idx, openEditor: true }
}

// Photo-annotate nested tap routing (shared by Main.qml and ui-layout scenes).
// action: "empty" (nothing under finger), "keep" (active box stays), "select" (activate index).
function resolveAnnotateTap(annotations, imageX, imageY,
                            imageWidth, imageHeight, paintedWidth, paintedHeight,
                            widthScaleFactor, heightScaleFactor,
                            activeIndex, overlayPrediction,
                            hasLastTap, lastTapX, lastTapY, tapSlopPx) {
    const hitList = withEditingOverlay(annotations, activeIndex, overlayPrediction)
    const containing = containingIndices(
        hitList, imageX, imageY,
        imageWidth, imageHeight, paintedWidth, paintedHeight,
        widthScaleFactor, heightScaleFactor)
    if (!containing || containing.length === 0)
        return { action: "empty", index: -1 }

    const withinSlop = !!hasLastTap
                       && !pastTapSlop(lastTapX, lastTapY, imageX, imageY, tapSlopPx)
    let prevSmallest = -1
    if (hasLastTap) {
        const prev = containingIndices(
            hitList, lastTapX, lastTapY,
            imageWidth, imageHeight, paintedWidth, paintedHeight,
            widthScaleFactor, heightScaleFactor)
        if (prev.length > 0)
            prevSmallest = prev[0]
    }
    const nowSmallest = containing[0]
    const sameSpot = isSameSpotTap(
        containing, activeIndex, prevSmallest, nowSmallest, withinSlop)
    const next = nextNestedIndex(containing, activeIndex, sameSpot)
    if (next < 0)
        return { action: "empty", index: -1 }
    if (activeIndex >= 0 && next === activeIndex)
        return { action: "keep", index: next }
    return { action: "select", index: next }
}

// Hit-testing list: the active edit overlay's current geometry replaces the stale
// annotations entry so a moved-but-not-committed box still receives taps.
function withEditingOverlay(annotations, editingIndex, overlayPrediction) {
    if (!annotations)
        return []
    if (editingIndex === undefined || editingIndex === null || editingIndex < 0
            || editingIndex >= annotations.length || !overlayPrediction)
        return annotations
    const out = []
    for (let i = 0; i < annotations.length; ++i) {
        if (i === editingIndex) {
            const base = annotations[i] || {}
            out.push({
                x: overlayPrediction.x,
                y: overlayPrediction.y,
                width: overlayPrediction.width,
                height: overlayPrediction.height,
                class: overlayPrediction.class !== undefined ? overlayPrediction.class : base.class,
                confidence: overlayPrediction.confidence !== undefined
                            ? overlayPrediction.confidence : base.confidence,
                boxId: base.boxId
            })
        } else {
            out.push(annotations[i])
        }
    }
    return out
}

// Screen-space bounding box for a centre-based annotation (PredictionRectangle layout).
function annotationScreenRect(prediction, imageWidth, imageHeight, paintedWidth, paintedHeight,
                              widthScaleFactor, heightScaleFactor) {
    if (!prediction)
        return null
    const w = Number(prediction.width) * widthScaleFactor
    const h = Number(prediction.height) * heightScaleFactor
    const x = Number(prediction.x) * widthScaleFactor + (imageWidth - paintedWidth) / 2 - w / 2
    const y = Number(prediction.y) * heightScaleFactor + (imageHeight - paintedHeight) / 2 - h / 2
    return { x: x, y: y, width: w, height: h }
}

function rectContains(rect, x, y) {
    if (!rect)
        return false
    return x >= rect.x && x <= rect.x + rect.width
            && y >= rect.y && y <= rect.y + rect.height
}

function rectArea(rect) {
    if (!rect)
        return 0
    return Math.max(0, rect.width) * Math.max(0, rect.height)
}

// Indices of annotations whose screen rect contains (x, y), smallest area first.
function containingIndices(annotations, x, y, imageWidth, imageHeight, paintedWidth, paintedHeight,
                           widthScaleFactor, heightScaleFactor) {
    const hits = []
    if (!annotations)
        return hits
    for (let i = 0; i < annotations.length; ++i) {
        const r = annotationScreenRect(annotations[i], imageWidth, imageHeight,
                                       paintedWidth, paintedHeight,
                                       widthScaleFactor, heightScaleFactor)
        if (rectContains(r, x, y))
            hits.push({ index: i, area: rectArea(r) })
    }
    hits.sort(function(a, b) {
        if (a.area !== b.area)
            return a.area - b.area
        return a.index - b.index
    })
    const out = []
    for (let j = 0; j < hits.length; ++j)
        out.push(hits[j].index)
    return out
}

// Nested tap cycle: first tap → smallest; same spot while that box is active → next larger.
function nextNestedIndex(containing, activeIndex, sameSpot) {
    if (!containing || containing.length === 0)
        return -1
    if (!sameSpot || activeIndex < 0)
        return containing[0]
    let pos = -1
    for (let i = 0; i < containing.length; ++i) {
        if (containing[i] === activeIndex) {
            pos = i
            break
        }
    }
    if (pos < 0)
        return containing[0]
    return containing[(pos + 1) % containing.length]
}

// Same-spot cycle: finger stack still includes the active box, and either the smallest
// box under the finger matches the previous tap's smallest or the finger stayed in slop.
function isSameSpotTap(containing, activeIndex, prevSmallest, nowSmallest, withinSlop) {
    if (!containing || containing.length === 0 || activeIndex < 0)
        return false
    let includesActive = false
    for (let i = 0; i < containing.length; ++i) {
        if (containing[i] === activeIndex) {
            includesActive = true
            break
        }
    }
    if (!includesActive)
        return false
    if (withinSlop)
        return true
    return prevSmallest >= 0 && nowSmallest >= 0 && prevSmallest === nowSmallest
}

function distance(ax, ay, bx, by) {
    const dx = ax - bx
    const dy = ay - by
    return Math.sqrt(dx * dx + dy * dy)
}

function pastTapSlop(ax, ay, bx, by, slopPx) {
    const slop = (slopPx === undefined || slopPx === null || slopPx < 0)
                 ? defaultTapSlopPx : slopPx
    return distance(ax, ay, bx, by) > slop
}

// Which knob/move zone contains the point. Corners win over sides; move is the remainder.
// handleTouch is in the same local units as the box (already divided by image scale if needed).
function hitHandle(boxX, boxY, boxW, boxH, localX, localY, handleTouch) {
    const touch = Math.max(1, handleTouch)
    const defaultHalf = touch / 2
    // Shrink knob half-sizes on a short axis so the centre stays a move zone.
    const halfX = boxW < 2 * touch ? boxW * smallBoxKnobHalfFraction : defaultHalf
    const halfY = boxH < 2 * touch ? boxH * smallBoxKnobHalfFraction : defaultHalf
    const left = boxX
    const right = boxX + boxW
    const top = boxY
    const bottom = boxY + boxH
    const cx = boxX + boxW / 2
    const cy = boxY + boxH / 2

    function near(px, py, qx, qy) {
        return Math.abs(px - qx) <= halfX && Math.abs(py - qy) <= halfY
    }

    if (near(localX, localY, left, top))
        return "topLeft"
    if (near(localX, localY, right, top))
        return "topRight"
    if (near(localX, localY, left, bottom))
        return "bottomLeft"
    if (near(localX, localY, right, bottom))
        return "bottomRight"
    if (near(localX, localY, left, cy))
        return "left"
    if (near(localX, localY, right, cy))
        return "right"
    if (near(localX, localY, cx, top))
        return "top"
    if (near(localX, localY, cx, bottom))
        return "bottom"

    // Inflated bounds so side/corner zones that hang outside still count as "on the active box".
    const inflateX = Math.max(halfX, defaultHalf)
    const inflateY = Math.max(halfY, defaultHalf)
    if (localX >= left - inflateX && localX <= right + inflateX
            && localY >= top - inflateY && localY <= bottom + inflateY
            && localX >= left && localX <= right && localY >= top && localY <= bottom)
        return "move"
    if (localX >= left - inflateX && localX <= right + inflateX
            && localY >= top - inflateY && localY <= bottom + inflateY)
        return "chrome" // on a knob that sits outside the fill, not empty photo
    return ""
}

function pointOnActiveBox(boxX, boxY, boxW, boxH, localX, localY, handleTouch) {
    return hitHandle(boxX, boxY, boxW, boxH, localX, localY, handleTouch) !== ""
}

function handleControlsWidth(handle) {
    return handle === "left" || handle === "right"
            || handle === "topLeft" || handle === "topRight"
            || handle === "bottomLeft" || handle === "bottomRight"
}

function handleControlsHeight(handle) {
    return handle === "top" || handle === "bottom"
            || handle === "topLeft" || handle === "topRight"
            || handle === "bottomLeft" || handle === "bottomRight"
}

// Apply a finger move keeping the grabbed edge's offset to the finger (no snap).
// fingerX/Y are absolute in the same space as the box; press offset was finger - edge at press.
// Minimum size is applied only on axes the handle controls; the other axis is never grown.
function resizeWithOffset(handle, box, fingerX, fingerY, offsetX, offsetY, bounds, minSize) {
    const minW = Math.max(1, minSize)
    const minH = Math.max(1, minSize)
    let x = box.x
    let y = box.y
    let w = box.width
    let h = box.height
    const right = x + w
    const bottom = y + h

    const edgeX = fingerX - offsetX
    const edgeY = fingerY - offsetY

    if (handle === "move") {
        x = fingerX - offsetX
        y = fingerY - offsetY
        x = Math.max(bounds.left, Math.min(x, bounds.right - w))
        y = Math.max(bounds.top, Math.min(y, bounds.bottom - h))
        return { x: x, y: y, width: w, height: h }
    }

    if (handle === "left" || handle === "topLeft" || handle === "bottomLeft") {
        const newX = Math.min(edgeX, right - minW)
        x = Math.max(bounds.left, newX)
        w = right - x
    }
    if (handle === "right" || handle === "topRight" || handle === "bottomRight") {
        const newRight = Math.max(edgeX, x + minW)
        w = Math.min(bounds.right, newRight) - x
    }
    if (handle === "top" || handle === "topLeft" || handle === "topRight") {
        const newY = Math.min(edgeY, bottom - minH)
        y = Math.max(bounds.top, newY)
        h = bottom - y
    }
    if (handle === "bottom" || handle === "bottomLeft" || handle === "bottomRight") {
        const newBottom = Math.max(edgeY, y + minH)
        h = Math.min(bounds.bottom, newBottom) - y
    }

    if (handleControlsWidth(handle) && w < minW)
        w = minW
    if (handleControlsHeight(handle) && h < minH)
        h = minH
    if (x + w > bounds.right)
        x = bounds.right - w
    if (y + h > bounds.bottom)
        y = bounds.bottom - h
    if (x < bounds.left)
        x = bounds.left
    if (y < bounds.top)
        y = bounds.top

    return { x: x, y: y, width: w, height: h }
}

function pressOffsetForHandle(handle, box, fingerX, fingerY) {
    const right = box.x + box.width
    const bottom = box.y + box.height
    const cx = box.x + box.width / 2
    const cy = box.y + box.height / 2
    let edgeX = fingerX
    let edgeY = fingerY
    if (handle === "move")
        return { x: fingerX - box.x, y: fingerY - box.y }
    if (handle === "left" || handle === "topLeft" || handle === "bottomLeft")
        edgeX = box.x
    if (handle === "right" || handle === "topRight" || handle === "bottomRight")
        edgeX = right
    if (handle === "top" || handle === "topLeft" || handle === "topRight")
        edgeY = box.y
    if (handle === "bottom" || handle === "bottomLeft" || handle === "bottomRight")
        edgeY = bottom
    if (handle === "left" || handle === "right")
        edgeY = cy
    if (handle === "top" || handle === "bottom")
        edgeX = cx
    return { x: fingerX - edgeX, y: fingerY - edgeY }
}

function photoBounds(imageWidth, imageHeight, paintedWidth, paintedHeight) {
    const left = (imageWidth - paintedWidth) / 2
    const top = (imageHeight - paintedHeight) / 2
    return {
        left: left,
        top: top,
        right: left + paintedWidth,
        bottom: top + paintedHeight
    }
}
