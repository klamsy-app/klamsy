import QtQuick
import "../../../qml"
import "../../../qml/photo/boxGesture.js" as BoxGesture
import "../../../qml/photo/lasso.js" as Lasso

// Nested boxes big ⊃ medium ⊃ {A, B} side by side; medium's centre lies inside B.
// Synthetic touch (r0/r90/r270): same-spot cycle never picks the neighbour; finger
// stack wins over active-box centre / knob chrome; tap-slop jitter does not nudge geometry.
Item {
    id: frame
    width: 412
    height: 915
    property bool ready: false
    property var collectedProblems: []

    property var touchQueue: []
    property bool touchPending: false
    property var touchRequest: null
    property bool touchDone: false

    property int deviceRotation: 0
    property var annotations: []
    property var selectedRectangle: null
    property int editingAnnotationIndex: -1
    property var lastDrawnBox: null

    readonly property real tapSlop: {
        const hints = Qt.styleHints
        const drag = hints && hints.startDragDistance > 0 ? hints.startDragDistance : BoxGesture.defaultTapSlopPx
        return drag
    }

    // Annotation indices in the fixture: big=0, medium=1, A=2, B=3.
    readonly property int idxBig: 0
    readonly property int idxMedium: 1
    readonly property int idxA: 2
    readonly property int idxB: 3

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
            objectName: "nestedBoxPhoto"
            anchors.centerIn: parent
            width: frame.deviceRotation === 0 ? stage.width : stage.height
            height: frame.deviceRotation === 0 ? stage.height : stage.width
            rotation: frame.deviceRotation === 0 ? 0 : -frame.deviceRotation
            transformOrigin: Item.Center
            fillMode: Image.PreserveAspectFit
            asynchronous: false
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

        MouseArea {
            id: selectedArea
            objectName: "photoSelectedArea"
            parent: mainImage
            anchors.fill: parent
            z: 50
            acceptedButtons: Qt.LeftButton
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
                    frame.handleTap(pressX, pressY, false)
                    return
                }
                drawing = false
                decided = false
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
                names: ({ "0": "big", "1": "medium", "2": "A", "3": "B" }),
                pack: ({}),
                showConfidence: false
            })
            bindOverlay(selectedRectangle)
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

    function bindOverlay(overlay) {
        overlay.mainImageScale = 1
        overlay.mainImageWidth = Qt.binding(function() { return mainImage.width })
        overlay.mainImageHeight = Qt.binding(function() { return mainImage.height })
        overlay.scaledImageWidth = Qt.binding(function() { return mainImage.paintedWidth })
        overlay.scaledImageHeight = Qt.binding(function() { return mainImage.paintedHeight })
        overlay.widthScaleFactor = Qt.binding(function() { return mainImage.widthScaleFactor })
        overlay.heightScaleFactor = Qt.binding(function() { return mainImage.heightScaleFactor })
    }

    function wireActiveOverlay(overlay) {
        // Geometry stays on the overlay until commit (same as Main.qml).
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

    function activateIndex(index) {
        if (index < 0 || index >= annotations.length)
            return
        endEdit(false)
        const r = BoxGesture.annotationScreenRect(
            annotations[index], mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainImage.widthScaleFactor, mainImage.heightScaleFactor)
        const component = Qt.createComponent(Qt.resolvedUrl("../../../qml/photo/ResizableRectangle.qml"))
        selectedRectangle = component.createObject(mainImage, {
            x: r.x, y: r.y, width: r.width, height: r.height,
            classChosen: true,
            predictionClass: String(annotations[index].class),
            names: ({ "0": "big", "1": "medium", "2": "A", "3": "B" }),
            pack: ({}),
            showConfidence: false
        })
        bindOverlay(selectedRectangle)
        wireActiveOverlay(selectedRectangle)
        editingAnnotationIndex = index
        redrawBoxes()
    }

    property real lastTapX: 0
    property real lastTapY: 0
    property bool hasLastTap: false

    function handleTap(imageX, imageY, fromActiveBox) {
        // Same label-first routing as Main.qml (opens editor path via openEditor).
        const labelDecision = BoxGesture.resolveAnnotateLabelTap(mainImage, imageX, imageY)
        if (labelDecision.action === "label") {
            activateIndex(labelDecision.index)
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
        activateIndex(decision.index)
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
                names: ({ "0": "big", "1": "medium", "2": "A", "3": "B" }),
                pack: ({}),
                showConfidence: false,
                dimmed: selectedRectangle != null
            })
            obj.widthScaleFactor = Qt.binding(function() { return mainImage.widthScaleFactor })
            obj.heightScaleFactor = Qt.binding(function() { return mainImage.heightScaleFactor })
            boxItems.push(obj)
        }
    }

    function imageToWindow(ix, iy) {
        return mainImage.mapToItem(frame, ix, iy)
    }

    function strokeCentreWindow(index) {
        const r = BoxGesture.annotationScreenRect(
            annotations[index], mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainImage.widthScaleFactor, mainImage.heightScaleFactor)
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
            return ["NestedBoxTap checks not finished"]
        return collectedProblems
    }

    function installFixture() {
        // Image pixel space, centre-based. Big ⊃ medium ⊃ {A left, B right}.
        // Medium centre is inside B (medium shifted right).
        const sw = mainImage.sourceSize.width
        const sh = mainImage.sourceSize.height
        annotations = [
            { x: sw * 0.5, y: sh * 0.5, width: sw * 0.7, height: sh * 0.55,
              confidence: 1, class: "0" },
            { x: sw * 0.58, y: sh * 0.5, width: sw * 0.42, height: sh * 0.36,
              confidence: 1, class: "1" },
            { x: sw * 0.40, y: sh * 0.5, width: sw * 0.16, height: sh * 0.20,
              confidence: 1, class: "2" },
            { x: sw * 0.58, y: sh * 0.5, width: sw * 0.16, height: sh * 0.20,
              confidence: 1, class: "3" }
        ]
        hasLastTap = false
        redrawBoxes()
    }

    function expectActive(label, index, out) {
        if (editingAnnotationIndex !== index)
            out.push(label + ": expected index " + index + ", got " + editingAnnotationIndex)
    }

    Timer {
        id: runner
        interval: 40
        running: true
        repeat: true
        property int phase: 0
        property int waitTicks: 0 // apart from phase, so waiting skips no step
        property var out: []
        property int settleTicks: 0
        property int cycleStep: 0
        property var cycleExpected: []
        property var cycleTaps: []
        property real beforeX: 0
        property real beforeY: 0
        property real beforeW: 0
        property real beforeH: 0
        property real beforeAnnW: 0
        property real beforeAnnH: 0
        property int rotPass: 0 // 0=r0, 1=r90, 2=r270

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

            if (phase === 0) {
                installFixture()
                // Confirm medium centre is inside B (fixture geometry).
                const med = BoxGesture.annotationScreenRect(
                    annotations[idxMedium], mainImage.width, mainImage.height,
                    mainImage.paintedWidth, mainImage.paintedHeight,
                    mainImage.widthScaleFactor, mainImage.heightScaleFactor)
                const mcx = med.x + med.width / 2
                const mcy = med.y + med.height / 2
                const under = BoxGesture.containingIndices(
                    annotations, mcx, mcy,
                    mainImage.width, mainImage.height,
                    mainImage.paintedWidth, mainImage.paintedHeight,
                    mainImage.widthScaleFactor, mainImage.heightScaleFactor)
                if (under.length === 0 || under[0] !== idxB)
                    out.push("fixture: medium centre should lie in B, got " + JSON.stringify(under))
                cycleExpected = [idxA, idxMedium, idxBig, idxA]
                cycleTaps = []
                cycleStep = 0
                const c = strokeCentreWindow(idxA)
                cycleTaps.push(c)
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 1
                interval = 80
                return
            }

            // Tap A ×4 at the same point → A, medium, big, A (never B).
            if (phase === 1) {
                expectActive("same-point tap " + (cycleStep + 1), cycleExpected[cycleStep], out)
                if (editingAnnotationIndex === idxB)
                    out.push("same-point tap " + (cycleStep + 1) + ": selected neighbour B")
                cycleStep += 1
                if (cycleStep < 4) {
                    const c = cycleTaps[0]
                    enqueue({ op: "tap", x: c.x, y: c.y })
                    return
                }
                // Offsets 3–6 px within A.
                endEdit(true)
                hasLastTap = false
                cycleStep = 0
                cycleExpected = [idxA, idxMedium, idxBig, idxA]
                const base = strokeCentreWindow(idxA)
                cycleTaps = [
                    { x: base.x, y: base.y },
                    { x: base.x + 3, y: base.y },
                    { x: base.x + 3, y: base.y + 4 },
                    { x: base.x - 2, y: base.y + 5 }
                ]
                enqueue({ op: "tap", x: cycleTaps[0].x, y: cycleTaps[0].y })
                phase = 2
                return
            }

            if (phase === 2) {
                expectActive("offset tap " + (cycleStep + 1), cycleExpected[cycleStep], out)
                if (editingAnnotationIndex === idxB)
                    out.push("offset tap " + (cycleStep + 1) + ": selected neighbour B")
                cycleStep += 1
                if (cycleStep < 4) {
                    const t = cycleTaps[cycleStep]
                    enqueue({ op: "tap", x: t.x, y: t.y })
                    return
                }
                // Medium active, tap B → B.
                activateIndex(idxMedium)
                hasLastTap = true
                const aCentre = strokeCentreWindow(idxA)
                lastTapX = mainImage.mapFromItem(frame, aCentre.x, aCentre.y).x
                lastTapY = mainImage.mapFromItem(frame, aCentre.x, aCentre.y).y
                const b = strokeCentreWindow(idxB)
                enqueue({ op: "tap", x: b.x, y: b.y })
                phase = 3
                return
            }

            if (phase === 3) {
                expectActive("medium active, tap B", idxB, out)
                // A active, tap 1 px inside B next to A's edge (A's knob zone) → B.
                activateIndex(idxA)
                const aRect = BoxGesture.annotationScreenRect(
                    annotations[idxA], mainImage.width, mainImage.height,
                    mainImage.paintedWidth, mainImage.paintedHeight,
                    mainImage.widthScaleFactor, mainImage.heightScaleFactor)
                const bRect = BoxGesture.annotationScreenRect(
                    annotations[idxB], mainImage.width, mainImage.height,
                    mainImage.paintedWidth, mainImage.paintedHeight,
                    mainImage.widthScaleFactor, mainImage.heightScaleFactor)
                // Just inside B's left edge, mid height — falls in A's right-knob chrome.
                const fingerImgX = bRect.x + 1
                const fingerImgY = aRect.y + aRect.height / 2
                const hit = BoxGesture.hitHandle(
                    selectedRectangle.x, selectedRectangle.y,
                    selectedRectangle.width, selectedRectangle.height,
                    fingerImgX, fingerImgY, selectedRectangle.handleTouchLocal)
                if (hit === "")
                    out.push("knob-zone tap: finger should hit active A chrome, got empty")
                const win = imageToWindow(fingerImgX, fingerImgY)
                enqueue({ op: "tap", x: win.x, y: win.y })
                phase = 4
                return
            }

            if (phase === 4) {
                expectActive("knob zone over B", idxB, out)
                // Tap on active box with 3 px jitter → annotation geometry unchanged, cycle happens.
                activateIndex(idxA)
                const midImg = {
                    x: selectedRectangle.x + selectedRectangle.width / 2,
                    y: selectedRectangle.y + selectedRectangle.height / 2
                }
                lastTapX = midImg.x
                lastTapY = midImg.y
                hasLastTap = true
                beforeAnnW = annotations[idxA].width
                beforeAnnH = annotations[idxA].height
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const mid = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "press", x: mid.x, y: mid.y })
                enqueue({ op: "move", x: mid.x + 3, y: mid.y })
                enqueue({ op: "release", x: mid.x + 3, y: mid.y })
                phase = 5
                return
            }

            if (phase === 5) {
                expectActive("jitter tap cycles to medium", idxMedium, out)
                // Cycle replaces the overlay; the annotation must not have been written.
                if (!nearly(annotations[idxA].width, beforeAnnW, 0.01)
                        || !nearly(annotations[idxA].height, beforeAnnH, 0.01))
                    out.push("jitter tap: annotation geometry written ("
                             + annotations[idxA].width + "x" + annotations[idxA].height
                             + ") from (" + beforeAnnW + "x" + beforeAnnH + ")")
                // Move far enough that the stale annotation rect no longer covers the new
                // centre; tap must keep A selected via overlay geometry (not cycle/deselect).
                activateIndex(idxA)
                hasLastTap = false
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const mid = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                const moveDx = Math.max(selectedRectangle.width * 0.75, frame.tapSlop + 40)
                enqueue({
                    op: "drag",
                    x: mid.x, y: mid.y,
                    dx: moveDx, dy: 0
                })
                phase = 50
                return
            }

            if (phase === 50) {
                if (!selectedRectangle || editingAnnotationIndex !== idxA)
                    out.push("move active box: expected index A still editing")
                else if (!(selectedRectangle.x > beforeX + frame.tapSlop))
                    out.push("move active box: x " + selectedRectangle.x
                             + " should be well past " + beforeX)
                // Without overlay substitution, the stale annotation misses this point.
                const midImg = {
                    x: selectedRectangle.x + selectedRectangle.width / 2,
                    y: selectedRectangle.y + selectedRectangle.height / 2
                }
                const staleHits = BoxGesture.containingIndices(
                    annotations, midImg.x, midImg.y,
                    mainImage.width, mainImage.height,
                    mainImage.paintedWidth, mainImage.paintedHeight,
                    mainImage.widthScaleFactor, mainImage.heightScaleFactor)
                if (staleHits.indexOf(idxA) >= 0)
                    out.push("fixture: stale annotation still contains moved centre; move farther")
                const mid = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width / 2, selectedRectangle.height / 2)
                enqueue({ op: "tap", x: mid.x, y: mid.y })
                phase = 51
                return
            }

            if (phase === 51) {
                expectActive("tap moved active box keeps selection", idxA, out)
                // Knob drag past slop still resizes from the first move (zero-lag).
                activateIndex(idxA)
                beforeX = selectedRectangle.x
                beforeY = selectedRectangle.y
                beforeW = selectedRectangle.width
                beforeH = selectedRectangle.height
                const knob = selectedRectangle.mapToItem(frame,
                    selectedRectangle.width, selectedRectangle.height / 2)
                const past = Math.max(frame.tapSlop + 4, 14)
                enqueue({
                    op: "drag",
                    x: knob.x, y: knob.y,
                    dx: past, dy: 0
                })
                phase = 6
                return
            }

            if (phase === 6) {
                if (!selectedRectangle)
                    out.push("knob drag: overlay missing")
                else if (!nearly(selectedRectangle.width, beforeW + Math.max(frame.tapSlop + 4, 14), 1.5))
                    out.push("knob drag past slop: width " + selectedRectangle.width
                             + " expected ~" + (beforeW + Math.max(frame.tapSlop + 4, 14)))
                // Rotate and re-check same-point cycle on a fresh fixture.
                phase = 7
                return
            }

            if (phase === 7) {
                rotPass += 1
                if (rotPass === 1)
                    deviceRotation = 90
                else if (rotPass === 2)
                    deviceRotation = 270
                else {
                    collectedProblems = out
                    ready = true
                    stop()
                    return
                }
                endEdit(false)
                hasLastTap = false
                phase = 8
                interval = 120
                return
            }

            if (phase === 8) {
                installFixture()
                cycleStep = 0
                cycleExpected = [idxA, idxMedium, idxBig, idxA]
                const c = strokeCentreWindow(idxA)
                cycleTaps = [c]
                enqueue({ op: "tap", x: c.x, y: c.y })
                phase = 9
                interval = 80
                return
            }

            if (phase === 9) {
                const rotLabel = "r" + deviceRotation + " tap " + (cycleStep + 1)
                expectActive(rotLabel, cycleExpected[cycleStep], out)
                if (editingAnnotationIndex === idxB)
                    out.push(rotLabel + ": selected neighbour B")
                cycleStep += 1
                if (cycleStep < 4) {
                    const c = cycleTaps[0]
                    enqueue({ op: "tap", x: c.x, y: c.y })
                    return
                }
                phase = 7 // next rotation or finish
                return
            }
        }
    }
}
