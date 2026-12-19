import QtQuick
import QtQuick.Controls
import "../../../qml"

// Disabled Send shows a PlainText reason; clearing the tick empties the selection.
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []
    property int phase: 0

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

    function sendButton() {
        const found = []
        findNamed(sheet, "sendButton", found)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendButton", found)
        return found.length > 0 ? found[0] : null
    }

    function reasonLabel() {
        const labels = []
        findNamed(sheet, "sendDisabledReasonLabel", labels)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendDisabledReasonLabel", labels)
        return labels.length > 0 ? labels[0] : null
    }

    function problems() {
        if (!ready)
            return ["SendSheet disabled-reason checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 100
        repeat: true
        running: true
        onTriggered: {
            const out = collectedProblems
            if (phase === 0) {
                if (!sheet.visible && !sheet.opened)
                    out.push("SendSheet is not open")
                const btn = sendButton()
                if (!btn)
                    out.push("sendButton missing")
                else if (!btn.enabled)
                    out.push("Send should be enabled with default ticked packs")
                const lab = reasonLabel()
                if (!lab)
                    out.push("sendDisabledReasonLabel missing")
                else if (lab.visible)
                    out.push("sendDisabledReasonLabel should be hidden while Send is enabled")
                // Untick every pack via the sheet property (covers rows not yet instantiated).
                const ids = (sheet.checkedIds || []).slice()
                for (let i = 0; i < ids.length; ++i)
                    sheet.setPackChecked(ids[i], false)
                const lists = []
                findNamed(sheet, "packList", lists)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "packList", lists)
                const list = lists.length > 0 ? lists[0] : null
                if (list) {
                    for (let i = 0; i < list.count; ++i) {
                        const row = list.itemAtIndex(i)
                        if (!row)
                            continue
                        row.checked = false
                        sheet.setPackChecked(row.packId, false)
                    }
                }
            } else if (phase === 1) {
                const btn = sendButton()
                if (!btn || btn.enabled)
                    out.push("Send should be disabled after unticking all packs")
                const lab = reasonLabel()
                if (!lab || !lab.visible)
                    out.push("sendDisabledReasonLabel should be visible when Send is disabled")
                else {
                    if (lab.textFormat !== Text.PlainText)
                        out.push("sendDisabledReasonLabel not PlainText")
                    if (String(lab.text).indexOf("Tick at least one model pack") < 0)
                        out.push("disabled reason missing tick prompt: "
                                 + JSON.stringify(String(lab.text)))
                }
                collectedProblems = out
                ready = true
                stop()
                return
            }
            collectedProblems = out
            phase += 1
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
