import QtQuick
import QtQuick.Controls
import "../../../qml"

// Active pack is the first pack row; "More below" when the pack list overflows.
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []

    function findNamed(item, name, out) {
        if (!item)
            return out
        if (item.objectName === name)
            out.push(item)
        if (typeof item.count === "number") {
            if (typeof item.itemAtIndex === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAtIndex(i), name, out)
            } else if (typeof item.itemAt === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAt(i), name, out)
            }
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        if (item.contentItem)
            findNamed(item.contentItem, name, out)
        if (item.contentData) {
            for (let i = 0; i < item.contentData.length; ++i)
                findNamed(item.contentData[i], name, out)
        }
        if (item.header)
            findNamed(item.header, name, out)
        if (item.footer)
            findNamed(item.footer, name, out)
        return out
    }

    function problems() {
        if (!ready)
            return ["SendSheet active-first checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 120
        running: true
        onTriggered: {
            const out = []
            if (!sheet.visible && !sheet.opened)
                out.push("SendSheet is not open")
            const lists = []
            findNamed(sheet, "packList", lists)
            if (typeof Overlay !== "undefined" && Overlay.overlay)
                findNamed(Overlay.overlay, "packList", lists)
            const list = lists.length > 0 ? lists[0] : null
            if (!list) {
                out.push("packList missing")
                collectedProblems = out
                ready = true
                stop()
                return
            }
            const active = packManager.activeId
            let activeIndex = -1
            for (let i = 0; i < list.count; ++i) {
                const row = list.itemAtIndex(i)
                if (row && row.packId === active) {
                    activeIndex = i
                    break
                }
            }
            if (activeIndex < 0)
                out.push("active pack row not found for " + active)
            else if (activeIndex !== 0)
                out.push("active pack " + active + " should be first row, was index " + activeIndex)

            if (!(list.contentHeight > list.height + 1)) {
                out.push("expected packList to overflow for more-below hint")
            } else {
                const hints = []
                findNamed(sheet, "moreBelowHint", hints)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "moreBelowHint", hints)
                if (hints.length === 0 || !hints[0].visible)
                    out.push("moreBelowHint missing or not visible when list overflows")
                else if (String(hints[0].text).indexOf("More below") < 0)
                    out.push("moreBelowHint text wrong: " + JSON.stringify(hints[0].text))
                const fades = []
                findNamed(sheet, "packListFade", fades)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "packListFade", fades)
                if (fades.length === 0 || !fades[0].visible)
                    out.push("packListFade missing or not visible when more is below")
            }
            collectedProblems = out
            ready = true
            stop()
        }
    }

    SendSheet {
        id: sheet
        parent: frame
        width: Math.min(420, frame.width * 0.94)
        anchors.centerIn: parent
        aiController: controller
        packs: packManager
        uploads: uploadManager
    }

    Component.onCompleted: sheet.openSheet()
}
