.pragma library

// Shared layout for upright menus/sheets on a portrait-locked window while the phone
// is turned (deviceOrientation.rotation 0/90/180/270). Visual AABB in host coordinates;
// panel content is drawn at rotation -rot so it reads upright for the holder.

function normalizeRotation(rotation) {
    const r = Number(rotation)
    if (!isFinite(r))
        return 0
    return ((Math.round(r) % 360) + 360) % 360
}

function liveRotation(deviceOrientation) {
    if (!deviceOrientation)
        return 0
    return normalizeRotation(deviceOrientation.rotation)
}

function itemVisualRect(item, host) {
    if (!item || !host)
        return { x: 0, y: 0, width: 0, height: 0 }
    const c1 = item.mapToItem(host, 0, 0)
    const c2 = item.mapToItem(host, item.width, 0)
    const c3 = item.mapToItem(host, 0, item.height)
    const c4 = item.mapToItem(host, item.width, item.height)
    const minX = Math.min(c1.x, c2.x, c3.x, c4.x)
    const maxX = Math.max(c1.x, c2.x, c3.x, c4.x)
    const minY = Math.min(c1.y, c2.y, c3.y, c4.y)
    const maxY = Math.max(c1.y, c2.y, c3.y, c4.y)
    return { x: minX, y: minY, width: maxX - minX, height: maxY - minY }
}

function insetValue(systemBarsInsets, side) {
    if (!systemBarsInsets)
        return 0
    const v = systemBarsInsets[side]
    return (typeof v === "number" && isFinite(v)) ? v : 0
}

function safeBounds(hostWidth, hostHeight, systemBarsInsets, pad) {
    const p = (typeof pad === "number") ? pad : 8
    const left = insetValue(systemBarsInsets, "left") + p
    const top = insetValue(systemBarsInsets, "top") + p
    const right = hostWidth - insetValue(systemBarsInsets, "right") - p
    const bottom = hostHeight - insetValue(systemBarsInsets, "bottom") - p
    return { left: left, top: top, right: right, bottom: bottom }
}

function readingSize(hostWidth, hostHeight, rot, preferredWidth, systemBarsInsets, pad) {
    const p = (typeof pad === "number") ? pad : 8
    const insetL = insetValue(systemBarsInsets, "left")
    const insetR = insetValue(systemBarsInsets, "right")
    const insetT = insetValue(systemBarsInsets, "top")
    const insetB = insetValue(systemBarsInsets, "bottom")
    if (rot === 90 || rot === 270) {
        // Panel width is along the holder's horizontal (window's long side when turned).
        return {
            width: Math.min(preferredWidth, Math.max(0, hostHeight - insetT - insetB - 2 * p)),
            maxHeight: Math.max(0, hostWidth - insetL - insetR - 2 * p)
        }
    }
    return {
        width: Math.min(preferredWidth, Math.max(0, hostWidth - insetL - insetR - 2 * p)),
        maxHeight: Math.max(0, hostHeight - insetT - insetB - 2 * p)
    }
}

// A WxH panel rotated ±90 inside an HxW box is centred; its unrotated bounds stick past
// the box by |W-H|/2. Parent/window scissoring clips that strip — nudge the box so the
// unrotated panel stays inside the safe area (toward the centre from a flush edge).
function nudgeBoxForUnrotatedPanel(box, panelW, panelH, hostWidth, hostHeight, pad,
                                   systemBarsInsets) {
    const safe = safeBounds(hostWidth, hostHeight, systemBarsInsets, pad)
    const safeW = Math.max(0, safe.right - safe.left)
    const safeH = Math.max(0, safe.bottom - safe.top)
    // Wide centred dialogs (panel wider than the safe band) cannot sit unrotated inside;
    // leave the visual AABB alone. Compact sheets (Photo info) need the nudge so
    // scissoring does not clip the pre-transform panel at 90/270.
    if (panelW > safeW || panelH > safeH)
        return box
    let px = box.x + box.width * 0.5 - panelW * 0.5
    let py = box.y + box.height * 0.5 - panelH * 0.5
    let dx = 0
    let dy = 0
    if (px < safe.left)
        dx = safe.left - px
    else if (px + panelW > safe.right)
        dx = safe.right - (px + panelW)
    if (py < safe.top)
        dy = safe.top - py
    else if (py + panelH > safe.bottom)
        dy = safe.bottom - (py + panelH)
    return {
        x: box.x + dx,
        y: box.y + dy,
        width: box.width,
        height: box.height
    }
}

function boxSizeFromPanel(rot, panelW, panelH) {
    if (rot === 90 || rot === 270)
        return { width: panelH, height: panelW }
    return { width: panelW, height: panelH }
}

