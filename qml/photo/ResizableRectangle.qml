import "../.."
import ".."
import "../components"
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
    readonly property int boxBorderPx: 3
    readonly property int haloPx: 1
    readonly property int labelPaddingPx: 8
    readonly property int labelHeightPx: 22
    // Screen pixels to the photo's local units. The outline, knobs, label and checkmark are laid
    // out in screen pixels and scaled by this: border widths and font sizes are rounded to whole
    // units, so dividing them by the zoom loses the line and misplaces the text.
    readonly property real unscale: 1 / Math.max(0.001, mainImageScale)
    property real handleTouchSize: BoxGesture.defaultHandleTouchDp
    readonly property real handleTouchLocal: handleTouchSize / Math.max(0.001, mainImageScale)
    readonly property real minBoxLocal: Math.max(
        handleTouchLocal, BoxGesture.defaultMinBoxPx / Math.max(0.001, mainImageScale))
    readonly property color classColor: Theme.detectionColor(predictionClass)
    readonly property bool classDashed: Theme.detectionDashed(predictionClass)
    readonly property string className: {
        const id = String(predictionClass)
        // names are the project's; a pack label is found by the model's number
        const mapped = names ? names[id] : undefined
        if (mapped !== undefined && mapped !== null && mapped !== "")
            return mapped
        const fromPack = pack && pack.labels && pack.labels[id] ? pack.labels[id].name : ""
        // A new box waiting for its class has no number to show
        return fromPack || (classChosen ? "#" + id : "")
    }
    readonly property string classLabelText: {
        if (!showConfidence || className === "")
            return className
        return className + " (100%)"
    }

    signal resizableRectangleCompleted(var predictionData)
    signal confirmed() // the checkmark was tapped
    signal removeRequested() // the cross was tapped
    // Too small for its buttons: the screen says how to save and delete instead
    readonly property bool buttonsHidden: !confirmButton.visible
    signal classLabelTapped() // purple label: open "What is it?"
    // Press+release that stayed within the platform tap slop (nested cycle / no geometry write).
    // imageX/imageY are the finger point in the parent Image's local coordinates.
    signal boxTapped(real imageX, real imageY)

    opacity: 1.0
    color: "transparent"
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

    // Outline, laid out in screen pixels like the parts below
    Rectangle {
        scale: selComp.unscale
        transformOrigin: Item.TopLeft
        width: selComp.width / selComp.unscale
        height: selComp.height / selComp.unscale
        color: "transparent"
        border.color: selComp.classColor
        border.width: selComp.boxBorderPx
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
        scale: selComp.unscale
        transformOrigin: Item.BottomLeft
        width: editClassLabelText.implicitWidth + 2 * selComp.labelPaddingPx
        height: selComp.labelHeightPx
        color: selComp.classColor
        radius: Theme.radiusSmall
        border.width: selComp.haloPx
        border.color: Theme.detectionHalo
        // Above the move/resize gesture surface so a tap opens "What is it?".
        z: 10

        Text {
            id: editClassLabelText
            anchors.centerIn: parent
            text: selComp.classLabelText
            color: Theme.detectionLabelInk
            font.pixelSize: Theme.fontCaption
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
            // Scaled around its centre, which x and y keep on the box edge
            scale: selComp.unscale
            width: selComp.rulersSize
            height: width
            radius: width / 2
            color: Theme.background
            border.color: selComp.classColor
            border.width: selComp.boxBorderPx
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
        // Side in the photo's local units, as the box sees it
        readonly property real size: width * scale
        scale: selComp.unscale
        transformOrigin: Item.TopRight
        width: selComp.rulersSize * 1.2
        height: width
        radius: width / 2
        color: Theme.primary
        border.color: Theme.bracket
        border.width: selComp.haloPx
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: size * 0.75
        anchors.topMargin: size * 0.75
        // Only where it leaves the centre of the box free: a finger there moves the box or
        // taps it, and on a small box the checkmark would sit under that finger
        readonly property real centreClearance: size / 4
        readonly property real farEdge: anchors.topMargin + size // from the box's top and right
        visible: selComp.width > size * 3 && selComp.height > size * 3
                 && (selComp.width / 2 - farEdge > centreClearance
                     || selComp.height / 2 - farEdge > centreClearance)
        z: 10

        MarkIcon {
            anchors.fill: parent
            color: Theme.inkOnPrimary
        }
        MouseArea {
            anchors.fill: parent
            onClicked: selComp.confirmed()
        }
    }

    // Deletes the box. Diagonally across from the checkmark, so that one is not hit for the other
    Rectangle {
        id: removeButton
        objectName: "editRemoveButton"
        readonly property real size: confirmButton.size
        scale: selComp.unscale
        transformOrigin: Item.BottomLeft
        width: confirmButton.width
        height: width
        radius: width / 2
        // Filled, so it reads on a dark photo and in both themes; the light rim parts it from a red box
        color: Theme.danger
        border.color: Theme.inkOnDanger
        border.width: selComp.haloPx
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: size * 0.75
        anchors.bottomMargin: size * 0.75
        // Only with room between it and the checkmark, at least one button wide
        visible: confirmButton.visible
                 && (selComp.width > size * 4.5 || selComp.height > size * 4.5)
        z: 10

        MarkIcon {
            anchors.fill: parent
            mark: "cross"
            color: Theme.inkOnDanger
        }
        MouseArea {
            anchors.fill: parent
            onClicked: selComp.removeRequested()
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
