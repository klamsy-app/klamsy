import QtQuick
import "../../../qml/photo/annotationEdit.js" as AnnotationEdit

// Edit-session protocol for annotated boxes: existing boxes stay in the list while
// edited; every non-delete exit commits geometry/class; a new unconfirmed box may
// be discarded; explicit delete removes one object. Mirrors Main.qml's helpers
// against an in-memory "DB" (last persisted list).
Item {
    id: frame
    width: 412
    height: 915
    property bool ready: false
    property var collectedProblems: []

    property var annotations: []
    property int editingAnnotationIndex: -1
    property var selectedPrediction: null
    property bool classChosen: false
    property var dbRow: []
    property int dbWriteCount: 0
    property int deletePredictionCount: 0

    function problems() {
        if (!ready)
            return ["AnnotationEdit checks not finished"]
        return collectedProblems
    }

    function persist() {
        dbRow = AnnotationEdit.cloneAnnotations(annotations)
        dbWriteCount += 1
    }

    function beginExistingEdit(index) {
        editingAnnotationIndex = index
        selectedPrediction = {
            x: annotations[index].x,
            y: annotations[index].y,
            width: annotations[index].width,
            height: annotations[index].height,
            confidence: annotations[index].confidence,
            class: annotations[index].class
        }
        classChosen = true
        // Keep-in-place: annotations and DB stay at 2 objects while editing.
    }

    function beginNewBox(prediction) {
        editingAnnotationIndex = -1
        selectedPrediction = prediction
        classChosen = false
    }

    function moveSelected(dx, dy) {
        selectedPrediction = {
            x: selectedPrediction.x + dx,
            y: selectedPrediction.y + dy,
            width: selectedPrediction.width,
            height: selectedPrediction.height,
            confidence: selectedPrediction.confidence,
            class: selectedPrediction.class
        }
    }

    function endSelectionEdit() {
        const previous = (editingAnnotationIndex >= 0
                          && editingAnnotationIndex < annotations.length)
                         ? annotations[editingAnnotationIndex] : null
        const result = AnnotationEdit.applyExit(annotations, selectedPrediction,
                                                editingAnnotationIndex, classChosen)
        annotations = result.annotations
        if (result.persist
                && (!previous || !AnnotationEdit.predictionUnchanged(previous, selectedPrediction)))
            persist()
        editingAnnotationIndex = -1
        selectedPrediction = null
        classChosen = false
        return result.action
    }

    function commitSelection() {
        if (!classChosen)
            return "need-class"
        const previous = (editingAnnotationIndex >= 0
                          && editingAnnotationIndex < annotations.length)
                         ? annotations[editingAnnotationIndex] : null
        annotations = AnnotationEdit.commitInto(annotations, selectedPrediction,
                                                editingAnnotationIndex)
        if (!previous || !AnnotationEdit.predictionUnchanged(previous, selectedPrediction))
            persist()
        editingAnnotationIndex = -1
        selectedPrediction = null
        classChosen = false
        return "commit"
    }

    function explicitDelete() {
        const result = AnnotationEdit.applyDelete(annotations, editingAnnotationIndex)
        annotations = result.annotations
        if (annotations.length > 0)
            persist()
        else
            deletePredictionCount += 1
        editingAnnotationIndex = -1
        selectedPrediction = null
        classChosen = false
    }

    function seedTwoBoxes() {
        annotations = [
            { x: 40, y: 50, width: 20, height: 20, confidence: 1, class: "0" },
            { x: 120, y: 80, width: 30, height: 25, confidence: 0.9, class: "1" }
        ]
        persist()
        dbWriteCount = 0
    }

    function expectTwo(label, movedX) {
        const out = []
        if (annotations.length !== 2)
            out.push(label + ": annotations length=" + annotations.length)
        if (dbRow.length !== 2)
            out.push(label + ": DB objects=" + dbRow.length)
        if (movedX !== undefined) {
            if (Number(annotations[0].x) !== Number(movedX))
                out.push(label + ": box0.x=" + annotations[0].x + " expected " + movedX)
            if (Number(dbRow[0].x) !== Number(movedX))
                out.push(label + ": DB box0.x=" + dbRow[0].x + " expected " + movedX)
        }
        if (String(annotations[1].class) !== "1")
            out.push(label + ": box1 class lost")
        return out
    }

    function runExitPath(name, exitFn) {
        seedTwoBoxes()
        beginExistingEdit(0)
        moveSelected(15, 0)
        if (annotations.length !== 2)
            return [name + ": removed from annotations on edit start"]
        if (dbRow.length !== 2)
            return [name + ": DB changed on edit start"]
        exitFn()
        return expectTwo(name, 55)
    }

    Component.onCompleted: {
        const out = []

        // Pure helpers
        const seeded = [
            { x: 1, y: 2, width: 3, height: 4, confidence: 1, class: "0" },
            { x: 5, y: 6, width: 7, height: 8, confidence: 1, class: "2" }
        ]
        const moved = { x: 10, y: 2, width: 3, height: 4, confidence: 1, class: "0" }
        const afterCommit = AnnotationEdit.commitInto(seeded, moved, 0)
        if (afterCommit.length !== 2 || afterCommit[0].x !== 10)
            out.push("commitInto replace failed")
        const afterPush = AnnotationEdit.commitInto(seeded, moved, -1)
        if (afterPush.length !== 3)
            out.push("commitInto append failed")
        // Another class, another place: the box keeps the id it got when first saved
        const named = AnnotationEdit.commitInto([], seeded[0], -1)
        const changed = AnnotationEdit.commitInto(named,
                { x: 9, y: 2, width: 3, height: 4, confidence: 1, class: "5" }, 0)
        if (!named[0].boxId || changed[0].boxId !== named[0].boxId)
            out.push("a changed box lost its id")
        const afterDelete = AnnotationEdit.deleteAt(seeded, 0)
        if (afterDelete.length !== 1 || String(afterDelete[0].class) !== "2")
            out.push("deleteAt failed")
        if (AnnotationEdit.exitAction(0, true) !== "commit")
            out.push("existing box should commit on exit")
        if (AnnotationEdit.exitAction(-1, false) !== "discard")
            out.push("new unconfirmed box should discard on exit")
        if (AnnotationEdit.exitAction(-1, true) !== "commit")
            out.push("new class-chosen box should commit on exit")

        const exits = [
            ["back", function() { endSelectionEdit() }],
            ["tap-outside-dialog-cancel", function() { endSelectionEdit() }],
            ["switch-photo", function() { endSelectionEdit() }],
            ["go-camera", function() { endSelectionEdit() }],
            ["start-new-rectangle", function() {
                endSelectionEdit()
                beginNewBox({ x: 1, y: 1, width: 10, height: 10, confidence: 1, class: "0" })
                // Starting a new drawing leaves the prior commit in place.
                selectedPrediction = null
                editingAnnotationIndex = -1
                classChosen = false
            }],
            ["dialog-cancel", function() { endSelectionEdit() }],
            ["rotation-change", function() { endSelectionEdit() }],
            ["checkmark", function() { commitSelection() }]
        ]
        for (let i = 0; i < exits.length; ++i) {
            const errs = runExitPath(exits[i][0], exits[i][1])
            for (let j = 0; j < errs.length; ++j)
                out.push(errs[j])
        }

        // Unchanged existing edit: no DB write
        seedTwoBoxes()
        beginExistingEdit(0)
        const writesBefore = dbWriteCount
        endSelectionEdit()
        if (dbWriteCount !== writesBefore)
            out.push("unchanged commit wrote DB (history churn)")
        if (annotations.length !== 2)
            out.push("unchanged commit lost a box")

        // Explicit delete → 1 box in memory and DB
        seedTwoBoxes()
        beginExistingEdit(0)
        moveSelected(5, 0)
        explicitDelete()
        if (annotations.length !== 1)
            out.push("explicit delete annotations=" + annotations.length)
        if (dbRow.length !== 1)
            out.push("explicit delete DB=" + dbRow.length)
        if (String(annotations[0].class) !== "1")
            out.push("explicit delete removed the wrong box")

        // New unconfirmed box + back → not saved; existing two intact
        seedTwoBoxes()
        beginNewBox({ x: 200, y: 200, width: 12, height: 12, confidence: 1, class: "0" })
        const writes = dbWriteCount
        const action = endSelectionEdit()
        if (action !== "discard")
            out.push("new box back action=" + action)
        if (dbWriteCount !== writes)
            out.push("new unconfirmed box wrote DB")
        if (annotations.length !== 2 || dbRow.length !== 2)
            out.push("new unconfirmed back damaged existing boxes")

        // beginEdit keep-in-place: simulating PredictionRectangle must not shrink the list
        seedTwoBoxes()
        const before = annotations.length
        beginExistingEdit(0)
        if (annotations.length !== before)
            out.push("beginEdit spliced annotations")
        if (dbRow.length !== 2)
            out.push("beginEdit wrote a shorter DB row")

        // Existing box without a chosen class: ✓ asks for a class; choosing updates in place.
        seedTwoBoxes()
        beginExistingEdit(0)
        classChosen = false
        selectedPrediction = {
            x: annotations[0].x, y: annotations[0].y,
            width: annotations[0].width, height: annotations[0].height,
            confidence: annotations[0].confidence, class: "0"
        }
        if (commitSelection() !== "need-class")
            out.push("✓ without class should ask What is it?")
        if (annotations.length !== 2)
            out.push("✓ without class must not drop the existing box")
        selectedPrediction = {
            x: annotations[0].x, y: annotations[0].y,
            width: annotations[0].width, height: annotations[0].height,
            confidence: annotations[0].confidence, class: "3"
        }
        classChosen = true
        if (commitSelection() !== "commit")
            out.push("choosing a class should commit in place")
        if (annotations.length !== 2 || String(annotations[0].class) !== "3")
            out.push("class update in place failed")
        if (String(annotations[1].class) !== "1")
            out.push("class update disturbed the other box")

        collectedProblems = out
        ready = true
    }
}