function panelSizeFromBox(rot, boxW, boxH) {
    if (rot === 90 || rot === 270)
        return { width: boxH, height: boxW }
    return { width: boxW, height: boxH }
}

function clampBox(boxX, boxY, boxW, boxH, safe) {
    let x = boxX
    let y = boxY
    let w = boxW
    let h = boxH
    if (x < safe.left)
        x = safe.left
    if (y < safe.top)
        y = safe.top
    if (x + w > safe.right)
        x = safe.right - w
    if (y + h > safe.bottom)
        y = safe.bottom - h
    if (x < safe.left) {
        x = safe.left
        w = Math.max(0, safe.right - safe.left)
    }
    if (y < safe.top) {
        y = safe.top
        h = Math.max(0, safe.bottom - safe.top)
    }
    if (x + w > safe.right)
        w = Math.max(0, safe.right - x)
    if (y + h > safe.bottom)
        h = Math.max(0, safe.bottom - y)
    return { x: x, y: y, width: w, height: h }
}

// Outer corner of an opener farthest from the window centre (⋮ menus).
function outerCorner(item, host) {
    if (!item || !host)
        return { x: 0, y: 0 }
    const c1 = item.mapToItem(host, 0, 0)
    const c2 = item.mapToItem(host, item.width, 0)
    const c3 = item.mapToItem(host, 0, item.height)
    const c4 = item.mapToItem(host, item.width, item.height)
    const corners = [c1, c2, c3, c4]
    const cx = host.width * 0.5
    const cy = host.height * 0.5
    let best = corners[0]
    let bestD = -1
    for (let i = 0; i < corners.length; ++i) {
        const c = corners[i]
        const dx = c.x - cx
        const dy = c.y - cy
        const d = dx * dx + dy * dy
        if (d > bestD) {
            bestD = d
            best = c
        }
    }
    return { x: best.x, y: best.y }
}

// Corner nearest the opener sits at the opener's outer corner; opposite grows toward centre.
function boxFromOuterCorner(outer, boxW, boxH, hostWidth, hostHeight) {
    const cx = hostWidth * 0.5
    const cy = hostHeight * 0.5
    const growLeft = outer.x >= cx
    const growUp = outer.y >= cy
    return {
        x: growLeft ? (outer.x - boxW) : outer.x,
        y: growUp ? (outer.y - boxH) : outer.y,
        width: boxW,
        height: boxH
    }
}

// Control on an edge: panel centred on it along that edge, growing toward the centre.
// rot 0 drops below the control (PackPicker). When safe bounds are given and the chip
// sits too close to a short window edge for the box to centre on it (typical ⓘ row at
// 90/270), centre the box in the safe band on that axis so clamp does not pin it to the
// status or navigation bar.
function boxFromEdgeAnchor(rot, anchor, boxW, boxH, fallbackTop, safe) {
    const chip = anchor || { x: 0, y: fallbackTop || 0, width: 0, height: 0 }
    if (rot === 0) {
        return {
            x: chip.x + chip.width * 0.5 - boxW * 0.5,
            y: Math.max(chip.y + chip.height, fallbackTop || 0),
            width: boxW,
            height: boxH
        }
    }
    if (rot === 90 || rot === 270) {
        let y = chip.y + chip.height * 0.5 - boxH * 0.5
        if (safe) {
            const chipMid = chip.y + chip.height * 0.5
            const minMid = safe.top + boxH * 0.5
            const maxMid = safe.bottom - boxH * 0.5
            if (maxMid >= minMid && (chipMid < minMid || chipMid > maxMid))
                y = (safe.top + safe.bottom - boxH) * 0.5
        }
        return {
            x: rot === 90 ? (chip.x + chip.width) : (chip.x - boxW),
            y: y,
            width: boxW,
            height: boxH
        }
    }
    // 180: holder's top is the window's bottom edge; grow toward centre (up).
    return {
        x: chip.x + chip.width * 0.5 - boxW * 0.5,
        y: chip.y - boxH,
        width: boxW,
        height: boxH
    }
}

// No opener: grow from the holder's bottom edge toward the centre (turned sheets).
function boxFromHolderBottom(rot, hostWidth, hostHeight, boxW, boxH, safe) {
    if (rot === 90) {
        // Holder bottom = window right.
        return {
            x: safe.right - boxW,
            y: (hostHeight - boxH) * 0.5,
            width: boxW,
            height: boxH
        }
    }
    if (rot === 270) {
        // Holder bottom = window left.
        return {
            x: safe.left,
            y: (hostHeight - boxH) * 0.5,
            width: boxW,
            height: boxH
        }
    }
    if (rot === 180) {
        // Holder bottom = window top.
        return {
            x: (hostWidth - boxW) * 0.5,
            y: safe.top,
            width: boxW,
            height: boxH
        }
    }
    // 0: window edge of the window.
    return {
        x: (hostWidth - boxW) * 0.5,
        y: safe.bottom - boxH,
        width: boxW,
        height: boxH
    }
}

