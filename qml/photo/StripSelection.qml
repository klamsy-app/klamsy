import QtQuick

// The photos ticked in the thumbnail strip, keyed by file path. Ticks follow the strip's model:
// a photo that leaves the strip, by any route, loses its tick, so count always matches the ticks
// the strip shows. With no photos left, selection ends.
QtObject {
    id: selection

    // The strip's ListModel; each row has the role named by pathRole
    property var model: null
    property string pathRole: "originalImage"

    property bool active: false
    property var ticked: ({}) // path -> true
    readonly property int count: Object.keys(ticked).length

    function isTicked(path) {
        return !!ticked[String(path)]
    }

    function start(path) {
        active = true
        const next = {}
        next[String(path)] = true
        ticked = next
    }

    function toggle(path) {
        const key = String(path)
        const next = Object.assign({}, ticked)
        if (next[key])
            delete next[key]
        else
            next[key] = true
        ticked = next
    }

    function selectAll() {
        const next = {}
        for (const path of stripPaths())
            next[path] = true
        ticked = next
    }

    function end() {
        active = false
        ticked = ({})
    }

    function stripPaths() {
        const paths = []
        if (!model)
            return paths
        for (let row = 0; row < model.count; row++)
            paths.push(String(model.get(row)[pathRole]))
        return paths
    }

    // Drops ticks whose photo is no longer in the strip
    function forgetMissing() {
        if (!active)
            return
        if (!model || model.count === 0) {
            end()
            return
        }
        const present = {}
        for (const path of stripPaths())
            present[path] = true
        const next = {}
        let dropped = false
        for (const path of Object.keys(ticked)) {
            if (present[path])
                next[path] = true
            else
                dropped = true
        }
        if (dropped)
            ticked = next
    }

    property Connections modelWatcher: Connections {
        target: selection.model
        ignoreUnknownSignals: true
        function onCountChanged() { selection.forgetMissing() }
    }
}
