import QtQuick
import QtQuick.Controls
import "../../../qml"

// "What is it?": a typed name that no class has can become one; a name a class has cannot.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string created: ""
    property int chosen: -1

    AnnotationEditorDialog {
        id: editor
        parent: frame
        names: ({ 1: "cat", 2: "traffic light" })
        allowNewClass: true
        onCreateRequested: (name) => frame.created = name
        onGuessChosen: (classId) => frame.chosen = classId
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const children = item.children || []
        for (let i = 0; i < children.length; ++i) {
            const found = findNamed(children[i], name)
            if (found)
                return found
        }
        return null
    }

    function problems() {
        if (!ready)
            return ["class-create checks not finished"]
        return collectedProblems
    }

    function check(out) {
        const search = findNamed(editor.contentItem, "annotationEditorSearch")
        const create = findNamed(editor.contentItem, "annotationEditorCreate")
        if (!search || !create) {
            out.push("class-create: search field or create button missing")
            return
        }
        if (!search.visible)
            out.push("class-create: no search field with few classes")
        if (create.visible)
            out.push("class-create: create offered before anything is typed")
        search.text = "  Traffic   LIGHT "
        if (create.visible)
            out.push("class-create: create offered for a name a class has")
        search.text = " fork   lift "
        if (!create.visible)
            out.push("class-create: create not offered for a new name")
        create.clicked()
        if (frame.created !== "fork lift")
            out.push("class-create: asked to create '" + frame.created + "'")
        editor.allowNewClass = false
        if (create.visible)
            out.push("class-create: create offered where classes cannot be added")

        // Held sideways: one button turns the sheet upright, where the name can be typed
        editor.allowNewClass = true
        search.text = ""
        editor.openRotation = 90
        if (search.visible || !create.visible)
            out.push("class-create: turned sheet does not offer a new class")
        create.clicked()
        if (editor.openRotation !== 0 || !search.visible || create.visible)
            out.push("class-create: sheet did not turn upright for typing")
        search.text = "crane"
        create.clicked()
        if (frame.created !== "crane")
            out.push("class-create: asked to create '" + frame.created + "' after turning")

        const guess = findNamed(editor.contentItem, "annotationEditorGuess")
        if (!guess || guess.visible) {
            out.push("class-guess: offered before the model saw anything")
            return
        }
        editor.guessedClassId = 2
        editor.guessText = "Looks like: traffic light, 78%"
        if (!guess.visible)
            out.push("class-guess: not offered")
        if (frame.chosen !== -1)
            out.push("class-guess: chosen without a tap")
        guess.clicked()
        if (frame.chosen !== 2)
            out.push("class-guess: tap chose " + frame.chosen)
    }

    Timer {
        interval: 80
        running: true
        onTriggered: {
            editor.open()
            checkTimer.start()
        }
    }

    Timer {
        id: checkTimer
        interval: 280
        onTriggered: {
            const out = []
            check(out)
            frame.collectedProblems = out
            frame.ready = true
        }
    }
}