// No opener control: centred on the screen, upright.
function boxCentred(hostWidth, hostHeight, boxW, boxH) {
    return {
        x: (hostWidth - boxW) * 0.5,
        y: (hostHeight - boxH) * 0.5,
        width: boxW,
        height: boxH
    }
}

// Centred dialogs (Settings, pack editor, wizards): reading frame for the holder,
// width capped at preferredWidth (default 720), height fills the reading max.
function centredDialogLayout(hostWidth, hostHeight, rot, systemBarsInsets, pad, preferredWidth) {
    const preferred = (typeof preferredWidth === "number" && preferredWidth > 0)
                      ? preferredWidth : 720
    const p = (typeof pad === "number") ? pad : 8
    const reading = readingSize(hostWidth, hostHeight, rot, preferred, systemBarsInsets, p)
    const panelW = reading.width
    const panelH = reading.maxHeight
    return layout(hostWidth, hostHeight, rot, panelW, panelH, systemBarsInsets, p, "centre", null)
}

// Full layout: returns { box:{x,y,width,height}, panel:{width,height}, rotation }.
// mode: "edge" | "corner" | "bottom" | "centre"
function layout(hostWidth, hostHeight, rot, panelW, panelH, systemBarsInsets, pad, mode, anchorOrOuter) {
    const safe = safeBounds(hostWidth, hostHeight, systemBarsInsets, pad)
    const sizes = boxSizeFromPanel(rot, panelW, panelH)
    let boxW = sizes.width
    let boxH = sizes.height
    let raw
    if (mode === "corner") {
        const outer = anchorOrOuter || { x: safe.right, y: safe.top }
        raw = boxFromOuterCorner(outer, boxW, boxH, hostWidth, hostHeight)
    } else if (mode === "bottom") {
        raw = boxFromHolderBottom(rot, hostWidth, hostHeight, boxW, boxH, safe)
    } else if (mode === "centre") {
        raw = boxCentred(hostWidth, hostHeight, boxW, boxH)
    } else {
        const insetT = insetValue(systemBarsInsets, "top")
        raw = boxFromEdgeAnchor(rot, anchorOrOuter, boxW, boxH, insetT + (pad || 8), safe)
    }
    const clamped = clampBox(raw.x, raw.y, raw.width, raw.height, safe)
    const panel = panelSizeFromBox(rot, clamped.width, clamped.height)
    // Keep the pre-transform panel inside the safe area so 90/270 edge sheets are not
    // scissored into the status or navigation bars. Corner sheets re-attach to the opener
    // afterward so the nudge does not leave them floating mid-screen.
    let box = clamped
    if (rot === 90 || rot === 270) {
        box = nudgeBoxForUnrotatedPanel(clamped, panel.width, panel.height,
                                        hostWidth, hostHeight, pad || 8,
                                        systemBarsInsets)
        if (mode === "corner" && anchorOrOuter) {
            const outer = anchorOrOuter
            const growLeft = outer.x >= hostWidth * 0.5
            const growUp = outer.y >= hostHeight * 0.5
            const attached = {
                x: growLeft ? (outer.x - box.width) : outer.x,
                y: growUp ? (outer.y - box.height) : outer.y,
                width: box.width,
                height: box.height
            }
            box = clampBox(attached.x, attached.y, attached.width, attached.height, safe)
            box = nudgeBoxForUnrotatedPanel(box, panel.width, panel.height,
                                            hostWidth, hostHeight, pad || 8,
                                            systemBarsInsets)
            // Prefer the opener corner over mid-screen: shift back on axes the nudge moved away.
            let x = box.x
            let y = box.y
            if (growLeft)
                x = Math.min(x, Math.max(safe.left, outer.x - box.width))
            else
                x = Math.max(x, Math.min(outer.x, safe.right - box.width))
            if (growUp)
                y = Math.min(y, Math.max(safe.top, outer.y - box.height))
            else
                y = Math.max(y, Math.min(outer.y, safe.bottom - box.height))
            box = clampBox(x, y, box.width, box.height, safe)
        }
    }
    return {
        box: box,
        panel: panel,
        rotation: -rot
    }
}
