import QtQuick
import QtQuick.Controls
import "../../../qml"

// A very long project name is cut short, and the pencil beside it stays on screen
Item {
    id: frame
    property bool ready: false
    property var collectedProblems: []

    function problems() {
        return ready ? collectedProblems : ["ProjectsLongNameScene not finished"]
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

    ProjectsSheet {
        id: sheet
        parent: frame
    }

    Timer {
        interval: 600
        running: sheet.opened
        onTriggered: {
            const pencil = findNamed(sheet.contentItem, "projectsEdit")
            if (!pencil) {
                frame.collectedProblems = ["no pencil"]
            } else {
                const right = pencil.mapToItem(frame, pencil.width, 0).x
                if (right > frame.width + 1)
                    frame.collectedProblems = ["the pencil ends at " + Math.round(right)
                                               + " of " + frame.width]
            }
            frame.ready = true
        }
    }

    Component.onCompleted: {
        sheet.show()
        sheet.projects = [{ projectId: 7, name: "A project with a name far longer than any screen is wide, "
                                              + "with more words after that", description: "", classes: 123 }]
    }
}
