import QtQuick
import QtQuick.Controls
import "../../../qml"

// The upright ⋮ menu keeps its anchor while the phone is turned and comes back upright.
// The service actions live on the Diagnostics screen of Settings: tapping one closes
// Settings and runs it through the menu. Leaving Settings this way, for an action or for
// About, keeps what was changed there.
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
            const closing = step === 5 ? "settingsAction-clearCache"
                                       : step === 7 ? "settingsSection-about" : ""
            if (closing && openedRow(closing) && waited < 20) {
                waited += 1
                return
            }
            waited = 0
            step += 1
            if (step === 1) {
                actionsMenu.forceOpenFrom(moreButton)
            } else if (step === 2) {
                if (!actionsMenu.opened)
                    collectedProblems.push("menu did not open")
                deviceOrientation.rotation = 90
            } else if (step === 3) {
                if (!actionsMenu.overlayOpen || actionsMenu.anchorButton !== moreButton)
                    collectedProblems.push("turned: overlay=" + actionsMenu.overlayOpen
                                           + " anchored=" + (actionsMenu.anchorButton === moreButton))
                deviceOrientation.rotation = 0
            } else if (step === 4) {
                if (!actionsMenu.opened)
                    collectedProblems.push("turned back: menu not upright")
                actionsMenu.dismiss()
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
                if (openedRow("settingsSection-about"))
                    collectedProblems.push("Settings stayed open over About")
                if (SettingsManager.saves !== savesBefore + 2)
                    collectedProblems.push("About did not save the settings")
                stop()
                ready = true
            }
        }
    }
}
