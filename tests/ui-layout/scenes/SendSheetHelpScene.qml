import QtQuick
import QtQuick.Controls
import "../../../qml"

// "?" help buttons open a PlainText explanation dialog for what/where/pack-row choices.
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

    function findHelpDialog() {
        const found = []
        findNamed(sheet, "sendHelpDialog", found)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendHelpDialog", found)
        return found.length > 0 ? found[0] : null
    }

    function assertHelpOpens(out, buttonName, expectedSnippet) {
        const buttons = []
        findNamed(sheet, buttonName, buttons)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, buttonName, buttons)
        if (buttons.length === 0) {
            out.push(buttonName + " missing")
            return
        }
        buttons[0].clicked()
        const dlg = findHelpDialog()
        if (!dlg || !dlg.visible) {
            out.push(buttonName + " did not open sendHelpDialog")
            return
        }
        const bodies = []
        findNamed(dlg, "sendHelpBody", bodies)
        if (bodies.length === 0) {
            out.push(buttonName + ": sendHelpBody missing")
            return
        }
        if (bodies[0].textFormat !== Text.PlainText)
            out.push(buttonName + ": help body textFormat is not PlainText")
        if (String(bodies[0].text).indexOf(expectedSnippet) < 0)
            out.push(buttonName + ": help text missing " + JSON.stringify(expectedSnippet))
        if (typeof dlg.close === "function")
            dlg.close()
    }

    function problems() {
        if (!ready)
            return ["SendSheet help checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 120
        running: true
        onTriggered: {
            const out = []
            if (!sheet.visible && !sheet.opened)
                out.push("SendSheet is not open")
            assertHelpOpens(out, "whatToSendHelpButton", "New and changed")
            assertHelpOpens(out, "whereToSendHelpButton", "None")
            const lists = []
            findNamed(sheet, "packList", lists)
            if (typeof Overlay !== "undefined" && Overlay.overlay)
                findNamed(Overlay.overlay, "packList", lists)
            const list = lists.length > 0 ? lists[0] : null
            if (!list || list.count < 1) {
                out.push("no pack rows for packRowHelpButton")
            } else {
                const row = list.itemAtIndex(0)
                const rowHelps = []
                findNamed(row, "packRowHelpButton", rowHelps)
                if (rowHelps.length === 0) {
                    out.push("packRowHelpButton missing on first pack row")
                } else {
                    rowHelps[0].clicked()
                    const dlg = findHelpDialog()
                    if (!dlg || !dlg.visible)
                        out.push("packRowHelpButton did not open sendHelpDialog")
                    else {
                        const bodies = []
                        findNamed(dlg, "sendHelpBody", bodies)
                        if (bodies.length === 0 || bodies[0].textFormat !== Text.PlainText)
                            out.push("pack row help body missing or not PlainText")
                        else if (String(bodies[0].text).indexOf("this send only") < 0)
                            out.push("pack row help missing 'this send only'")
                        else if (String(bodies[0].text).indexOf("settings from") >= 0)
                            out.push("pack row help still mentions 'settings from'")
                        if (typeof dlg.close === "function")
                            dlg.close()
                    }
                }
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
