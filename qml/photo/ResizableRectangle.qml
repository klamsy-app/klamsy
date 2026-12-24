import "../.."
import ".."
import QtQuick
import "boxGesture.js" as BoxGesture

Rectangle {
    id: selComp
    objectName: "activeEditBox"
    property real mainImageScale: 1.0
    property real mainImageWidth: 1.0
    property real mainImageHeight: 1.0
    property real mainImageX: 0
    property real scaledImageWidth: 0
    property real scaledImageHeight: 0
    property real widthScaleFactor: 1.0
    property real heightScaleFactor: 1.0
    property var currentPrediction
    // Class of the box being edited; kept across resize so a release does not reset it to 0
    property var predictionClass: "0"
    // True when editing an annotation that already had a class: resize may save without the menu
    property bool classChosen: false
    property var names: ({})
    property var pack: ({})
    property bool showConfidence: true
    // Drawn handle size (dp); touch area is handleTouchSize
    property real rulersSize: 22
    property real handleTouchSize: BoxGesture.defaultHandleTouchDp
    readonly property real handleTouchLocal: handleTouchSize / Math.max(0.001, mainImageScale)
    readonly property real minBoxLocal: Math.max(
        handleTouchLocal, BoxGesture.defaultMinBoxPx / Math.max(0.001, mainImageScale))
    readonly property color classColor: Theme.detectionColor(predictionClass)
    readonly property bool classDashed: Theme.detectionDashed(predictionClass)
    readonly property string className: {
        const id = String(predictionClass)
        const fromPack = pack && pack.labels && pack.labels[id] ? pack.labels[id].name : ""
        if (fromPack)
            return fromPack
        const mapped = names ? names[id] : undefined
        if (mapped !== undefined && mapped !== null && mapped !== "")
            return mapped
        return "#" + id
    }
    readonly property string classLabelText: {
        if (!showConfidence)
            return className
        return className + " (100%)"
    }

    signal resizableRectangleCompleted(var predictionData)
    signal confirmed() // the checkmark was tapped
    signal classLabelTapped() // purple label: open "What is it?"
    // Press+release that stayed within the platform tap slop (nested cycle / no geometry write).
    // imageX/imageY are the finger point in the parent Image's local coordinates.
    signal boxTapped(real imageX, real imageY)

    opacity: 1.0
    color: "transparent"
    border.color: classColor
    border.width: 3 / mainImageScale
    // Above photoDrawingArea / photoSelectedArea so knobs and move receive the touch.
    z: 60

    readonly property var photoBounds: BoxGesture.photoBounds(
        mainImageWidth, mainImageHeight, scaledImageWidth, scaledImageHeight)
    readonly property real gestureTapSlop: {
        const hints = Qt.styleHints
        const drag = hints && hints.startDragDistance > 0 ? hints.startDragDistance : BoxGesture.defaultTapSlopPx
        return drag / Math.max(0.001, mainImageScale)
    }

    function applyGeometry(next) {
        if (!next)
            return
        x = next.x
        y = next.y
        width = next.width
        height = next.height
    }

    // Undo an in-progress gesture back to the press geometry (tap release / cancel).
    function restorePressGeometry() {
        applyGeometry({
            x: boxGesture.pressGeomX,
            y: boxGesture.pressGeomY,
            width: boxGesture.pressGeomW,
            height: boxGesture.pressGeomH
        })
        boxGesture.pressedIn = false
        boxGesture.didMove = false
        boxGesture.leftSlop = false
        boxGesture.handle = ""
    }

    function emitGeometry() {
        currentPrediction = createPredictionStruct()
        resizableRectangleCompleted(currentPrediction)
    }

    // Class label: opens "What is it?" for this box while handles are shown.
    // Offset clears hitHandle's topLeft zone (half of handleTouchLocal above the corner)
    // so the label MouseArea does not cover the top-left knob.
    Rectangle {
        id: editClassLabel
        objectName: "editClassLabel"
        anchors.left: parent.left
        anchors.bottom: parent.top
        anchors.bottomMargin: selComp.handleTouchLocal / 2
        width: editClassLabelText.implicitWidth + 16 / mainImageScale
        height: 22 / mainImageScale
        color: selComp.classColor
        radius: Theme.radiusSmall / mainImageScale
        border.width: 1 / mainImageScale
        border.color: Theme.detectionHalo
        // Above the move/resize gesture surface so a tap opens "What is it?".
        z: 10

        Text {
            id: editClassLabelText
            anchors.centerIn: parent
            text: selComp.classLabelText
            color: Theme.detectionLabelInk
            font.pixelSize: Theme.fontCaption / mainImageScale
            font.weight: Font.Bold
        }
        MouseArea {
            anchors.fill: parent
            onClicked: {
                selComp.classLabelTapped()
            }
        }
    }

    // Visual knobs (touch is handled by the unified gesture area below).
    Repeater {
        model: [
            { hx: 0, hy: 0.5 },
            { hx: 1, hy: 0.5 },
            { hx: 0.5, hy: 0 },
            { hx: 0.5, hy: 1 },
            { hx: 0, hy: 0 },
            { hx: 1, hy: 0 },
            { hx: 0, hy: 1 },
            { hx: 1, hy: 1 }
        ]
        delegate: Rectangle {
            required property var modelData
            width: rulersSize / mainImageScale
            height: rulersSize / mainImageScale
            radius: rulersSize / mainImageScale
            color: Theme.background
            border.color: selComp.classColor
            border.width: 3 / mainImageScale
            x: modelData.hx * selComp.width - width / 2
            y: modelData.hy * selComp.height - height / 2
            z: 1
        }
    }

    // One gesture surface: knobs (48 dp), then move; geometry follows from the first move
    // (zero lag). A gesture that never left the platform tap slop (screen pixels, so it
    // scales with zoom) restores the press geometry on release and counts as a tap; once
    // the finger has left the slop the gesture commits as a drag.
    MouseArea {
        id: boxGesture
        objectName: "activeBoxGesture"
        // Explicit geometry (not anchors.margins): reliable hit testing under createObject.
        x: -selComp.handleTouchLocal / 2
        y: -selComp.handleTouchLocal / 2
        width: selComp.width + selComp.handleTouchLocal
        height: selComp.height + selComp.handleTouchLocal
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        hoverEnabled: true
        z: 5

        property string handle: ""
        property real offsetX: 0
        property real offsetY: 0
        property bool pressedIn: false
        property bool didMove: false
        // The finger went past the tap slop at some point of this gesture.
        property bool leftSlop: false
        property real pressX: 0
        property real pressY: 0
        property real pressGeomX: 0
        property real pressGeomY: 0
        property real pressGeomW: 0
        property real pressGeomH: 0

        function fingerInImage(mouse) {
            return {
                x: selComp.x + boxGesture.x + mouse.x,
                y: selComp.y + boxGesture.y + mouse.y
            }
        }

        onPressed: (mouse) => {
            const p = fingerInImage(mouse)
            pressX = p.x
            pressY = p.y
            pressGeomX = selComp.x
            pressGeomY = selComp.y
            pressGeomW = selComp.width
            pressGeomH = selComp.height
            didMove = false
            leftSlop = false
            pressedIn = true
            let hit = BoxGesture.hitHandle(selComp.x, selComp.y, selComp.width, selComp.height,
                                           p.x, p.y, selComp.handleTouchLocal)
            if (hit === "" || hit === "chrome")
                hit = "move"
            handle = hit
            const off = BoxGesture.pressOffsetForHandle(
                handle, { x: selComp.x, y: selComp.y, width: selComp.width, height: selComp.height },
                p.x, p.y)
            offsetX = off.x
            offsetY = off.y
        }

        onPositionChanged: (mouse) => {
            // Touch-synthesized moves may leave mouse.buttons unset; pressedIn is the grab flag.
            if (!pressedIn)
                return
            const p = fingerInImage(mouse)
            // Zero drag threshold: the first distinct move event already follows the finger.
            if (p.x === pressX && p.y === pressY && !didMove)
                return
            didMove = true
            if (!leftSlop && BoxGesture.pastTapSlop(pressX, pressY, p.x, p.y, selComp.gestureTapSlop))
                leftSlop = true
            const next = BoxGesture.resizeWithOffset(
                handle,
                { x: selComp.x, y: selComp.y, width: selComp.width, height: selComp.height },
                p.x, p.y, offsetX, offsetY, selComp.photoBounds, selComp.minBoxLocal)
            selComp.applyGeometry(next)
        }

        onReleased: (mouse) => {
            if (!pressedIn)
                return
            pressedIn = false
            const p = fingerInImage(mouse)
            const pastSlop = leftSlop
                             || BoxGesture.pastTapSlop(pressX, pressY, p.x, p.y, selComp.gestureTapSlop)
            handle = ""
            didMove = false
            leftSlop = false
            if (pastSlop) {
                selComp.emitGeometry()
                return
            }
            // Finger stayed in tap slop: restore exact press geometry (no DB write) and tap.
            selComp.restorePressGeometry()
            selComp.boxTapped(pressX, pressY)
        }

        onCanceled: {
            // Same restore as a tap release: a stolen grab must not leave a half-resized box.
            if (pressedIn)
                selComp.restorePressGeometry()
        }
    }

    // A tap on the checkmark ends the editing: the box is kept with the class it has
    Rectangle {
        id: confirmButton
        objectName: "editConfirmButton"
        readonly property real size: rulersSize / mainImageScale * 1.2
        width: size
        height: size
        radius: size / 2
        color: Theme.primary
        border.color: Theme.bracket
        border.width: 1 / mainImageScale
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: size * 0.75
        anchors.topMargin: size * 0.75
        // Only where it leaves the centre of the box free: a finger there moves the box or
        // taps it, and on a small box the checkmark would sit under that finger
        readonly property real centreClearance: size / 4
        visible: selComp.width > size * 3 && selComp.height > size * 3
                 && (x - selComp.width / 2 > centreClearance
                     || selComp.height / 2 - (y + height) > centreClearance)
        z: 10

        Text {
            anchors.centerIn: parent
            text: "\u2713"
            color: Theme.inkOnPrimary
            font.bold: true
            font.pixelSize: parent.size * 0.7
        }
        MouseArea {
            anchors.fill: parent
            onClicked: selComp.confirmed()
        }
    }

    function createPredictionStruct() {
        var prediction = {
            x: (selComp.x - (mainImageWidth - scaledImageWidth) / 2 + selComp.width / 2) / widthScaleFactor,
            y: (selComp.y - (mainImageHeight - scaledImageHeight) / 2 + selComp.height / 2) / heightScaleFactor,
            width: selComp.width / widthScaleFactor,
            height: selComp.height / heightScaleFactor,
            confidence: 1.0,
            class: (predictionClass !== undefined && predictionClass !== null && predictionClass !== "")
                   ? String(predictionClass) : "0"
        }
        return prediction
    }
}
