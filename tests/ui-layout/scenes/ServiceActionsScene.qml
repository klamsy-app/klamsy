import QtQuick
import QtQuick.Controls
import "../../../qml"

// Upright ⋮ menu: tapping the real Service item, then Back, must leave the menu open on the
// expected panel. The tap also closes the Qt Menu, which a direct enterPanel() call skips,
// and the rotated overlay is a different code path. Turning the phone with a submenu open
// keeps the panel and the ⋮ anchor, and turning back shows the upright menu again.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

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
        openSettingsUi: false
    }

    function problems() {
        if (!ready)
            return ["ServiceMenuTap checks not finished"]
        return collectedProblems
    }

    function tap(name) {
        for (let i = 0; i < actionsMenu.count; ++i) {
            const item = actionsMenu.itemAt(i)
            if (item && item.objectName === name) {
                item.triggered()
                return
            }
        }
        collectedProblems.push("no menu item " + name)
    }

    function expectPanel(panel, step) {
        if (!actionsMenu.opened || actionsMenu.panel !== panel)
            collectedProblems.push(step + ": expected an open menu on " + panel
                                   + ", opened=" + actionsMenu.opened
                                   + " panel=" + actionsMenu.panel)
    }

    Timer {
        property int step: 0
        interval: 600
        running: true
        repeat: true
        onTriggered: {
            step += 1
            if (step === 1) {
                actionsMenu.forceOpenFrom(moreButton)
            } else if (step === 2) {
                expectPanel("root", "open")
                tap("serviceMenu")
            } else if (step === 3) {
                expectPanel("service", "tap Service")
                tap("menuBackItem")
            } else if (step === 4) {
                expectPanel("root", "tap Back")
                tap("serviceMenu")
            } else if (step === 5) {
                expectPanel("service", "tap Service again")
                deviceOrientation.rotation = 90
            } else if (step === 6) {
                if (!actionsMenu.overlayOpen || actionsMenu.panel !== "service"
                        || actionsMenu.anchorButton !== moreButton)
                    collectedProblems.push("turned: overlay=" + actionsMenu.overlayOpen
                                           + " panel=" + actionsMenu.panel
                                           + " anchored=" + (actionsMenu.anchorButton === moreButton))
                deviceOrientation.rotation = 0
            } else {
                expectPanel("root", "turned back")
                stop()
                actionsMenu.dismiss()
                ready = true
            }
        }
    }
}
