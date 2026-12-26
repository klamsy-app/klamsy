import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"
import "../../../qml/components"
import "../../../qml/sheets"

// Sheets with buttons below a scrolling body, on a small phone held on its side: the body keeps
// room for a row and a half, or for all of it when it is shorter than that.
Item {
    id: frame
    property bool ready: false
    property var collectedProblems: []
    readonly property int leastBody: 3 * Theme.tapTarget / 2

    function problems() {
        return ready ? collectedProblems : ["TurnedSheetsScene not finished"]
    }

    function buttons(item) {
        let found = []
        for (let i = 0; item && i < item.children.length; ++i) {
            const child = item.children[i]
            if (child.visible && child.text !== undefined && child.clicked !== undefined)
                found.push(child)
            else
                found = found.concat(buttons(child))
        }
        return found
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children
        for (let i = 0; kids && i < kids.length; ++i) {
            const found = findNamed(kids[i], name)
            if (found)
                return found
        }
        return null
    }

    // Stands for the dialogs of the window: a long body over two buttons, one above the other
    KSheet {
        id: plain
        title: "A sheet with a long title"
        Repeater {
            model: 12
            KListRow {
                Layout.fillWidth: true
                text: "Row " + index
            }
        }
        footer: [
            KButton { Layout.fillWidth: true; text: "First" },
            KButton { Layout.fillWidth: true; text: "Second" }
        ]
    }
    AboutSheet { id: about }
    LicensesSheet { id: licences }
    ProjectsSheet { id: projects }
    ProjectModelSheet { id: projectModel }

    readonly property var steps: [
        { name: "plain", sheet: plain, show: () => plain.open() },
        { name: "about", sheet: about, show: () => about.open() },
        { name: "licences", sheet: licences, show: () => licences.open() },
        { name: "projects", sheet: projects, show: () => projects.show() },
        { name: "new project", sheet: projects, show: () => { projects.show(); projects.startNew() } },
        { name: "add to project", sheet: projectModel,
          show: () => projectModel.ask("coco", "Everyday objects (COCO)") }
    ]
    property int step: 0
    property int turn: 0
    readonly property var turns: [90, 180, 270, 0]
    property bool shown: false

    // Longer than a sheet takes to open: the turned panel is measured again once it is open
    Timer {
        interval: 600
        running: !frame.ready
        repeat: true
        onTriggered: {
            const now = frame.steps[frame.step]
            if (!frame.shown) {
                now.sheet.parent = frame
                now.show()
                frame.shown = true
                return
            }
            const body = frame.findNamed(now.sheet.contentItem, "kSheetBodyFlick")
            const foot = frame.findNamed(now.sheet.contentItem, "kSheetFooter")
            const least = Math.min(body ? body.contentHeight : 0, frame.leastBody)
            if (!body || body.height + 1 < least)
                frame.collectedProblems.push(now.name + ": body " + Math.round(body ? body.height : 0)
                                             + " px of " + Math.round(body ? body.contentHeight : 0)
                                             + ", footer " + Math.round(foot ? foot.height : 0))
            for (const button of frame.buttons(foot)) {
                if (button.height + 1 < Theme.tapTarget)
                    frame.collectedProblems.push(now.name + " at " + deviceOrientation.rotation + ": button "
                                                 + button.text + " is " + Math.round(button.height) + " px high")
            }
            now.sheet.close()
            frame.shown = false
            if (frame.step + 1 < frame.steps.length) {
                frame.step += 1
            } else if (frame.turn + 1 < frame.turns.length) {
                frame.step = 0
                frame.turn += 1
                deviceOrientation.rotation = frame.turns[frame.turn]
            } else {
                frame.ready = true
            }
        }
    }

    Component.onCompleted: {
        systemBarsInsets.top = 24
        systemBarsInsets.bottom = 48
        deviceOrientation.rotation = 90
    }
}
