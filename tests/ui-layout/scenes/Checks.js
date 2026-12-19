// Geometry rules for a screen, the same on every machine (unlike pixels, which depend on fonts).
// problems() returns a list of sentences; an empty list means the screen is in order.

function allItems(item, out) {
    if (!item)
        return out
    out.push(item)
    const kids = item.children
    if (kids) {
        for (let i = 0; i < kids.length; ++i)
            allItems(kids[i], out)
    }
    return out
}

function isButton(it) {
    return it.clicked !== undefined && it.down !== undefined && typeof it.text === "string"
}

function visibleInChain(it) {
    for (let p = it; p; p = p.parent) {
        if (p.visible === false)
            return false
    }
    return true
}

function flickableOf(it) {
    for (let p = it.parent; p; p = p.parent) {
        if (p.contentItem !== undefined && p.contentY !== undefined && p.flick !== undefined)
            return p
    }
    return null
}

// root: the item that is the whole window; popups: the dialogs that are open on it
function problems(root, popups) {
    const W = root.width, H = root.height
    const out = []
    popups.forEach(function (p) {
        const name = p.title || "a dialog"
        if (!p.visible) {
            out.push(name + ": is not shown")
            return
        }
        const bg = p.background
        const tl = bg.mapToItem(root, 0, 0)
        const left = tl.x, top = tl.y
        const right = W - (tl.x + bg.width), bottom = H - (tl.y + bg.height)
        const where = " (left " + Math.round(left) + ", right " + Math.round(right)
                      + ", top " + Math.round(top) + ", bottom " + Math.round(bottom) + ")"
        if (left < -1 || right < -1 || top < -1 || bottom < -1)
            out.push(name + ": goes outside the window" + where)
        if (Math.abs(left - right) > 2)
            out.push(name + ": is not centred sideways" + where)
        if (Math.abs(top - bottom) > 2)
            out.push(name + ": is not centred up and down" + where)

        const parts = [p.contentItem, p.footer, p.header]
        parts.forEach(function (part) {
            if (!part)
                return
            allItems(part, []).forEach(function (it) {
                if (!isButton(it) || !visibleInChain(it))
                    return
                const label = name + ": button \"" + it.text + "\""
                const flick = flickableOf(it)
                // a row that scrolls sideways (the tabs) is meant to; it is inside the dialog, checked above
                if (flick && (flick.flickableDirection === 1 || flick.orientation === 1))
                    return
                if (flick) {
                    // in a scrolling area: it must be reachable by scrolling, and not wider than the area
                    const c = it.mapToItem(flick.contentItem, 0, 0)
                    if (c.x < -1 || c.x + it.width > flick.width + 1)
                        out.push(label + " is wider than its area (x " + Math.round(c.x) + ", width "
                                  + Math.round(it.width) + ", area " + Math.round(flick.width) + ")")
                    if (c.y + it.height > flick.contentHeight + 1)
                        out.push(label + " is below the end of the scrolling area")
                    if (flick.contentHeight > flick.height + 1 && !flick.interactive)
                        out.push(label + " is in an area that is taller than the screen and cannot scroll")
                    return
                }
                const pos = it.mapToItem(root, 0, 0)
                if (pos.x < left - 1 || pos.x + it.width > left + bg.width + 1
                        || pos.y < top - 1 || pos.y + it.height > top + bg.height + 1)
                    out.push(label + " sticks out of the dialog")
            })
        })
    })
    return out
}
