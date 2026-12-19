import QtQuick
import QtQuick.Controls
import "../../../qml"

// ActionsMenu.openFrom anchors the menu's top-right to the button's top-right and
// keeps it inside a 360×800 window. Submenu first row is the Back item.
Item {
    id: frame
    width: 360
    height: 800
    property bool ready: false
    property var collectedProblems: []

    Button {
        id: moreButton
        objectName: "anchorMoreButton"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: 8
        anchors.topMargin: 24
        width: 48
        height: 48
        text: "⋮"
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: {
            const out = []
            actionsMenu.openFrom(moreButton)

            Qt.callLater(function() {
                const host = actionsMenu.popupHost()
                if (!host)
                    out.push("popup host missing")

                const tol = 2
                if (actionsMenu.width > 280 + tol)
                    out.push("menu wider than 280: " + actionsMenu.width)
                if (actionsMenu.width > frame.width - 2 * Theme.space2 + tol)
                    out.push("menu wider than window minus margins: " + actionsMenu.width)

                // Expected top-right of menu == top-right of button (clamped into the host).
                const br = moreButton.mapToItem(host, moreButton.width, 0)
                const expectedX = Math.max(Theme.space2,
                    Math.min(br.x - actionsMenu.width, host.width - actionsMenu.width - Theme.space2))
                const topMin = 0
                const expectedY = Math.max(topMin, Math.min(br.y, host.height - Theme.space2))
                if (Math.abs(actionsMenu.lastPopupX - expectedX) > tol)
                    out.push("lastPopupX " + actionsMenu.lastPopupX + " != expected " + expectedX)
                if (Math.abs(actionsMenu.lastPopupY - expectedY) > tol)
                    out.push("lastPopupY " + actionsMenu.lastPopupY + " != expected " + expectedY)

                const menuRight = actionsMenu.lastPopupX + actionsMenu.width
                if (Math.abs(menuRight - (actionsMenu.lastPopupX + actionsMenu.width)) > tol)
                    out.push("menu width inconsistent")
                // Top-right of placed menu should match button top-right when unclamped.
                if (expectedX === br.x - actionsMenu.width
                        && Math.abs((actionsMenu.lastPopupX + actionsMenu.width) - br.x) > tol)
                    out.push("menu top-right x does not match button top-right")
                if (expectedY === br.y
                        && Math.abs(actionsMenu.lastPopupY - br.y) > tol)
                    out.push("menu top-right y does not match button top-right")

                if (actionsMenu.lastPopupX < 0 || actionsMenu.lastPopupY < 0)
                    out.push("popup origin outside window")
                if (actionsMenu.lastPopupX + actionsMenu.width > host.width + tol)
                    out.push("menu right edge past window width")

                const panelName = AppFeatures.serviceMenu ? "service" : "sync"
                const backTitle = AppFeatures.serviceMenu ? qsTr("Service")
                                                          : qsTr("Sync with server")
                actionsMenu.enterPanel(panelName)
                Qt.callLater(function() {
                    if (actionsMenu.panel !== panelName)
                        out.push("panel did not become " + panelName)
                    const first = actionsMenu.itemAt(0)
                    if (!first) {
                        out.push("submenu has no first item")
                    } else {
                        if (first.objectName !== "menuBackItem")
                            out.push("first item objectName expected menuBackItem, got "
                                     + first.objectName)
                        if (first.text !== backTitle)
                            out.push("Back row text expected '" + backTitle + "', got '"
                                     + first.text + "'")
                        const src = (first.icon && first.icon.source)
                                    ? first.icon.source.toString() : ""
                        if (src.indexOf("arrow_back") < 0)
                            out.push("Back row missing arrow_back icon")
                    }
                    collectedProblems = out
                    ready = true
                })
            })
        }
    }

    function problems() {
        if (!ready)
            return ["ActionsMenuAnchor checks not finished"]
        return collectedProblems
    }
}
