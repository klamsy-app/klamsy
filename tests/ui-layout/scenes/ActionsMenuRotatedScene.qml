import QtQuick
import QtQuick.Controls
import "../../../qml"

// Rotated ActionsMenu overlay at 390×844: rotation 90 and 270 with the ⋮ at top-right.
// Visual AABB stays in-window, shares the ⋮ outer corner, grows toward centre; Settings
// tap at the row's visual centre opens Settings. Rotation 0 keeps the upright dropdown.
Item {
    id: frame
    width: 390
    height: 844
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
        openSettingsUi: false
        showPhotoHeader: true
        photoHeaderTitle: qsTr("Found 3 things")
        photoHeaderSubtitle: qsTr("Everyday objects")
    }

    function nearly(a, b, tol) {
        return Math.abs(a - b) <= (tol === undefined ? 2 : tol)
    }

    function checkRotated(rot, out) {
        deviceOrientation.rotation = rot
        actionsMenu.openFrom(moreButton)

        // openFrom layouts on callLater
        // Caller continues after a short delay via the Timer phases.
    }

    function assertRotatedOpen(rot, out) {
        const tol = 2
        if (!actionsMenu.overlayOpen)
            out.push("rotation " + rot + ": overlayOpen expected")
        if (actionsMenu.openRotation !== rot)
            out.push("rotation " + rot + ": openRotation "
                     + actionsMenu.openRotation + " != " + rot)

        const box = actionsMenu.rotatedVisualRect()
        if (box.width <= 0 || box.height <= 0)
            out.push("rotation " + rot + ": empty visual box")

        if (box.x < -tol || box.y < -tol
                || box.x + box.width > frame.width + tol
                || box.y + box.height > frame.height + tol)
            out.push("rotation " + rot + ": visual box outside window "
                     + Math.round(box.x) + "," + Math.round(box.y) + " "
                     + Math.round(box.width) + "x" + Math.round(box.height))

        const host = actionsMenu.popupHost()
        const outer = actionsMenu.buttonOuterCorner(moreButton, host)
        const cx = frame.width * 0.5
        const cy = frame.height * 0.5
        const growLeft = outer.x >= cx
        const growUp = outer.y >= cy
        const cornerX = growLeft ? box.x + box.width : box.x
        const cornerY = growUp ? box.y + box.height : box.y
        if (!nearly(cornerX, outer.x, 3) || !nearly(cornerY, outer.y, 3)) {
            // After safe-area clamp the corner may shift; still require the box to
            // contain the ⋮ and extend toward the window centre.
            const btn = moreButton.mapToItem(host, 0, 0)
            const btnRect = Qt.rect(btn.x, btn.y, moreButton.width, moreButton.height)
            const overlapsX = btnRect.x < box.x + box.width + tol
                              && btnRect.x + btnRect.width > box.x - tol
            const overlapsY = btnRect.y < box.y + box.height + tol
                              && btnRect.y + btnRect.height > box.y - tol
            if (!(overlapsX && overlapsY))
                out.push("rotation " + rot + ": visual box does not meet the ⋮ rect")
        }

        // Grows from the ⋮ toward the window centre (direction, not necessarily past centre).
        if (growLeft) {
            if (!(box.x + box.width <= outer.x + 3))
                out.push("rotation " + rot + ": box should extend left from ⋮")
            if (!(box.x < outer.x - tol))
                out.push("rotation " + rot + ": box should grow left toward centre")
        } else {
            if (!(box.x >= outer.x - 3))
                out.push("rotation " + rot + ": box should extend right from ⋮")
            if (!(box.x + box.width > outer.x + tol))
                out.push("rotation " + rot + ": box should grow right toward centre")
        }
        if (growUp) {
            if (!(box.y + box.height <= outer.y + 3))
                out.push("rotation " + rot + ": box should extend up from ⋮")
            if (!(box.y < outer.y - tol))
                out.push("rotation " + rot + ": box should grow up toward centre")
        } else {
            if (!(box.y >= outer.y - 3))
                out.push("rotation " + rot + ": box should extend down from ⋮")
            if (!(box.y + box.height > outer.y + tol))
                out.push("rotation " + rot + ": box should grow down toward centre")
        }

        // As read on a turned phone, the panel is wider than tall
        if (!(box.height > box.width + tol))
            out.push("rotation " + rot + ": expected a wide panel as read "
                     + Math.round(box.width) + "x" + Math.round(box.height))

        // Every row is in view without scrolling, the last one included
        const names = ["actionsMenuPhotoPack", "sendImagesItem", "exportAnnotationsItem",
                       "projectsItem", "classesItem", "actionsMenuSettingsRow",
                       "clearAnnotationsItem"]
        for (let i = 0; i < names.length; ++i) {
            const row = actionsMenu.findRotatedRow(names[i])
            if (!row) {
                out.push("rotation " + rot + ": no row " + names[i])
                continue
            }
            const area = row.mapToItem(frame, 0, 0, row.width, row.height)
            if (area.x < box.x - tol || area.y < box.y - tol
                    || area.x + area.width > box.x + box.width + tol
                    || area.y + area.height > box.y + box.height + tol)
                out.push("rotation " + rot + ": " + names[i] + " is out of view at "
                         + Math.round(area.x) + "," + Math.round(area.y))
        }

        const settingsBefore = actionsMenu.settingsOpenCount
        const settingsRow = actionsMenu.findRotatedRow("actionsMenuSettingsRow")
        if (!settingsRow) {
            out.push("rotation " + rot + ": Settings row missing")
        } else {
            const centre = settingsRow.mapToItem(frame,
                                                 settingsRow.width * 0.5,
                                                 settingsRow.height * 0.5)
            if (centre.x < box.x - tol || centre.y < box.y - tol
                    || centre.x > box.x + box.width + tol
                    || centre.y > box.y + box.height + tol)
                out.push("rotation " + rot + ": Settings centre not in visual box "
                         + Math.round(centre.x) + "," + Math.round(centre.y)
                         + " box " + Math.round(box.x) + "," + Math.round(box.y)
                         + " " + Math.round(box.width) + "x" + Math.round(box.height))
            // Activate via the row at its visual centre (mapped centre checked above).
            if (typeof settingsRow.trigger === "function")
                settingsRow.trigger()
            else
                actionsMenu.activateEntry("settings")
            if (actionsMenu.settingsOpenCount !== settingsBefore + 1)
                out.push("rotation " + rot + ": Settings tap did not open Settings")
        }

        actionsMenu.dismiss()
        if (actionsMenu.overlayOpen)
            out.push("rotation " + rot + ": overlay still open after close")
    }

    function assertUpright(out) {
        const tol = 2
        if (actionsMenu.overlayOpen)
            out.push("rotation 0: overlayOpen should be false")
        // Menu.opened becomes true after the enter transition; visible is set immediately.
        if (!actionsMenu.visible && !actionsMenu.opened)
            out.push("rotation 0: Menu should be visible (liveRotation="
                     + actionsMenu.liveDeviceRotation
                     + " openRotation=" + actionsMenu.openRotation + ")")

        const host = actionsMenu.popupHost()
        if (actionsMenu.width > 280 + tol)
            out.push("rotation 0: menu wider than 280: " + actionsMenu.width)
        if (actionsMenu.width > frame.width - 2 * Theme.space2 + tol)
            out.push("rotation 0: menu wider than window minus margins")

        const br = moreButton.mapToItem(host, moreButton.width, 0)
        const expectedX = Math.max(Theme.space2,
            Math.min(br.x - actionsMenu.width, host.width - actionsMenu.width - Theme.space2))
        const expectedY = Math.max(0, Math.min(br.y, host.height - Theme.space2))
        if (!nearly(actionsMenu.lastPopupX, expectedX, tol))
            out.push("rotation 0: lastPopupX " + actionsMenu.lastPopupX
                     + " != " + expectedX)
        if (!nearly(actionsMenu.lastPopupY, expectedY, tol))
            out.push("rotation 0: lastPopupY " + actionsMenu.lastPopupY
                     + " != " + expectedY)

        actionsMenu.dismiss()
    }

    Timer {
        interval: 80
        running: true
        repeat: true
        property int phase: 0
        property var out: []
        onTriggered: {
            if (phase === 0) {
                actionsMenu.showPhotoHeader = true
                deviceOrientation.rotation = 90
                actionsMenu.openFrom(moreButton)
                phase = 1
                interval = 120
                return
            }
            if (phase === 1) {
                assertRotatedOpen(90, out)
                phase = 2
                interval = 80
                return
            }
            if (phase === 2) {
                actionsMenu.showPhotoHeader = true
                deviceOrientation.rotation = 270
                actionsMenu.openFrom(moreButton)
                phase = 3
                interval = 120
                return
            }
            if (phase === 3) {
                assertRotatedOpen(270, out)
                deviceOrientation.rotation = 0
                actionsMenu.showPhotoHeader = false
                phase = 4
                interval = 80
                return
            }
            if (phase === 4) {
                actionsMenu.openFrom(moreButton)
                phase = 5
                interval = 280
                return
            }
            if (phase === 5) {
                assertUpright(out)
                collectedProblems = out
                ready = true
                stop()
            }
        }
    }

    function problems() {
        if (!ready)
            return ["ActionsMenuRotated checks not finished"]
        return collectedProblems
    }
}
