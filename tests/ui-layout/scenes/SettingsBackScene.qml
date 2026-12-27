import QtQuick
import QtQuick.Controls
import "../../../qml"

// Back and Escape leave a section, or a dialog opened from it, before they leave Settings.
// Qt closes popups on Back only on Android, so what a popup closes is checked with Escape.
Item {
    id: frame
    property var collectedProblems: []
    property bool ready: false
    // The test presses keyRequest on the window when keyPending is set
    property bool keyPending: false
    property int keyRequest: 0
    property int step: 0

    function problems() {
        return ready ? collectedProblems : ["SettingsBackScene stopped at step " + step]
    }

    function press(key) {
        keyRequest = key
        keyPending = true
    }

    function expect(section, what) {
        if (dlg.opened && dlg.currentSection === section)
            return
        collectedProblems.push(what + ": opened " + dlg.opened + ", section " + dlg.currentSection)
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

    readonly property var steps: [
        () => { dlg.currentSection = "photos" },
        () => press(Qt.Key_Escape),
        () => { expect("list", "Escape in a section"); dlg.currentSection = "look" },
        () => press(Qt.Key_Back),
        () => { expect("list", "Back in a section"); dlg.currentSection = "models" },
        () => findNamed(dlg.contentItem, "addCloudPackButton").clicked(),
        () => press(Qt.Key_Escape),
        () => {},
        () => { expect("models", "Escape with a dialog open"); press(Qt.Key_Back) },
        () => { expect("list", "Back after the dialog closed") },
        () => press(Qt.Key_Escape),
        () => {},
        () => {
            if (dlg.opened)
                collectedProblems.push("Escape on the list left Settings open")
        }
    ]

    Timer {
        interval: 300
        repeat: true
        running: !frame.ready && !frame.keyPending
        onTriggered: {
            frame.steps[frame.step]()
            frame.step += 1
            frame.ready = frame.step === frame.steps.length
        }
    }

    SettingsPage {
        id: dlg
    }
    Component.onCompleted: dlg.open()
}
