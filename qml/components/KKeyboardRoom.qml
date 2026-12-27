import "../.."
import ".."
import QtQuick

// Room for the on-screen keyboard in a window that does not shrink for it, and the field with the
// cursor scrolled into that room
QtObject {
    id: room

    property Item host // fills the window
    property Flickable flick // what holds the fields
    property var bars: null // the insets of the system bars

    // Where the on-screen keyboard is, in the window's coordinates; empty while it is hidden
    property rect keyboardArea: Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle
                                                       : Qt.rect(0, 0, 0, 0)
    readonly property real cover: !host || keyboardArea.height <= 0 || keyboardArea.y <= 0
                                  ? 0 : Math.max(0, host.height - keyboardArea.y)
    // The system bars, with the keyboard standing on the lower one
    readonly property var insets: ({
        top: bars ? bars.top : 0,
        left: bars ? bars.left : 0,
        right: bars ? bars.right : 0,
        bottom: Math.max(bars ? bars.bottom : 0, cover)
    })

    readonly property int settleMs: 50 // for the layout to follow the keyboard

    function holds(item) {
        for (let parent = item; parent; parent = parent.parent) {
            if (parent === flick.contentItem)
                return true
        }
        return false
    }

    function reveal() {
        if (cover <= 0 || !flick)
            return
        const item = flick.Window.activeFocusItem
        if (!item || item.cursorRectangle === undefined || !holds(item))
            return
        // Of a tall field the line with the cursor is what matters
        const part = item.height > 2 * Theme.tapTarget ? item.cursorRectangle
                                                       : Qt.rect(0, 0, item.width, item.height)
        const box = item.mapToItem(flick.contentItem, part)
        let y = Math.max(flick.contentY, box.y + box.height + Theme.space2 - flick.height)
        y = Math.min(y, box.y - Theme.space2)
        flick.contentY = Math.max(0, Math.min(y, flick.contentHeight - flick.height))
    }

    onCoverChanged: settle.restart()

    property Timer settle: Timer {
        interval: room.settleMs
        onTriggered: room.reveal()
    }
    property Connections focusWatch: Connections {
        target: room.flick ? room.flick.Window.window : null
        function onActiveFocusItemChanged() { room.settle.restart() }
    }
    property Connections sizeWatch: Connections {
        target: room.flick
        function onHeightChanged() { if (room.cover > 0) room.settle.restart() }
    }
}
