.pragma library

// In-memory helpers for a box edit session. An existing box stays in the annotations
// list at editingIndex while the resizable overlay is up; only an explicit delete
// removes it. A new box uses editingIndex < 0 and is pushed only when committed.

function cloneAnnotations(annotations) {
    const next = []
    for (let i = 0; i < annotations.length; ++i)
        next.push(annotations[i])
    return next
}

// A box keeps its id however it is changed, so that a copy in another project is known for it
function withId(prediction, previous) {
    if (!prediction || prediction.boxId)
        return prediction
    return Object.assign({}, prediction, { boxId: previous && previous.boxId ? previous.boxId : newBoxId() })
}

function newBoxId() {
    let id = ""
    while (id.length < 32)
        id += Math.floor(Math.random() * 16).toString(16)
    return id
}

// Replace at editingIndex, or append when editingIndex < 0.
function commitInto(annotations, prediction, editingIndex) {
    const next = cloneAnnotations(annotations)
    prediction = withId(prediction, editingIndex >= 0 ? next[editingIndex] : null)
    if (editingIndex >= 0 && editingIndex < next.length)
        next[editingIndex] = prediction
    else if (prediction)
        next.push(prediction)
    return next
}

function deleteAt(annotations, editingIndex) {
    const next = cloneAnnotations(annotations)
    if (editingIndex >= 0 && editingIndex < next.length)
        next.splice(editingIndex, 1)
    return next
}

// Leaving edit mode without an explicit delete: keep an existing box; keep a new box
// only after a class was chosen; otherwise discard the new unconfirmed drawing.
function exitAction(editingIndex, classChosen) {
    if (editingIndex >= 0)
        return "commit"
    if (classChosen)
        return "commit"
    return "discard"
}

function applyExit(annotations, prediction, editingIndex, classChosen) {
    const action = exitAction(editingIndex, classChosen)
    if (action === "discard")
        return { action: action, annotations: cloneAnnotations(annotations), persist: false }
    return {
        action: action,
        annotations: commitInto(annotations, prediction, editingIndex),
        persist: true
    }
}

function applyDelete(annotations, editingIndex) {
    return { action: "delete", annotations: deleteAt(annotations, editingIndex), persist: true }
}

function predictionUnchanged(a, b) {
    if (!a || !b)
        return false
    return String(a.class) === String(b.class)
            && Number(a.x) === Number(b.x)
            && Number(a.y) === Number(b.y)
            && Number(a.width) === Number(b.width)
            && Number(a.height) === Number(b.height)
            && Number(a.confidence) === Number(b.confidence)
}

// Same class and the same geometry within a pixel of image space (the overlay round-trips
// through screen coordinates, so exact equality is too strict).
function sameBox(a, b) {
    if (!a || !b)
        return false
    const close = function(u, v) { return Math.abs(Number(u) - Number(v)) <= 1.0 }
    return String(a.class) === String(b.class)
            && close(a.x, b.x) && close(a.y, b.y)
            && close(a.width, b.width) && close(a.height, b.height)
}
