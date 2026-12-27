import QtQuick
import "../../../qml"
import "../../../qml/sheets"

// The description shown for a class is that of the same class: by number only in a project made
// from the model, by name in any other
Item {
    id: frame
    width: 360
    height: 640
    property var collectedProblems: []

    function problems() {
        return collectedProblems
    }

    function check(classId, name, expected) {
        const said = sheet.aboutClass({ classId: classId, name: name }).description
        if (said !== expected)
            collectedProblems.push(name + " (" + classId + "): " + JSON.stringify(said))
    }

    ProjectClassesSheet {
        id: sheet
        parent: frame
    }

    Component.onCompleted: {
        packManager.classListHook = id => [{ classId: 0, display: "person",
                                             description: "A human", infoUrl: "" }]
        dataController.currentProject = 5
        sheet.packId = "robo"
        check(0, "cat", "")
        check(7, "Person", "A human")
        dataController.projectOfPackHook = (projectId, packId) => true
        check(0, "human being", "A human")
    }
}
