import QtQuick
import QtQuick.Controls
import "../../../qml"

// Every "?" help button sits within 24 px of its label's right edge (not far-right aligned).
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []
    readonly property real maxGap: 24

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

    function absX(item) {
        let x = 0
        for (let p = item; p && p !== frame; p = p.parent)
            x += p.x
        return x
    }

    function assertHelpNearLabel(out, labelName, buttonName, tag) {
        const labels = []
        const buttons = []
        findNamed(sheet, labelName, labels)
        findNamed(sheet, buttonName, buttons)
        if (typeof Overlay !== "undefined" && Overlay.overlay) {
            findNamed(Overlay.overlay, labelName, labels)
            findNamed(Overlay.overlay, buttonName, buttons)
        }
        if (labels.length === 0) {
            out.push(tag + ": " + labelName + " missing")
            return
        }
        if (buttons.length === 0) {
            out.push(tag + ": " + buttonName + " missing")
            return
        }
        const lab = labels[0]
        const btn = buttons[0]
        // Use painted/text width, not the RowLayout fillWidth allocation.
        const textWidth = (lab.contentWidth !== undefined && lab.contentWidth > 0)
                ? lab.contentWidth : lab.width
        const labelRight = absX(lab) + textWidth
        const btnX = absX(btn)
        const gap = btnX - labelRight
        if (gap < -1 || gap > maxGap)
            out.push(tag + ": ? gap from label text right is " + Math.round(gap)
                     + " px (expected 0.." + maxGap + "; labelW=" + Math.round(lab.width)
                     + " contentW=" + Math.round(textWidth) + ")")
    }

    function problems() {
        if (!ready)
            return ["SendSheet help placement checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 140
        running: true
        onTriggered: {
            const out = []
            if (!sheet.visible && !sheet.opened)
                out.push("SendSheet is not open")
            assertHelpNearLabel(out, "whatToSendLabel", "whatToSendHelpButton", "what")
            assertHelpNearLabel(out, "whereToSendLabel", "whereToSendHelpButton", "where")

            const lists = []
            findNamed(sheet, "packList", lists)
            if (typeof Overlay !== "undefined" && Overlay.overlay)
                findNamed(Overlay.overlay, "packList", lists)
            const list = lists.length > 0 ? lists[0] : null
            let rowChecked = 0
            if (list) {
                for (let i = 0; i < list.count; ++i) {
                    const row = list.itemAtIndex(i)
                    if (!row)
                        continue
                    const names = []
                    const helps = []
                    findNamed(row, "packNameLabel", names)
                    findNamed(row, "packRowHelpButton", helps)
                    if (names.length === 0 || helps.length === 0)
                        continue
                    const lab = names[0]
                    const textWidth = (lab.contentWidth !== undefined && lab.contentWidth > 0)
                            ? lab.contentWidth : lab.width
                    const labelRight = absX(lab) + textWidth
                    const btnX = absX(helps[0])
                    const gap = btnX - labelRight
                    if (gap < -1 || gap > maxGap)
                        out.push("pack row " + row.packId + ": ? gap from label text right is "
                                 + Math.round(gap) + " px (expected 0.." + maxGap
                                 + "; labelW=" + Math.round(lab.width)
                                 + " contentW=" + Math.round(textWidth) + ")")
                    else
                        rowChecked += 1
                }
            }
            if (rowChecked < 1)
                out.push("no pack row help placement checked")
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
