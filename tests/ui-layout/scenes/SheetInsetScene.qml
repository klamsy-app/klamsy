import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"
import "../../../qml/components"

// A sheet taller than the screen, over Android's navigation buttons: its footer stays above them
Item {
    id: frame
    property bool ready: false
    property var collectedProblems: []
    readonly property int navigationBar: 48

    function problems() {
        return ready ? collectedProblems : ["SheetInsetScene not finished"]
    }

    KSheet {
        id: sheet
        title: "Sheet"
        Repeater {
            model: 30
            KListRow {
                Layout.fillWidth: true
                text: "Row " + index
            }
        }
        footer: [
            KButton {
                id: below
                Layout.fillWidth: true
                text: "Below the list"
            }
        ]
    }

    Timer {
        interval: 600
        running: sheet.opened
        onTriggered: {
            const bottom = below.mapToItem(frame, 0, below.height).y
            const limit = frame.height - frame.navigationBar
            // A turned sheet places itself; this is about the upright one
            if (!sheet.useTurnedLayout && bottom > limit + 1)
                frame.collectedProblems = ["the footer ends at " + Math.round(bottom)
                                           + ", the navigation bar starts at " + limit]
            // Then over the keyboard, which covers the lower part of the screen
            sheet.keyboardArea = Qt.rect(0, frame.height * 0.6, frame.width, frame.height * 0.4)
            underKeyboard.start()
        }
    }

    Timer {
        id: underKeyboard
        interval: 400
        onTriggered: {
            const bottom = below.mapToItem(frame, 0, below.height).y
            if (!sheet.useTurnedLayout && bottom > frame.height * 0.6 + 1)
                frame.collectedProblems.push("the footer is under the keyboard at "
                                             + Math.round(bottom))
            frame.ready = true
        }
    }

    Component.onCompleted: {
        systemBarsInsets.bottom = frame.navigationBar
        sheet.parent = frame
        sheet.open()
    }
}
