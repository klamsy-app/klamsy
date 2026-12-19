import QtQuick
import QtQuick.Controls
import "../../../qml"

// Pack picker drop-down at 390×844: from a top-centre chip at rotation 0 the panel
// sits below and centred on the chip; at fake rotation 90 and 270 with the chip on
// the holder's top edge the visual AABB touches the chip side and grows toward
// the centre; Edit classes at its visual centre emits editClassesRequested.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property int editClassesCount: 0

    readonly property int chipHeight: 36
    readonly property int chipWidth: 160

    Rectangle {
        id: topChip
        objectName: "testPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 24
        width: frame.chipWidth
        height: frame.chipHeight
        radius: Theme.radiusControl
        color: Theme.surface2
        Text {
            anchors.centerIn: parent
            text: "Everyday objects"
            color: Theme.ink
            font.pixelSize: Theme.fontBody
        }
    }

    // Edge chips for turned-phone cases (holder's top edge).
    Rectangle {
        id: edgeChip90
        objectName: "testPackChipEdge90"
        width: frame.chipWidth
        height: frame.chipHeight
        radius: Theme.radiusControl
        color: Theme.surface2
        rotation: -90
        visible: false
        // Visual centre on the left edge.
        x: Theme.space2 + height / 2 - width / 2
        y: (frame.height - height) / 2
        Text {
            anchors.centerIn: parent
            text: "Everyday objects"
            color: Theme.ink
            font.pixelSize: Theme.fontBody
        }
    }

    Rectangle {
        id: edgeChip270
        objectName: "testPackChipEdge270"
        width: frame.chipWidth
        height: frame.chipHeight
        radius: Theme.radiusControl
        color: Theme.surface2
        rotation: 90
        visible: false
        x: frame.width - Theme.space2 - height / 2 - width / 2
        y: (frame.height - height) / 2
        Text {
            anchors.centerIn: parent
            text: "Everyday objects"
            color: Theme.ink
            font.pixelSize: Theme.fontBody
        }
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
        onEditClassesRequested: frame.editClassesCount += 1
    }

    function nearly(a, b, tol) {
        return Math.abs(a - b) <= (tol === undefined ? 2 : tol)
    }

    function chipVisual(chip) {
        return packPicker.itemVisualRect(chip, frame)
    }

    function assertRotation0(out) {
        const tol = 2
        if (!packPicker.opened)
            out.push("rotation 0: picker should be open")
        if (packPicker.openRotation !== 0)
            out.push("rotation 0: openRotation " + packPicker.openRotation)

        const box = packPicker.visualRect()
        const chip = chipVisual(topChip)

        if (box.width <= 0 || box.height <= 0)
            out.push("rotation 0: empty visual box")
        if (box.x < -tol || box.y < -tol
                || box.x + box.width > frame.width + tol
                || box.y + box.height > frame.height + tol)
            out.push("rotation 0: panel outside window")

        if (!(box.y + tol >= chip.y + chip.height))
            out.push("rotation 0: panel top should be below chip "
                     + Math.round(box.y) + " vs chip bottom "
                     + Math.round(chip.y + chip.height))

        const chipCx = chip.x + chip.width * 0.5
        const boxCx = box.x + box.width * 0.5
        if (!nearly(boxCx, chipCx, 3))
            out.push("rotation 0: panel not centred on chip "
                     + Math.round(boxCx) + " vs " + Math.round(chipCx))

        const maxW = Math.min(360, frame.width - 2 * Theme.space2)
        if (box.width > maxW + tol)
            out.push("rotation 0: panel wider than max " + box.width)

        packPicker.close()
    }

    function assertRotated(rot, chip, out) {
        const tol = 3
        if (!packPicker.opened)
            out.push("rotation " + rot + ": picker should be open")
        if (packPicker.openRotation !== rot)
            out.push("rotation " + rot + ": openRotation "
                     + packPicker.openRotation + " != " + rot)

        const box = packPicker.visualRect()
        const chipR = chipVisual(chip)

        if (box.width <= 0 || box.height <= 0)
            out.push("rotation " + rot + ": empty visual box")
        if (box.x < -tol || box.y < -tol
                || box.x + box.width > frame.width + tol
                || box.y + box.height > frame.height + tol)
            out.push("rotation " + rot + ": panel outside window "
                     + Math.round(box.x) + "," + Math.round(box.y) + " "
                     + Math.round(box.width) + "x" + Math.round(box.height))

        // Touches/aligns with the chip's inward side; extends toward centre.
        if (rot === 90) {
            if (!nearly(box.x, chipR.x + chipR.width, tol)
                    && !(box.x >= chipR.x - tol
                         && box.x <= chipR.x + chipR.width + tol))
                out.push("rotation 90: panel should touch chip's right side "
                         + Math.round(box.x) + " vs "
                         + Math.round(chipR.x + chipR.width))
            if (!(box.x + box.width > chipR.x + chipR.width + tol))
                out.push("rotation 90: panel should grow toward centre (right)")
            const chipCy = chipR.y + chipR.height * 0.5
            const boxCy = box.y + box.height * 0.5
            if (!nearly(boxCy, chipCy, 6))
                out.push("rotation 90: panel not centred on chip along edge "
                         + Math.round(boxCy) + " vs " + Math.round(chipCy))
        } else if (rot === 270) {
            if (!nearly(box.x + box.width, chipR.x, tol)
                    && !(box.x + box.width >= chipR.x - tol
                         && box.x + box.width <= chipR.x + chipR.width + tol))
                out.push("rotation 270: panel should touch chip's left side "
                         + Math.round(box.x + box.width) + " vs "
                         + Math.round(chipR.x))
            if (!(box.x < chipR.x - tol))
                out.push("rotation 270: panel should grow toward centre (left)")
            const chipCy = chipR.y + chipR.height * 0.5
            const boxCy = box.y + box.height * 0.5
            if (!nearly(boxCy, chipCy, 6))
                out.push("rotation 270: panel not centred on chip along edge "
                         + Math.round(boxCy) + " vs " + Math.round(chipCy))
        }

        // Edit classes: tap at its visual centre.
        const before = frame.editClassesCount
        const editRow = packPicker.findRow("packPickerEditClasses")
        if (!editRow) {
            out.push("rotation " + rot + ": Edit classes row missing")
        } else {
            const centre = editRow.mapToItem(frame,
                                             editRow.width * 0.5,
                                             editRow.height * 0.5)
            if (centre.x < box.x - tol || centre.y < box.y - tol
                    || centre.x > box.x + box.width + tol
                    || centre.y > box.y + box.height + tol)
                out.push("rotation " + rot + ": Edit classes centre not in visual box "
                         + Math.round(centre.x) + "," + Math.round(centre.y))
            editRow.clicked()
            if (frame.editClassesCount !== before + 1)
                out.push("rotation " + rot
                         + ": Edit classes tap did not emit editClassesRequested")
        }

        if (packPicker.opened)
            out.push("rotation " + rot + ": picker still open after Edit classes")
    }

    Timer {
        interval: 80
        running: true
        repeat: true
        property int phase: 0
        property var out: []
        onTriggered: {
            if (phase === 0) {
                deviceOrientation.rotation = 0
                topChip.visible = true
                edgeChip90.visible = false
                edgeChip270.visible = false
                packPicker.openFrom(topChip)
                phase = 1
                interval = 200
                return
            }
            if (phase === 1) {
                assertRotation0(out)
                phase = 2
                interval = 80
                return
            }
            if (phase === 2) {
                deviceOrientation.rotation = 90
                topChip.visible = false
                edgeChip90.visible = true
                edgeChip270.visible = false
                packPicker.openFrom(edgeChip90)
                phase = 3
                interval = 200
                return
            }
            if (phase === 3) {
                assertRotated(90, edgeChip90, out)
                phase = 4
                interval = 80
                return
            }
            if (phase === 4) {
                deviceOrientation.rotation = 270
                edgeChip90.visible = false
                edgeChip270.visible = true
                packPicker.openFrom(edgeChip270)
                phase = 5
                interval = 200
                return
            }
            if (phase === 5) {
                assertRotated(270, edgeChip270, out)
                deviceOrientation.rotation = 0
                collectedProblems = out
                ready = true
                stop()
            }
        }
    }

    function problems() {
        if (!ready)
            return ["PackPickerDropDown checks not finished"]
        return collectedProblems
    }
}
