import QtQuick
import QtQuick.Controls
import "../../../qml"

// After Send closes the sheet, opening Send again with "New and changed" must still show every
// pack row and keep the list scrollable (contentHeight must cover all rows).
Item {
    id: frame
    width: 360
    height: 640

    property bool ready: false
    property var collectedProblems: []
    property var liveSheet: null
    property int phase: 0

    function startProcessing() {}
    QtObject {
        id: sendingFilesPopup
        function openWithState(state) {}
    }

    ActionsMenu {
        id: actionsMenu
    }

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

    function packListRoot(sheet) {
        const lists = []
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "packList", lists)
        if (sheet)
            findNamed(sheet, "packList", lists)
        return lists.length > 0 ? lists[0] : null
    }

    function packRowsFromList(sheet) {
        const list = packListRoot(sheet)
        if (!list)
            return []
        const packs = []
        for (let i = 0; i < list.count; ++i) {
            const row = list.itemAtIndex(i)
            if (row && row.objectName === "packRow")
                packs.push(row)
        }
        return packs
    }

    function assertRowsScrollable(sheet, out, tag) {
        const list = packListRoot(sheet)
        if (!list) {
            out.push(tag + ": packList missing")
            return
        }
        if (list.count < 3)
            out.push(tag + ": expected >= 3 pack rows in model, got " + list.count)
        if (!(list.height > 1))
            out.push(tag + ": packList height collapsed to " + Math.round(list.height))
        // With 5 tall Material rows the list must overflow and allow scrolling.
        if (!(list.contentHeight > list.height + 1))
            out.push(tag + ": packList should overflow so it can scroll"
                     + " (contentHeight=" + Math.round(list.contentHeight)
                     + " height=" + Math.round(list.height) + ")")
        // Last row must be reachable by scrolling (missing row / stuck contentHeight fails here).
        if (typeof list.positionViewAtIndex === "function")
            list.positionViewAtIndex(list.count - 1, ListView.Contain)
        if (typeof list.forceLayout === "function")
            list.forceLayout()
        const last = list.itemAtIndex(list.count - 1)
        if (!last || last.objectName !== "packRow")
            out.push(tag + ": last pack row (index " + (list.count - 1)
                     + ") not reachable after scroll")
        list.positionViewAtBeginning()
    }

    function problems() {
        if (!ready)
            return ["SendSheet reopen checks not finished"]
        return collectedProblems
    }

    Timer {
        id: phaseTimer
        interval: 100
        repeat: true
        onTriggered: {
            const out = collectedProblems
            if (phase === 0) {
                actionsMenu.openSendSheet()
                liveSheet = actionsMenu.activeSendSheet
                if (!liveSheet) {
                    out.push("first open: SendSheet missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
            } else if (phase === 1) {
                assertRowsScrollable(liveSheet, out, "first-open")
                // Collapse the height-following list the way refresh() does (model = null), then
                // restore rows — contentHeight must not stay stuck below the real row bottoms.
                const list = packListRoot(liveSheet)
                if (!list) {
                    out.push("packList missing before model reset")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                list.model = null
            } else if (phase === 2) {
                // Restore model while the frame is still collapsed (contentHeight was 0).
                const list = packListRoot(liveSheet)
                if (list)
                    list.model = liveSheet.packRows
            } else if (phase === 3) {
                liveSheet.refresh()
            } else if (phase === 4) {
                assertRowsScrollable(liveSheet, out, "after-refresh")
                const list = packListRoot(liveSheet)
                if (!list || typeof list.remeasureHeight !== "function")
                    out.push("after-refresh: packList.remeasureHeight missing")
                const frames = []
                findNamed(liveSheet, "packListFrame", frames)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "packListFrame", frames)
                if (frames.length === 0
                        || frames[0].measuredHeight === undefined
                        || frames[0].measuredHeight < 2)
                    out.push("after-refresh: packListFrame.measuredHeight not set")
                const sendButtons = []
                findNamed(liveSheet, "sendButton", sendButtons)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "sendButton", sendButtons)
                if (sendButtons.length === 0) {
                    out.push("sendButton missing before send-close")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                sendButtons[0].clicked()
            } else if (phase === 5) {
                if (actionsMenu.activeSendSheet !== null
                        && actionsMenu.activeSendSheet.visible)
                    return
                liveSheet = null
                actionsMenu.openSendSheet()
                liveSheet = actionsMenu.activeSendSheet
                if (!liveSheet) {
                    out.push("reopen: SendSheet missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                if (liveSheet.mode !== "newChanged")
                    out.push("reopen: mode is " + liveSheet.mode + " expected newChanged")
            } else if (phase === 6) {
                assertRowsScrollable(liveSheet, out, "reopen-after-send")
                collectedProblems = out
                ready = true
                stop()
                return
            }
            collectedProblems = out
            phase += 1
        }
    }

    Component.onCompleted: phaseTimer.start()
}
