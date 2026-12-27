import QtQuick
import QtQuick.Controls
import "../../../qml"

// Annotate bottom chrome: Camera / Open a photo / Photo info / Delete.
Item {
    id: frame
    width: 390
    height: 844

    function findNamed(root, name, out) {
        if (!root)
            return out
        if (root.objectName === name)
            out.push(root)
        const kids = root.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        if (root.contentItem)
            findNamed(root.contentItem, name, out)
        return out
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    AnnotateToolbar {
        id: toolbar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 64
        landscape: false
        onCamera: frame.stateHint = "camera"
        onOpenPhoto: frame.stateHint = "open"
        onInfo: frame.stateHint = "info"
        onActionsRequested: frame.stateHint = "actionsRequested"
    }

    property string stateHint: ""

    function problems() {
        const out = []
        const need = [
            "photoCameraButton",
            "photoOpenButton",
            "photoInfoButton",
            "photoActionsButton"
        ]
        const signals = ["camera", "open", "info", "actionsRequested"]
        const buttons = []
        for (let i = 0; i < need.length; ++i) {
            const found = []
            findNamed(frame, need[i], found)
            if (found.length === 0)
                out.push(need[i] + " missing")
            else
                buttons.push(found[0])
        }
        if (buttons.length === need.length) {
            for (let i = 1; i < buttons.length; ++i) {
                const prevX = buttons[i - 1].mapToItem(frame, 0, 0).x
                const curX = buttons[i].mapToItem(frame, 0, 0).x
                if (curX <= prevX)
                    out.push(need[i] + " should be right of " + need[i - 1]
                             + " (x " + Math.round(curX) + " vs " + Math.round(prevX) + ")")
            }
            for (let i = 0; i < buttons.length; ++i) {
                frame.stateHint = ""
                buttons[i].clicked()
                if (frame.stateHint !== signals[i])
                    out.push(need[i] + " click should emit " + signals[i]
                             + ", got \"" + frame.stateHint + "\"")
            }
        }
        return out
    }
}
