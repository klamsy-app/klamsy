import QtQuick
import QtQuick.Controls
import "../../../qml"

// A result message with a long unbroken file name stays inside its panel, and the panel
// is only as tall as its title, message and button.
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []

    readonly property string longName: "app_backup_20261216_212449_with_a_long_unbroken_tail.db"
    // Space a short message may leave between the text and the OK button.
    readonly property int maxGapAboveButton: 3 * Theme.space4
    readonly property int tolerance: 2

    Component.onCompleted: {
        if (typeof systemBarsInsets !== "undefined" && systemBarsInsets) {
            systemBarsInsets.top = 24
            systemBarsInsets.bottom = 48
            systemBarsInsets.left = 0
            systemBarsInsets.right = 0
        }
        popup.open()
        settle.start()
    }

    PopupMessage {
        id: popup
        parent: frame
        popupDialogTitle: qsTr("Success")
        popupDialogText: qsTr("Backup saved as %1").arg(frame.longName)
    }

    function find(item, test) {
        if (!item)
            return null
        if (test(item))
            return item
        const kids = item.children || []
        for (let i = 0; i < kids.length; ++i) {
            const hit = find(kids[i], test)
            if (hit)
                return hit
        }
        return null
    }

    function sceneRect(item) {
        const p = item.mapToItem(frame, 0, 0)
        return Qt.rect(p.x, p.y, item.width, item.height)
    }

    function check() {
        const out = []
        const root = popup.contentItem
        const panel = find(root, it => it.objectName === "popupMessagePanel")
        const message = find(root, it => it.text !== undefined
                                       && String(it.text).indexOf(frame.longName) >= 0)
        const ok = find(root, it => it.objectName === "popupMessageOk")
        if (!panel || !message || !ok) {
            out.push("popup parts missing: panel " + !!panel + ", message " + !!message
                     + ", OK " + !!ok)
            return out
        }
        const p = sceneRect(panel)
        if (message.contentWidth > message.width + tolerance)
            out.push("message runs past its box: text " + Math.round(message.contentWidth)
                     + " px, box " + Math.round(message.width) + " px")
        const m = sceneRect(message)
        const textLeftUnclamped = m.x + (message.width - message.contentWidth) / 2
        if (textLeftUnclamped < p.x - tolerance
                || textLeftUnclamped + message.contentWidth > p.x + p.width + tolerance)
            out.push("message text leaves the panel: text x " + Math.round(textLeftUnclamped)
                     + " w " + Math.round(message.contentWidth) + ", panel x " + Math.round(p.x)
                     + " w " + Math.round(p.width))
        if (p.x < -tolerance || p.x + p.width > frame.width + tolerance)
            out.push("panel leaves the window: x " + Math.round(p.x) + " w " + Math.round(p.width))
        const o = sceneRect(ok)
        const textBottom = m.y + message.contentHeight
        const gap = o.y - textBottom
        if (gap > maxGapAboveButton)
            out.push("panel taller than its content: " + Math.round(gap)
                     + " px between the message and OK (at most " + maxGapAboveButton + ")")
        if (o.y + o.height > p.y + p.height + tolerance)
            out.push("OK button below the panel")
        return out
    }

    Timer {
        id: settle
        interval: 400
        onTriggered: {
            frame.collectedProblems = frame.check()
            frame.ready = true
        }
    }

    function problems() {
        return collectedProblems
    }
}
