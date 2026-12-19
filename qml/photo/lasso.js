.pragma library

// Pure geometry for free-hand (lasso) outlines on the painted photo.
// Points are in the Image item's local coordinates (same space as paintedWidth/Height).

var minGesturePoints = 4
var minScreenPx = 12

function paintedRect(imageWidth, imageHeight, paintedWidth, paintedHeight) {
    var left = (imageWidth - paintedWidth) / 2
    var top = (imageHeight - paintedHeight) / 2
    return {
        x: left,
        y: top,
        width: paintedWidth,
        height: paintedHeight
    }
}

function clampPoint(x, y, rect) {
    var right = rect.x + rect.width
    var bottom = rect.y + rect.height
    return {
        x: Math.max(rect.x, Math.min(right, x)),
        y: Math.max(rect.y, Math.min(bottom, y))
    }
}

function clampPoints(points, rect) {
    var out = []
    if (!points)
        return out
    for (var i = 0; i < points.length; ++i) {
        var p = points[i]
        out.push(clampPoint(p.x, p.y, rect))
    }
    return out
}

// Bounding box of points, or null when the gesture is too small / too short to count as a draw.
// screenScale turns local image coordinates into on-screen pixels (Image.scale).
function boundingRectFromPoints(points, screenScale) {
    var scale = (screenScale === undefined || screenScale === null || screenScale <= 0)
                ? 1 : screenScale
    if (!points || points.length < minGesturePoints)
        return null

    var minX = points[0].x
    var maxX = points[0].x
    var minY = points[0].y
    var maxY = points[0].y
    for (var i = 1; i < points.length; ++i) {
        var pt = points[i]
        minX = Math.min(minX, pt.x)
        maxX = Math.max(maxX, pt.x)
        minY = Math.min(minY, pt.y)
        maxY = Math.max(maxY, pt.y)
    }

    var width = maxX - minX
    var height = maxY - minY
    if (width * scale < minScreenPx || height * scale < minScreenPx)
        return null

    return {
        x: minX,
        y: minY,
        width: width,
        height: height
    }
}
