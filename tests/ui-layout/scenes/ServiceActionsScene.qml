import QtQuick
import QtQuick.Controls
import "../../../qml"

// The service actions live on the Diagnostics screen of Settings: tapping one closes Settings,
// which keeps what was changed there, and runs it. About opens over Settings
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property var settings: null
    property int clearCacheAsked: 0
    property int aboutAsked: 0
    property int savesBefore: 0

    // The About sheet is the app's: the menu calls it by this name
    function openAboutSheet() {
        aboutAsked += 1
    }

    Button {
        id: moreButton
        anchors.right: parent.right
        anchors.top: parent.top
        width: 48
        height: 48
        text: "⋮"
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
        onClearCacheRequested: frame.clearCacheAsked += 1
    }

    function problems() {
        if (!ready)
            return ["ServiceActions checks not finished"]
        return collectedProblems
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

    // The Settings dialog the menu made: found by what it holds, over the scene
    function openedRow(name) {
        const popups = Array.from(frame.Overlay.overlay.children)
        for (const popup of popups) {
            const row = popup.visible ? findNamed(popup, name) : null
            if (row)
                return row
        }
        return null
    }

    Timer {
        property int step: 0
        // Ticks spent waiting for Settings to finish closing, which takes longer on a busy machine
        property int waited: 0
        interval: 600
        running: true
        repeat: true
        onTriggered: {
            const closing = step === 5 ? "settingsAction-clearCache" : ""
            if (closing && openedRow(closing) && waited < 20) {
                waited += 1
                return
            }
            waited = 0
            step += 1
            if (step === 1 || step === 2 || step === 3) {
                // nothing to wait for before the page is opened
            } else if (step === 4) {
                savesBefore = SettingsManager.saves
                actionsMenu.openSettings("diagnostics")
            } else if (step === 5) {
                const row = openedRow("settingsAction-clearCache")
                if (row)
                    row.clicked()
                else
                    collectedProblems.push("Diagnostics has no Clear Cache row")
            } else if (step === 6) {
                if (clearCacheAsked !== 1)
                    collectedProblems.push("Clear Cache asked " + clearCacheAsked + " times")
                if (openedRow("settingsAction-clearCache"))
                    collectedProblems.push("Settings stayed open over the action")
                if (SettingsManager.saves !== savesBefore + 1)
                    collectedProblems.push("the action did not save the settings")
                actionsMenu.openSettings()
            } else if (step === 7) {
                const row = openedRow("settingsSection-about")
                if (row)
                    row.clicked()
                else
                    collectedProblems.push("Settings has no About row")
            } else {
                if (aboutAsked !== 1)
                    collectedProblems.push("About asked " + aboutAsked + " times")
                if (!openedRow("settingsSection-about"))
                    collectedProblems.push("Settings closed under About")
                stop()
                ready = true
            }
        }
    }
}
