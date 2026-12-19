.pragma library

// Pure geometry for the camera viewfinder and the matching photo placement.
// Coordinates are in the media parent (CameraScreen / annotate stage): viewStart is
// already past the chrome strip in that space.

var ratioOrder = ["4:3", "16:9", "1:1", "full"]

function normalizeRatio(ratio) {
    var r = (ratio === undefined || ratio === null) ? "4:3" : ("" + ratio).toLowerCase()
    if (r === "full" || r === "1:1" || r === "16:9" || r === "4:3")
        return r
    return "4:3"
}

function displayLabel(ratio) {
    var r = normalizeRatio(ratio)
    if (r === "full")
        return "Full"
    return r
}

function nextRatio(ratio) {
    var r = normalizeRatio(ratio)
    var i = ratioOrder.indexOf(r)
    if (i < 0)
        return "4:3"
    return ratioOrder[(i + 1) % ratioOrder.length]
}

function frameRect(ratio, winW, winH, viewStart, landscape) {
    var shortSide = landscape ? winH : winW
    var longSide = landscape ? winW : winH
    var available = Math.max(0, longSide - viewStart)
    var r = normalizeRatio(ratio)

    if (r === "full")
        return { x: 0, y: 0, width: winW, height: winH }

    var length
    var start = viewStart

    if (r === "1:1") {
        length = shortSide
        start = viewStart + shortSide * (4 / 3 - 1) / 2
    } else if (r === "16:9") {
        length = shortSide * 16 / 9
    } else {
        length = shortSide * 4 / 3
    }

    if (length > available)
        length = available
    if (start < viewStart)
        start = viewStart
    if (start + length > longSide) {
        start = Math.max(viewStart, longSide - length)
        if (start + length > longSide)
            length = Math.max(0, longSide - start)
    }

    if (landscape)
        return { x: start, y: 0, width: length, height: shortSide }
    return { x: 0, y: start, width: shortSide, height: length }
}

// Map an upright image size to the named ratio used for placement (Full when it
// matches the window's own aspect). Uses the image's long/short ratio only.
function ratioForImage(imgW, imgH, winW, winH) {
    if (!(imgW > 0) || !(imgH > 0) || !(winW > 0) || !(winH > 0))
        return "4:3"
    var imgLong = Math.max(imgW, imgH)
    var imgShort = Math.min(imgW, imgH)
    var winLong = Math.max(winW, winH)
    var winShort = Math.min(winW, winH)
    var imgA = imgLong / imgShort
    var winA = winLong / winShort
    if (Math.abs(imgA - winA) < 0.04)
        return "full"
    if (Math.abs(imgA - 1) < 0.03)
        return "1:1"
    if (Math.abs(imgA - 16 / 9) < 0.06)
        return "16:9"
    if (Math.abs(imgA - 4 / 3) < 0.06)
        return "4:3"
    return "custom:" + imgA
}

// Place an upright image so the whole picture is visible (never cropped).
// Matching orientation: full short side, starts at viewStart (same as the viewfinder).
// Cross orientation: fit in the area from viewStart to the far edge.
function frameRectForImage(imgW, imgH, winW, winH, viewStart, landscape) {
    if (!(imgW > 0) || !(imgH > 0) || !(winW > 0) || !(winH > 0))
        return frameRect("4:3", winW, winH, viewStart, landscape)

    var imgLandscape = imgW >= imgH
    var screenLandscape = !!landscape
    var aspect = imgW / imgH // width / height of the upright image

    // Matching orientation (or square): same placement as the named viewfinder ratio.
    if (imgLandscape === screenLandscape || Math.abs(aspect - 1) < 0.03) {
        var named = ratioForImage(imgW, imgH, winW, winH)
        if (named.indexOf("custom:") !== 0)
            return frameRect(named, winW, winH, viewStart, landscape)

        var longOverShort = parseFloat(named.substring("custom:".length))
        if (!(longOverShort > 0))
            return frameRect("4:3", winW, winH, viewStart, landscape)

        var shortSide = landscape ? winH : winW
        var longSide = landscape ? winW : winH
        var available = Math.max(0, longSide - viewStart)
        var length = shortSide * longOverShort
        if (length > available)
            length = available
        var start = viewStart
        if (landscape)
            return { x: start, y: 0, width: length, height: shortSide }
        return { x: 0, y: start, width: shortSide, height: length }
    }

    // Cross orientation: show the whole image inside the open area past viewStart.
    if (landscape) {
        // Portrait image on a landscape screen: full height, width from aspect, left at viewStart.
        var h = winH
        var w = h * aspect
        var maxW = Math.max(0, winW - viewStart)
        if (w > maxW && maxW > 0) {
            w = maxW
            h = w / aspect
        }
        return { x: viewStart, y: (winH - h) / 2, width: w, height: h }
    }

    // Landscape image on a portrait screen: full width, top at viewStart.
    var pw = winW
    var ph = pw / aspect
    var maxH = Math.max(0, winH - viewStart)
    if (ph > maxH && maxH > 0) {
        ph = maxH
        pw = ph * aspect
    }
    return { x: (winW - pw) / 2, y: viewStart, width: pw, height: ph }
}
