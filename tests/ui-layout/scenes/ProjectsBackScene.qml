import QtQuick
import QtQuick.Controls
import "../../../qml"

// The new project form: a taken name is refused, and Escape goes to the list before it closes
Item {
    id: frame
    property var collectedProblems: []
    property bool ready: false
    // The test presses keyRequest on the window when keyPending is set
    property bool keyPending: false
    property int keyRequest: 0
    property int step: 0

    function problems() {
        return ready ? collectedProblems : ["ProjectsBackScene stopped at step " + step]
    }

    function press(key) {
        keyRequest = key
        keyPending = true
    }

    function expect(what, holds) {
        if (!holds)
            collectedProblems.push(what + ": opened " + sheet.opened + ", step " + sheet.step
                                   + ", message " + sheet.message)
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = [item.contentItem].concat(Array.from(item.children || []))
        for (const kid of kids) {
            const found = findNamed(kid, name)
            if (found)
                return found
        }
        return null
    }

    readonly property var steps: [
        () => sheet.startNew(),
        () => {
            findNamed(sheet.contentItem, "newProjectName").text = "  GARDEN "
            sheet.create(false)
        },
        () => expect("a taken name", sheet.opened && sheet.step === "new" && sheet.message !== ""),
        () => press(Qt.Key_Escape),
        () => expect("Escape on the form", sheet.opened && sheet.step === "list"),
        () => press(Qt.Key_Escape),
        () => {},
        () => expect("Escape on the list", !sheet.opened)
    ]

    Timer {
        interval: 300
        repeat: true
        running: !frame.ready && !frame.keyPending
        onTriggered: {
            frame.steps[frame.step]()
            frame.step += 1
            frame.ready = frame.step === frame.steps.length
        }
    }

    ProjectsSheet {
        id: sheet
    }
    Component.onCompleted: sheet.show()
}
