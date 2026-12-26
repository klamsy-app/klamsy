import QtQuick
import QtQuick.Controls
import "../../../qml"

// Section labels "Which photos?" / "Where to send it" and per-pack "<name> · N photos".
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
            return ["SendSheet labels checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 120
        running: true
        onTriggered: {
            const out = []
            if (!sheet.visible && !sheet.opened)
                out.push("SendSheet is not open")
            const what = []
            const where = []
            findNamed(sheet, "whatToSendLabel", what)
            findNamed(sheet, "whereToSendLabel", where)
            if (typeof Overlay !== "undefined" && Overlay.overlay) {
                findNamed(Overlay.overlay, "whatToSendLabel", what)
                findNamed(Overlay.overlay, "whereToSendLabel", where)
            }
            if (what.length === 0 || String(what[0].text).indexOf("Which photos?") < 0)
                out.push("whatToSendLabel missing or wrong text")
            if (where.length === 0 || String(where[0].text).indexOf("Where to send it") < 0)
                out.push("whereToSendLabel missing or wrong text")

            const lists = []
            findNamed(sheet, "packList", lists)
            if (typeof Overlay !== "undefined" && Overlay.overlay)
                findNamed(Overlay.overlay, "packList", lists)
            const list = lists.length > 0 ? lists[0] : null
            let named = 0
            if (list) {
                for (let i = 0; i < list.count; ++i) {
                    const row = list.itemAtIndex(i)
                    if (!row)
                        continue
                    const names = []
                    findNamed(row, "packNameLabel", names)
                    if (names.length === 0)
                        continue
                    const t = String(names[0].text)
                    if (t.indexOf("→ destination") >= 0 || t.indexOf("-> destination") >= 0)
                        out.push("packNameLabel still uses '→ destination' on " + row.packId)
                    else if (t.indexOf(" · ") < 0 || t.indexOf("photos") < 0)
                        out.push("packNameLabel missing '<name> · N photos' on " + row.packId
                                 + " (text=" + JSON.stringify(t) + ")")
                    else
                        named += 1
                }
            }
            if (named < 3)
                out.push("expected ≥3 pack rows labeled as source packs, got " + named)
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
