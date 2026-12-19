import QtQuick
import QtQuick.Controls
import "../../../qml"

// Size/quality defaults come from the source pack; changing them in the sheet does not
// rewrite pack Settings. Destination combo lists destinations only.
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
            return ["SendSheet size/quality checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 160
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
            if (!list || list.count < 1) {
                out.push("packList missing")
                collectedProblems = out
                ready = true
                stop()
                return
            }

            // Find the robo row (defaultPhotoSize 2048 / quality 90 in mocks).
            let roboRow = null
            let cocoRow = null
            for (let i = 0; i < list.count; ++i) {
                const row = list.itemAtIndex(i)
                if (!row)
                    continue
                if (row.packId === "robo")
                    roboRow = row
                if (row.packId === "coco")
                    cocoRow = row
            }
            if (!roboRow) {
                out.push("robo pack row missing")
            } else {
                if (sheet.photoSizeForPack("robo") !== "2048")
                    out.push("robo default photoSize expected 2048, got "
                             + JSON.stringify(sheet.photoSizeForPack("robo")))
                if (sheet.imageQualityForPack("robo") !== 90)
                    out.push("robo default imageQuality expected 90, got "
                             + sheet.imageQualityForPack("robo"))
                const sizes = []
                findNamed(roboRow, "packPhotoSizeCombo", sizes)
                if (sizes.length === 0)
                    out.push("packPhotoSizeCombo missing on robo row")
                else if (sizes[0].currentIndex !== 1) // original=0, 2048=1, 1024=2
                    out.push("robo packPhotoSizeCombo index=" + sizes[0].currentIndex
                             + " expected 1 (2048)")

                // Destination entries are labels only (no size / settings-from).
                const combos = []
                findNamed(roboRow, "packDestinationCombo", combos)
                if (combos.length === 0) {
                    out.push("packDestinationCombo missing on robo row")
                } else {
                    const model = combos[0].model || []
                    if (model.length < 1)
                        out.push("robo destination model empty")
                    for (let c = 0; c < model.length; ++c) {
                        const shortText = String(model[c].shortText || "")
                        if (shortText.indexOf("settings from") >= 0)
                            out.push("destination shortText still has settings from: " + shortText)
                        if (shortText.indexOf("1024") >= 0 || shortText.indexOf("2048") >= 0
                                || shortText.indexOf("original") >= 0)
                            out.push("destination shortText includes size: " + shortText)
                    }
                }

                const writesBefore = uploadManager.photoSizeWriteCount
                const packSizeBefore = uploadManager.photoSizeForPack("robo")
                sheet.setPackPhotoSize("robo", "1024")
                if (sheet.photoSizeForPack("robo") !== "1024")
                    out.push("sheet photoSize did not update to 1024")
                if (uploadManager.photoSizeForPack("robo") !== packSizeBefore)
                    out.push("changing sheet size rewrote pack Settings photoSize")
                if (uploadManager.photoSizeWriteCount !== writesBefore)
                    out.push("changing sheet size called setPhotoSize on uploadManager")
            }

            if (cocoRow) {
                if (sheet.photoSizeForPack("coco") !== "1024")
                    out.push("coco default photoSize expected 1024, got "
                             + JSON.stringify(sheet.photoSizeForPack("coco")))
                if (sheet.imageQualityForPack("coco") !== 85)
                    out.push("coco default imageQuality expected 85, got "
                             + sheet.imageQualityForPack("coco"))
            } else {
                out.push("coco pack row missing")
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
