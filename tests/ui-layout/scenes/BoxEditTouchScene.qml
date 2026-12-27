import QtQuick
import "../../../qml"
import "../../../qml/photo/boxGesture.js" as BoxGesture
import "../../../qml/photo/lasso.js" as Lasso

// Real synthetic touch through the window (C++ QTest::touchEvent): tap activates, drag moves /
// resizes with zero threshold, nested cycle, drag on inactive draws, label opens editor flag,
// tap outside deactivates. Mirrors Main.qml z-order (draw layer 50, active overlay 60).
Item {
    id: frame
    width: 412
    height: 915
    property bool ready: false
    property var collectedProblems: []

    // Handshake for tst_uilayout: C++ delivers touch sequences listed here.
    property var touchQueue: []
    property bool touchPending: false
    property var touchRequest: null // { op, x, y } in window coords; op: press|move|release|tap|drag
    property bool touchDone: false

    property int deviceRotation: 0
    property var annotations: []
    property var selectedRectangle: null
    property int editingAnnotationIndex: -1
    property bool editorOpened: false
    property bool drawStarted: false
    property var lastDrawnBox: null
    // Same rule as Main.qml photoBoxCount: confirmed annotations only.
    readonly property int photoBoxCount: annotations ? annotations.length : 0
    // Boxes on mainImage: confirmed PredictionRectangles plus the active edit overlay
    // when it replaces an existing annotation (not a brand-new unconfirmed contour).
    readonly property int drawnBoxCount: {
        var n = 0
        for (var i = 0; i < mainImage.children.length; ++i) {
            var c = mainImage.children[i]
            if (!c || !c.visible)
                continue
            if (c.lastSelectedPrediction !== undefined)
                n++
        }
        if (selectedRectangle && selectedRectangle.visible && editingAnnotationIndex >= 0)
            n++
        return n
    }

    readonly property real tapSlop: {
        const hints = Qt.styleHints
        const drag = hints && hints.startDragDistance > 0 ? hints.startDragDistance : BoxGesture.defaultTapSlopPx
        return drag
    }
    // Past the platform tap slop so release commits as a drag (zero-lag still from first move).
    readonly property real pastSlopPx: tapSlop + 4

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: stage
        anchors.fill: parent
        anchors.topMargin: 80
        anchors.bottomMargin: 100

        Image {
            id: mainImage
            objectName: "boxEditPhoto"
            anchors.centerIn: parent
            width: frame.deviceRotation === 0 ? stage.width : stage.height
            height: frame.deviceRotation === 0 ? stage.height : stage.width
            rotation: frame.deviceRotation === 0 ? 0 : -frame.deviceRotation
            transformOrigin: Item.Center
            fillMode: Image.PreserveAspectFit
            asynchronous: false
            // 1×1 PNG; sourceSize supplies a square natural size for frame maths.
            source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
            sourceSize.width: 400
            sourceSize.height: 400

            property real widthScaleFactor: paintedWidth / Math.max(1, sourceSize.width)
            property real heightScaleFactor: paintedHeight / Math.max(1, sourceSize.height)

            function clampLocal(mx, my) {
                const rect = Lasso.paintedRect(width, height, paintedWidth, paintedHeight)
                return Lasso.clampPoint(mx, my, rect)
            }

            function pointOnPhoto(mx, my) {
                const left = (width - paintedWidth) / 2
                const top = (height - paintedHeight) / 2
                return mx >= left && mx <= left + paintedWidth
                        && my >= top && my <= top + paintedHeight
            }
        }

        // Draw / select layer — same z as production photoSelectedArea.
        MouseArea {
            id: selectedArea
            objectName: "photoSelectedArea"
            parent: mainImage
            anchors.fill: parent
            z: 50
            acceptedButtons: Qt.LeftButton
            // Inactive when an edit overlay is up (overlay is z 60); re-enabled on endEdit.
            enabled: frame.selectedRectangle === null
            property real pressX: 0
            property real pressY: 0
            property bool decided: false
            property bool drawing: false
            property int initialX: 0
            property int initialY: 0

            onPressed: (mouse) => {
                if (!mainImage.pointOnPhoto(mouse.x, mouse.y)) {
                    mouse.accepted = false
                    return
                }
                const press = mainImage.clampLocal(mouse.x, mouse.y)
                if (frame.selectedRectangle
                        && BoxGesture.pointOnActiveBox(
                            frame.selectedRectangle.x, frame.selectedRectangle.y,
                            frame.selectedRectangle.width, frame.selectedRectangle.height,
                            press.x, press.y, frame.selectedRectangle.handleTouchLocal)) {
                    mouse.accepted = false
                    return
                }
                pressX = press.x
                pressY = press.y
                decided = false
                drawing = false
            }

            onPositionChanged: (mouse) => {
                const cur = mainImage.clampLocal(mouse.x, mouse.y)
                if (!decided) {
                    if (!BoxGesture.pastTapSlop(pressX, pressY, cur.x, cur.y, frame.tapSlop))
                        return
                    decided = true
                    frame.drawStarted = true
                    frame.beginDraw(pressX, pressY)
                    drawing = true
                }
                if (drawing && frame.selectedRectangle) {
                    frame.selectedRectangle.x = Math.min(cur.x, initialX)
                    frame.selectedRectangle.y = Math.min(cur.y, initialY)
                    frame.selectedRectangle.width = Math.abs(cur.x - initialX)
                    frame.selectedRectangle.height = Math.abs(cur.y - initialY)
                }
            }

            onReleased: {
                if (!decided) {
                    frame.handleTap(pressX, pressY)
                    return
                }
                drawing = false
                decided = false
                if (frame.selectedRectangle && frame.selectedRectangle.width > 0) {
                    frame.lastDrawnBox = {
                        x: frame.selectedRectangle.x,
                        y: frame.selectedRectangle.y,
                        width: frame.selectedRectangle.width,
                        height: frame.selectedRectangle.height
                    }
                    // New unclassed box: editor would open in production.
                    if (!frame.selectedRectangle.classChosen)
                        frame.editorOpened = true
                }
            }

        }
    }

    function beginDraw(x, y) {
        if (selectedRectangle && editingAnnotationIndex >= 0)
            endEdit(false)
        if (!selectedRectangle) {
            const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/ResizableRectangle.qml"))
            selectedRectangle = component.createObject(mainImage, {
                x: x, y: y, width: 0, height: 0,
                classChosen: false, predictionClass: "0",
                names: ({ "0": "a", "1": "b" }),
                pack: ({}),
                showConfidence: false
            })
            selectedRectangle.mainImageScale = 1
            selectedRectangle.mainImageWidth = Qt.binding(function() { return mainImage.width })
            selectedRectangle.mainImageHeight = Qt.binding(function() { return mainImage.height })
            selectedRectangle.scaledImageWidth = Qt.binding(function() { return mainImage.paintedWidth })
            selectedRectangle.scaledImageHeight = Qt.binding(function() { return mainImage.paintedHeight })
            selectedRectangle.widthScaleFactor = Qt.binding(function() { return mainImage.widthScaleFactor })
            selectedRectangle.heightScaleFactor = Qt.binding(function() { return mainImage.heightScaleFactor })
            selectedRectangle.classLabelTapped.connect(function() { frame.editorOpened = true })
            wireActiveOverlay(selectedRectangle)
        }
        selectedArea.initialX = x
        selectedArea.initialY = y
        editingAnnotationIndex = -1
        selectedRectangle.classChosen = false
        selectedRectangle.x = x
        selectedRectangle.y = y
        selectedRectangle.width = 0
        selectedRectangle.height = 0
    }

    function wireActiveOverlay(overlay) {
        // Geometry stays on the overlay until commit (same as Main.qml).
        overlay.classLabelTapped.connect(function() { frame.editorOpened = true })
        overlay.boxTapped.connect(function(imageX, imageY) {
            frame.handleTap(imageX, imageY, true)
        })
    }

    function endEdit(redraw) {
        if (!selectedRectangle)
            return
        selectedRectangle.destroy()
        selectedRectangle = null
        editingAnnotationIndex = -1
        if (redraw !== false)
            redrawBoxes()
    }

    function activateIndex(index, openEditor) {
        if (index < 0 || index >= annotations.length)
            return
        endEdit(false)
        const r = BoxGesture.annotationScreenRect(
            annotations[index], mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainImage.widthScaleFactor, mainImage.heightScaleFactor)
        const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/ResizableRectangle.qml"))
        if (component.status === Component.Error) {
            console.log("ResizableRectangle error:", component.errorString())
            return
        }
        selectedRectangle = component.createObject(mainImage, {
            x: r.x, y: r.y, width: r.width, height: r.height,
            classChosen: true,
            predictionClass: String(annotations[index].class),
            names: ({ "0": "a", "1": "b" }),
            pack: ({}),
            showConfidence: false,
            mainImageScale: 1,
            mainImageWidth: mainImage.width,
            mainImageHeight: mainImage.height,
            scaledImageWidth: mainImage.paintedWidth,
            scaledImageHeight: mainImage.paintedHeight,
            widthScaleFactor: mainImage.widthScaleFactor,
            heightScaleFactor: mainImage.heightScaleFactor
        })
        if (!selectedRectangle) {
            console.log("ResizableRectangle createObject failed", component.errorString())
            return
        }
        selectedRectangle.mainImageWidth = Qt.binding(function() { return mainImage.width })
        selectedRectangle.mainImageHeight = Qt.binding(function() { return mainImage.height })
        selectedRectangle.scaledImageWidth = Qt.binding(function() { return mainImage.paintedWidth })
        selectedRectangle.scaledImageHeight = Qt.binding(function() { return mainImage.paintedHeight })
        selectedRectangle.widthScaleFactor = Qt.binding(function() { return mainImage.widthScaleFactor })
        selectedRectangle.heightScaleFactor = Qt.binding(function() { return mainImage.heightScaleFactor })
        wireActiveOverlay(selectedRectangle)
        editingAnnotationIndex = index
        if (openEditor)
            editorOpened = true
        redrawBoxes()
    }

    property real lastTapX: 0
    property real lastTapY: 0
    property bool hasLastTap: false

    function handleTap(imageX, imageY, fromActiveBox) {
        // Same label-first routing as Main.qml (label → open "What is it?").
        const labelDecision = BoxGesture.resolveAnnotateLabelTap(mainImage, imageX, imageY)
        if (labelDecision.action === "label") {
            activateIndex(labelDecision.index, labelDecision.openEditor)
            lastTapX = imageX
            lastTapY = imageY
            hasLastTap = true
            return
        }
        const active = selectedRectangle ? editingAnnotationIndex : -1
        const overlayPrediction = (selectedRectangle && active >= 0)
                                  ? selectedRectangle.createPredictionStruct() : null
        const decision = BoxGesture.resolveAnnotateTap(
            annotations, imageX, imageY,
            mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainImage.widthScaleFactor, mainImage.heightScaleFactor,
            active, overlayPrediction,
            hasLastTap, lastTapX, lastTapY, tapSlop)
        if (decision.action === "empty") {
            endEdit(true)
            hasLastTap = false
            return
        }
        if (decision.action === "keep") {
            lastTapX = imageX
            lastTapY = imageY
            hasLastTap = true
            return
        }
        activateIndex(decision.index, false)
        lastTapX = imageX
        lastTapY = imageY
        hasLastTap = true
    }

    property var boxItems: []

    function redrawBoxes() {
        for (let i = 0; i < boxItems.length; ++i) {
            if (boxItems[i])
                boxItems[i].destroy()
        }
        boxItems = []
        for (let j = 0; j < annotations.length; ++j) {
            if (selectedRectangle && j === editingAnnotationIndex)
                continue
            const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/PredictionRectangle.qml"))
            const obj = component.createObject(mainImage, {
                lastSelectedPrediction: annotations[j],
                indexInAnnotations: j,
                mainImage: mainImage,
                names: ({ "0": "a", "1": "b" }),
                pack: ({}),
                showConfidence: false,
                dimmed: selectedRectangle != null
            })
            obj.widthScaleFactor = Qt.binding(function() { return mainImage.widthScaleFactor })
            obj.heightScaleFactor = Qt.binding(function() { return mainImage.heightScaleFactor })
            obj.createResizableRectangle.connect(function(x, y, w, h, classId, idx, openEd) {
                activateIndex(idx, openEd)
            })
            boxItems.push(obj)
        }
    }

    function imageToWindow(ix, iy) {
        return mainImage.mapToItem(frame, ix, iy)
    }

    function strokeCentreWindow(index) {
        if (index < 0 || index >= annotations.length || !annotations[index])
            return { x: 0, y: 0 }
        const r = BoxGesture.annotationScreenRect(
            annotations[index], mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainImage.widthScaleFactor, mainImage.heightScaleFactor)
        if (!r)
            return { x: 0, y: 0 }
        return imageToWindow(r.x + r.width / 2, r.y + r.height / 2)
    }

    function enqueue(op) {
        touchQueue.push(op)
    }

    function nearly(a, b, tol) {
        return Math.abs(a - b) <= (tol === undefined ? 1.5 : tol)
    }

    function problems() {
        if (!ready)
            return ["BoxEditTouch checks not finished"]
        return collectedProblems
    }

    Timer {
        id: runner
        interval: 40
        running: true
        repeat: true
        property int phase: 0
        property int waitTicks: 0 // apart from phase, so waiting skips no step
        property var out: []
        property real beforeX: 0
        property real beforeY: 0
        property real beforeW: 0
        property real beforeH: 0
        property int settleTicks: 0

        onTriggered: {
            if (mainImage.status !== Image.Ready || mainImage.paintedWidth <= 0) {
                if (waitTicks > 80) {
                    out.push("image never ready")
                    collectedProblems = out
                    ready = true
                    stop()
                }
                waitTicks += 1
                return
            }

            if (touchPending)
                return

            if (touchQueue.length > 0) {
                touchRequest = touchQueue.shift()
                touchDone = false
                touchPending = true
                settleTicks = 2
                return
            }
            if (settleTicks > 0) {
                settleTicks -= 1
                return
            }

            // Scripted phases after touches drain.
            if (phase === 0) {
                // Outer + nested inner (centre-based, image pixel space).
                const sw = mainImage.sourceSize.width
                const sh = mainImage.sourceSize.height
                annotations = [
                    { x: sw * 0.5, y: sh * 0.5, width: sw * 0.5, height: sh * 0.5,
                      confidence: 1, class: "0" },
                    { x: sw * 0.5, y: sh * 0.5, width: sw * 0.22, height: sh * 0.22,
                      confidence: 1, class: "1" }
                ]
                redrawBoxes()
                phase = 1
                interval = 80
                return
            }
            if (phase === 1) {
                const c = strokeCentreWindow(1)
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 2
                return
            }
            if (phase === 2) {
                if (!selectedRectangle || editingAnnotationIndex !== 1)
                    out.push("tap inner: expected active index 1, got " + editingAnnotationIndex)
                if (photoBoxCount !== 2)
                    out.push("photoBoxCount while editing: " + photoBoxCount + " expected 2")
                if (drawnBoxCount !== 2)
                    out.push("drawnBoxCount while editing: " + drawnBoxCount + " expected 2")
                // Without the overlay the next steps would throw and be retried until the
                // test times out, which hides the problem found here
                if (!selectedRectangle) {
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                // Tap the live overlay centre (not the annotation math) so the gesture MouseArea hits.
                const c = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 3
                return
            }
            if (phase === 3) {
                if (editingAnnotationIndex !== 0)
                    out.push("second tap nested: expected outer index 0, got " + editingAnnotationIndex)
                // Finding 9: with outer active, tap the inner prediction label → select inner.
                let innerLabelCentre = null
                for (let li = 0; li < mainImage.children.length; ++li) {
                    const ch = mainImage.children[li]
                    if (!ch || ch.objectName !== "predictionClassLabel")
                        continue
                    if (ch.annotationIndex === 1) {
                        innerLabelCentre = ch.mapToItem(frame, ch.width / 2, ch.height / 2)
                        break
                    }
                }
                if (!innerLabelCentre)
                    out.push("inner predictionClassLabel missing while outer active")
                else
                    enqueue({ op: "tap", x: innerLabelCentre.x, y: innerLabelCentre.y })
                phase = 30
                return
            }
            if (phase === 30) {
                if (editingAnnotationIndex !== 1)
                    out.push("label tap from active outer: expected index 1, got "
                             + editingAnnotationIndex)
                if (!editorOpened)
                    out.push("label tap from active outer did not open editor")
                editorOpened = false
                // Fresh activation for move/resize (avoid nested same-spot cycle).
                hasLastTap = false
                activateIndex(1, false)
                phase = 4
                return
            }
            if (phase === 4) {
                if (editingAnnotationIndex !== 1 || !selectedRectangle) {
                    out.push("re-tap inner failed, index=" + editingAnnotationIndex
                             + " overlay=" + (selectedRectangle ? "yes" : "no"))
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const mid = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({
                    op: "drag",
                    x: mid.x, y: mid.y,
                    dx: frame.pastSlopPx, dy: 0
                })
                phase = 5
                return
            }
            if (phase === 5) {
                if (!selectedRectangle) {
                    out.push("move past slop: overlay missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                if (!nearly(selectedRectangle.x, beforeX + frame.pastSlopPx, 1.5))
                    out.push("move past slop: x " + selectedRectangle.x + " expected "
                             + (beforeX + frame.pastSlopPx))
                if (!nearly(selectedRectangle.y, beforeY, 1.5))
                    out.push("move past slop: y changed unexpectedly")
                // Tap the moved overlay centre — must keep index 1 selected (overlay geom).
                hasLastTap = false
                const midKeep = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "tap", x: midKeep.x, y: midKeep.y })
                phase = 50
                return
            }
            if (phase === 50) {
                if (editingAnnotationIndex !== 1 || !selectedRectangle) {
                    out.push("tap moved active box: expected index 1, got " + editingAnnotationIndex)
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                // Gesture cancel restores press geometry (same path as MouseArea.onCanceled).
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const midCancel = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "press", x: midCancel.x, y: midCancel.y })
                enqueue({ op: "move", x: midCancel.x + frame.pastSlopPx, y: midCancel.y })
                phase = 51
                return
            }
            if (phase === 51) {
                if (!selectedRectangle) {
                    out.push("cancel restore: overlay missing after move")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                if (nearly(selectedRectangle.x, beforeX, 0.5))
                    out.push("cancel restore: expected geometry to move before cancel")
                else {
                    selectedRectangle.restorePressGeometry()
                    if (!nearly(selectedRectangle.x, beforeX, 1.5)
                            || !nearly(selectedRectangle.y, beforeY, 1.5)
                            || !nearly(selectedRectangle.width, beforeW, 1.5)
                            || !nearly(selectedRectangle.height, beforeH, 1.5))
                        out.push("cancel restore: geometry "
                                 + selectedRectangle.x + "," + selectedRectangle.y
                                 + " " + selectedRectangle.width + "x" + selectedRectangle.height
                                 + " expected " + beforeX + "," + beforeY
                                 + " " + beforeW + "x" + beforeH)
                }
                // Release the window-level button left down by the cancel probe.
                const mid = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "release", x: mid.x, y: mid.y })
                phase = 52
                return
            }
            if (phase === 52) {
                if (!selectedRectangle) {
                    out.push("knob setup: overlay missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                // Knob drag: right edge centre in overlay local space.
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const knob = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width, selectedRectangle.height / 2)
                enqueue({
                    op: "drag",
                    x: knob.x, y: knob.y,
                    dx: frame.pastSlopPx, dy: 0
                })
                phase = 6
                return
            }
            if (phase === 6) {
                if (!selectedRectangle) {
                    out.push("knob past slop: overlay missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                if (!nearly(selectedRectangle.width, beforeW + frame.pastSlopPx, 1.5))
                    out.push("knob past slop: width " + selectedRectangle.width + " expected "
                             + (beforeW + frame.pastSlopPx))
                if (!nearly(selectedRectangle.x, beforeX, 1.5))
                    out.push("knob past slop: x should stay")
                // Classed resize must not open editor.
                if (editorOpened)
                    out.push("resize on classed box opened editor")
                editorOpened = false
                // Top-left knob in the former label-overlap zone: resize, no "What is it?".
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const touchHalf = selectedRectangle.handleTouchLocal / 4
                const topLeft = selectedRectangle.mapToItem(frame, -touchHalf, -touchHalf)
                enqueue({
                    op: "drag",
                    x: topLeft.x, y: topLeft.y,
                    dx: -frame.pastSlopPx, dy: -frame.pastSlopPx
                })
                phase = 61
                return
            }
            if (phase === 61) {
                if (!selectedRectangle) {
                    out.push("top-left knob: overlay missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                if (!(selectedRectangle.width > beforeW + 1)
                        && !(selectedRectangle.height > beforeH + 1)
                        && !(selectedRectangle.x < beforeX - 1)
                        && !(selectedRectangle.y < beforeY - 1))
                    out.push("top-left knob drag did not resize (w/h/x/y stayed "
                             + selectedRectangle.width + "x" + selectedRectangle.height
                             + " @ " + selectedRectangle.x + "," + selectedRectangle.y + ")")
                if (editorOpened)
                    out.push("top-left knob drag opened What is it?")
                editorOpened = false
                // Tap label → editor
                let labelCentre = null
                for (let i = 0; i < selectedRectangle.children.length; ++i) {
                    const ch = selectedRectangle.children[i]
                    if (ch && ch.objectName === "editClassLabel") {
                        labelCentre = ch.mapToItem(frame, ch.width / 2, ch.height / 2)
                        break
                    }
                }
                if (!labelCentre)
                    out.push("editClassLabel missing")
                else
                    enqueue({ op: "tap", x: labelCentre.x, y: labelCentre.y })
                phase = 7
                return
            }
            if (phase === 7) {
                if (!editorOpened)
                    out.push("tap class label did not open editor")
                editorOpened = false
                if (!selectedRectangle) {
                    out.push("checkmark check: overlay missing")
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                // At no box size does the checkmark cover the centre; a large box keeps it.
                let confirm = null
                for (let k = 0; k < selectedRectangle.children.length; ++k) {
                    if (selectedRectangle.children[k].objectName === "editConfirmButton")
                        confirm = selectedRectangle.children[k]
                }
                if (!confirm) {
                    out.push("editConfirmButton missing")
                } else {
                    for (let side = confirm.size; side <= confirm.size * 6; side += 1) {
                        selectedRectangle.width = side
                        selectedRectangle.height = side
                        const centre = confirm.mapFromItem(selectedRectangle, side / 2, side / 2)
                        if (confirm.visible && confirm.contains(centre)) {
                            out.push("checkmark covers the centre of a box of side " + side)
                            break
                        }
                    }
                    if (!confirm.visible)
                        out.push("checkmark missing on a large box")
                }
                // Tap outside → inactive (draw layer is disabled while overlay is up, so
                // exercise the same handleTap path the draw layer uses on an empty tap).
                const outside = imageToWindow(
                    (mainImage.width - mainImage.paintedWidth) / 2 + 8,
                    (mainImage.height - mainImage.paintedHeight) / 2 + 8)
                const local = mainImage.mapFromItem(frame, outside.x, outside.y)
                frame.handleTap(local.x, local.y, false)
                phase = 8
                return
            }
            if (phase === 8) {
                if (selectedRectangle)
                    out.push("tap outside left an active box")
                // Drag starting inside inactive box draws a new contour.
                drawStarted = false
                lastDrawnBox = null
                const c = strokeCentreWindow(0)
                enqueue({
                    op: "drag",
                    x: c.x, y: c.y,
                    dx: 40, dy: 40
                })
                phase = 9
                return
            }
            if (phase === 9) {
                if (!drawStarted)
                    out.push("drag inside inactive box did not start a new draw")
                if (!lastDrawnBox || lastDrawnBox.width < 20 || lastDrawnBox.height < 20)
                    out.push("drag inside inactive box did not create a new box")
                // Rotations 90 and 270: tap still activates.
                endEdit(true)
                deviceRotation = 90
                phase = 10
                interval = 120
                return
            }
            if (phase === 10) {
                redrawBoxes()
                const c = strokeCentreWindow(1)
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 11
                return
            }
            if (phase === 11) {
                if (!selectedRectangle || editingAnnotationIndex !== 1)
                    out.push("r90 tap inner failed, index=" + editingAnnotationIndex)
                endEdit(true)
                deviceRotation = 270
                phase = 12
                interval = 120
                return
            }
            if (phase === 12) {
                redrawBoxes()
                const c = strokeCentreWindow(1)
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 13
                return
            }
            if (phase === 13) {
                if (!selectedRectangle || editingAnnotationIndex !== 1)
                    out.push("r270 tap inner failed, index=" + editingAnnotationIndex)
                collectedProblems = out
                ready = true
                stop()
                return
            }
        }
    }
}
