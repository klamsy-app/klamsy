import QtQuick
import QtQuick.Controls
import "../../../qml"

// Inside a project Send names the destination also with no model, and says which photos the
// destination does not take
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []
    property var rows: []
    property int phase: 0

    function problems() {
        return ready ? collectedProblems : ["project Send checks not finished"]
    }

    function find(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = [].concat(Array.from(item.children || []), Array.from(item.contentData || []),
                               item.contentItem ? [item.contentItem] : [])
        for (const child of kids) {
            const found = find(child, name)
            if (found)
                return found
        }
        return null
    }

    function row(packId, photoCount, owner) {
        return { packId: packId, packName: packId, photoCount: photoCount, destinationId: "gcp",
                 destinationLabel: "Cloud", setUp: true, checked: owner !== "",
                 defaultOwnerPackId: owner, defaultPhotoSize: "original",
                 defaultImageQuality: 100, destinationChoices: [] }
    }

    Timer {
        interval: 100
        repeat: true
        running: true
        onTriggered: {
            const out = frame.collectedProblems
            const name = frame.find(sheet.contentItem, "sendDestinationName")
            const note = frame.find(sheet.contentItem, "sendRefusedNote")
            const reason = frame.find(sheet.footer, "sendDisabledReasonLabel")
                    || frame.find(sheet.contentItem, "sendDisabledReasonLabel")
            if (frame.phase === 0) {
                if (!name || String(name.text).replace(/^To:\s*/, "") === "")
                    out.push("no destination name with no model installed")
                if (!note || !note.visible || String(note.text).indexOf("4") < 0)
                    out.push("no word on the 4 photos the destination does not take")
                frame.rows = [frame.row("coco", 4, "")]
                sheet.refresh()
                frame.phase = 1
                return
            }
            if (!reason || String(reason.text).indexOf("built-in model") < 0)
                out.push("Send disabled without saying why: "
                         + JSON.stringify(reason ? String(reason.text) : null))
            if (note && note.visible)
                out.push("the same is said twice when nothing can be sent")
            stop()
            frame.ready = true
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

    Component.onCompleted: {
        dataController.currentProject = 5
        packManager.activeId = ""
        frame.rows = [frame.row("builtin", 6, "builtin"), frame.row("coco", 4, "")]
        controller.packRowsHook = mode => frame.rows
        sheet.openSheet()
    }
}
