import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"
import "../../../qml/components/RotatedAnchor.js" as RotatedAnchor

// A confirm sheet with a two-line body and a button footer, opened turned (90, 180, 270)
// and turned while open (0 → 90). A turned panel shorter than its reading limit must
// fit everything: the body needs no scrolling and the footer ends inside the panel.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    // Each case: rotation to open at, then rotation to turn to while open (-1 = stay).
    readonly property var cases: [
        { open: 90, turn: -1 },
        { open: 180, turn: -1 },
        { open: 270, turn: -1 },
        { open: 0, turn: 90 },
        { open: 0, turn: 270 }
    ]
    readonly property real tolerance: 1

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: opener
        objectName: "turnedSheetOpener"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.space2
        width: Theme.tapTarget
        height: Theme.tapTarget
    }

    KSheet {
        id: sheet
        objectName: "turnedFitSheet"
        parent: frame
        title: "Clear current annotations?"
        anchorMode: "corner"

        Text {
            Layout.fillWidth: true
            text: "Removes every box on this photo. The photo stays."
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                Layout.fillWidth: true
                variant: "outline"
                text: "Cancel"
            }
            KButton {
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: "Clear"
            }
        }
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children || []
        for (let i = 0; i < kids.length; ++i) {
            const hit = findNamed(kids[i], name)
            if (hit)
                return hit
        }
        return null
    }

    function buttons(item) {
        let found = []
        for (let i = 0; i < item.children.length; ++i) {
            const child = item.children[i]
            if (child.text !== undefined && child.clicked !== undefined)
                found.push(child)
            else
                found = found.concat(buttons(child))
        }
        return found
    }

    function check(label, out) {
        const panel = findNamed(sheet.contentItem, "kSheetRotatedPanel")
        const flick = findNamed(sheet.contentItem, "kSheetBodyFlick")
        const footer = findNamed(sheet.contentItem, "kSheetFooter")
        if (!panel || !flick || !footer) {
            out.push(label + ": sheet parts not found")
            return
        }
        const rot = sheet.openRotation
        const reading = RotatedAnchor.readingSize(frame.width, frame.height, rot,
                                                  sheet.preferredPanelWidth,
                                                  (typeof systemBarsInsets !== "undefined")
                                                      ? systemBarsInsets : null,
                                                  sheet.panelPad)
        if (panel.height >= reading.maxHeight - tolerance)
            return // at the reading limit the body may scroll
        if (flick.contentHeight > flick.height + tolerance)
            out.push(label + ": body " + flick.contentHeight.toFixed(1)
                     + " px in a " + flick.height.toFixed(1) + " px area of a "
                     + panel.height.toFixed(1) + " px panel")
        for (const button of buttons(footer)) {
            if (button.height < Theme.tapTarget - tolerance)
                out.push(label + ": button " + button.text + " is " + button.height.toFixed(1)
                         + " px high")
        }
        const footerBottom = footer.mapToItem(panel, 0, footer.height).y
        if (footerBottom + Theme.space5 > panel.height + tolerance)
            out.push(label + ": footer ends at " + footerBottom.toFixed(1)
                     + " in a " + panel.height.toFixed(1) + " px panel")
    }

    function problems() {
        if (!ready)
            return ["TurnedSheetFit checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 200 // longer than the sheet's close transition
        running: true
        repeat: true
        property int caseIndex: 0
        property int phase: 0
        property var out: []

        onTriggered: {
            if (frame.ready)
                return
            if (caseIndex >= frame.cases.length) {
                deviceOrientation.rotation = 0
                frame.collectedProblems = out
                frame.ready = true
                running = false
                return
            }
            const c = frame.cases[caseIndex]
            const label = "open " + c.open + (c.turn >= 0 ? " turn " + c.turn : "")
            if (phase === 0) {
                if (sheet.opened)
                    sheet.close()
                deviceOrientation.rotation = c.open
                phase = 1
                return
            }
            if (phase === 1) {
                sheet.openFrom(opener)
                phase = c.turn >= 0 ? 2 : 3
                return
            }
            if (phase === 2) {
                deviceOrientation.rotation = c.turn
                phase = 3
                return
            }
            if (phase === 3) {
                phase = 4 // one more tick for deferred relayouts
                return
            }
            if (!sheet.opened)
                out.push(label + ": sheet not open")
            else if (sheet.openRotation === 0)
                out.push(label + ": sheet not turned")
            else
                frame.check(label, out)
            sheet.close()
            phase = 0
            ++caseIndex
        }
    }
}
