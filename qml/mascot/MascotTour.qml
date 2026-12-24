import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import "../components/RotatedAnchor.js" as RotatedAnchor

// First-launch coach marks from Tour.dc.html. Finds targets by objectName; skips a step
// when its control is missing or hidden (e.g. Simple profile). Shown once unless replayed.
Item {
    id: root
    objectName: "mascotTour"
    anchors.fill: parent
    visible: running && Theme.mascot
    z: 1000

    property bool running: false
    property int stepIndex: 0
    property Item host: null // root item to search for objectNames
    property rect highlightRect: Qt.rect(0, 0, 0, 0)
    property bool hasHighlight: false
    property real cardLaidX: 0
    property real cardLaidY: 0
    property real cardLaidW: 0
    property real cardLaidH: 0
    property real cardLaidRotation: 0

    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    readonly property real arrowBobPx: Qt.styleHints.reduceAnimations ? 0 : 7
    readonly property int arrowBobMs: Qt.styleHints.reduceAnimations ? 0 : 700

    function layoutCard() {
        const rot = liveDeviceRotation
        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const pad = Theme.space2
        const gap = Theme.space6
        const safe = RotatedAnchor.safeBounds(root.width, root.height, insets, pad)
        const preferredW = 360
        const reading = RotatedAnchor.readingSize(root.width, root.height, rot, preferredW,
                                                  insets, pad)
        const panelW = reading.width
        const panelH = Math.min(cardColumn.implicitHeight + Theme.space5,
                                Math.max(0, reading.maxHeight * 0.5))
        const sizes = RotatedAnchor.boxSizeFromPanel(rot, panelW, panelH)
        let box
        if (hasHighlight && highlightRect.width > 0 && highlightRect.height > 0) {
            const target = highlightRect
            const targetMidY = target.y + target.height * 0.5
            const inLowerHalf = targetMidY >= root.height * 0.5
            let boxY
            if (inLowerHalf)
                boxY = target.y - gap - sizes.height
            else
                boxY = target.y + target.height + gap
            const boxX = (root.width - sizes.width) * 0.5
            box = RotatedAnchor.clampBox(boxX, boxY, sizes.width, sizes.height, safe)
            if (rot === 90 || rot === 270) {
                box = RotatedAnchor.nudgeBoxForUnrotatedPanel(box, panelW, panelH,
                                                              root.width, root.height, pad,
                                                              insets)
            }
        } else {
            const placed = RotatedAnchor.layout(root.width, root.height, rot, panelW, panelH,
                                                insets, pad, "bottom", null)
            box = placed.box
        }
        cardLaidW = panelW
        cardLaidH = panelH
        cardLaidX = box.x + box.width * 0.5 - cardLaidW * 0.5
        cardLaidY = box.y + box.height * 0.5 - cardLaidH * 0.5
        cardLaidRotation = -rot
    }

    onLiveDeviceRotationChanged: {
        if (running)
            Qt.callLater(refreshHighlight)
    }

    onRunningChanged: {
        if (running)
            Qt.callLater(refreshHighlight)
    }

    onHasHighlightChanged: {
        if (running)
            layoutCard()
    }

    onHighlightRectChanged: {
        if (running)
            layoutCard()
    }

    onStepIndexChanged: {
        if (running)
            Qt.callLater(layoutCard)
    }

    function sendsTo(id) {
        return typeof uploadManager === "undefined" || !uploadManager
               || uploadManager.destinations.some(d => d.id === id)
    }

    readonly property var steps: [
        { pose: "hello", title: qsTr("Hi, I'm Klamsy"),
          body: qsTr("I find things in photos. I work offline, and you don't need an account."),
          target: "", feature: "" },
        { pose: "camera", title: qsTr("Take a photo"),
          body: qsTr("Press here, or open a photo from your gallery."),
          target: "cameraShutter", feature: "" },
        { pose: "drawing", title: qsTr("I draw the boxes"),
          body: qsTr("Each thing I recognise gets a box and a name."),
          target: "cameraMediaStage", feature: "" },
        { pose: "oops", title: qsTr("I'm a bit clumsy"),
          body: qsTr("Drag a corner to fix a box, or add your own."),
          target: "photoFoundTitle", feature: "" },
        { pose: "backpack", title: qsTr("Teach me new things"),
          body: qsTr("Add a model pack to recognise birds, plants or your own classes."),
          target: "cameraPackChip", feature: "packEditing" },
        { pose: "parcel", title: qsTr("Share your work"),
          body: (typeof AppFeatures !== "undefined" && AppFeatures && AppFeatures.cloudSync
                 && sendsTo("http") && sendsTo("roboflow-dataset"))
                ? qsTr("Export as YOLO or COCO, or send photos to your server or Roboflow.")
                : qsTr("Export your photos and boxes as YOLO or COCO."),
          target: "cameraMoreButton", feature: "localExport" },
        { pose: "yay", title: qsTr("You're ready!"),
          body: qsTr("You can replay this tour any time in Settings."),
          target: "", feature: "" }
    ]

    property alias mascotTourSeen: tourSettings.mascotTourSeen
    // Tour/bearTourSeen: the obsolete key, read once by honourLegacyTourSeen().
    property alias legacyBearTourSeen: legacyTourSettings.bearTourSeen

    Settings {
        id: tourSettings
        category: "Tour"
        property bool mascotTourSeen: false
    }

    // Read-only: Tour/bearTourSeen counts as seen when mascotTourSeen is not set.
    Settings {
        id: legacyTourSettings
        category: "Tour"
        property bool bearTourSeen: false
    }

    readonly property bool isLast: stepIndex >= steps.length - 1
    readonly property var current: steps[Math.min(stepIndex, steps.length - 1)]

    // When mascotTourSeen is false and Tour/bearTourSeen is true, marks the tour as seen.
    function honourLegacyTourSeen() {
        if (tourSettings.mascotTourSeen)
            return
        if (legacyTourSettings.bearTourSeen)
            tourSettings.mascotTourSeen = true
    }

    function startIfNeeded() {
        if (!Theme.mascot)
            return
        honourLegacyTourSeen()
        if (tourSettings.mascotTourSeen)
            return
        start()
    }

    function start() {
        if (!Theme.mascot)
            return
        stepIndex = 0
        running = true
        advanceToVisibleStep(0)
    }

    function replay() {
        tourSettings.mascotTourSeen = false
        start()
    }

    function skip() {
        finish()
    }

    function next() {
        if (isLast) {
            finish()
            return
        }
        advanceToVisibleStep(stepIndex + 1)
    }

    function finish() {
        running = false
        tourSettings.mascotTourSeen = true
        hasHighlight = false
    }

    function featureAllowed(name) {
        if (!name || name.length === 0)
            return true
        if (typeof AppFeatures === "undefined" || !AppFeatures)
            return true
        return AppFeatures[name] === true
    }

    function findByObjectName(node, name) {
        return findVisibleByObjectName(node, name)
    }

    function isEffectivelyVisible(item) {
        var node = item
        while (node) {
            if (!node.visible || node.opacity < 0.01)
                return false
            if (typeof node.width === "number" && typeof node.height === "number"
                    && (node.width <= 0 || node.height <= 0))
                return false
            node = node.parent
        }
        return true
    }

    function collectByObjectName(node, name, out) {
        if (!node || !name)
            return
        if (node.objectName === name)
            out.push(node)
        if (typeof node.children === "undefined")
            return
        for (var i = 0; i < node.children.length; i++)
            collectByObjectName(node.children[i], name, out)
    }

    // Prefer a target that is actually on-screen (visible chain, non-zero size, inside the window).
    // When several share an objectName (portrait bar vs landscape rail), pick the one whose
    // rotation-aware AABB covers the most area inside the window.
    function findVisibleByObjectName(node, name) {
        if (!node || !name)
            return null
        var matches = []
        collectByObjectName(node, name, matches)
        var best = null
        var bestArea = -1
        for (var i = 0; i < matches.length; i++) {
            var item = matches[i]
            if (!isEffectivelyVisible(item))
                continue
            var visual = RotatedAnchor.itemVisualRect(item, root)
            if (!(visual.width > 0 && visual.height > 0))
                continue
            var left = Math.max(0, visual.x)
            var top = Math.max(0, visual.y)
            var right = Math.min(root.width, visual.x + visual.width)
            var bottom = Math.min(root.height, visual.y + visual.height)
            var area = Math.max(0, right - left) * Math.max(0, bottom - top)
            if (area <= 0)
                continue
            if (area > bestArea) {
                bestArea = area
                best = item
            }
        }
        return best
    }

    property var highlightTarget: null

    function advanceToVisibleStep(from) {
        var i = from
        while (i < steps.length) {
            var s = steps[i]
            if (!featureAllowed(s.feature)) {
                i++
                continue
            }
            if (s.target && s.target.length > 0) {
                var item = findVisibleByObjectName(host || root.parent, s.target)
                if (!item) {
                    i++
                    continue
                }
                stepIndex = i
                updateHighlight(item)
                return
            }
            stepIndex = i
            highlightTarget = null
            hasHighlight = false
            layoutCard()
            return
        }
        finish()
    }

    function updateHighlight(item) {
        highlightTarget = item || null
        if (!item || !isEffectivelyVisible(item)) {
            hasHighlight = false
            layoutCard()
            return
        }
        var visual = RotatedAnchor.itemVisualRect(item, root)
        highlightRect = Qt.rect(visual.x, visual.y, visual.width, visual.height)
        hasHighlight = highlightRect.width > 0 && highlightRect.height > 0
        layoutCard()
    }

    function refreshHighlight() {
        if (!running)
            return
        var s = current
        if (!s || !s.target || s.target.length === 0) {
            hasHighlight = false
            layoutCard()
            return
        }
        // Walk the item tree only when the step changed or its target went away; the watch
        // timer otherwise just follows the found item's geometry.
        var item = null
        if (watchedTargetName === s.target && watchedTarget && isEffectivelyVisible(watchedTarget)) {
            var visual = RotatedAnchor.itemVisualRect(watchedTarget, root)
            if (visual.width > 0 && visual.height > 0)
                item = watchedTarget
        }
        if (!item) {
            item = findVisibleByObjectName(host || root.parent, s.target)
            watchedTarget = item
            watchedTargetName = s.target
        }
        updateHighlight(item)
    }

    property var watchedTarget: null
    property string watchedTargetName: ""

    onWidthChanged: if (running) Qt.callLater(refreshHighlight)
    onHeightChanged: if (running) Qt.callLater(refreshHighlight)

    Timer {
        id: highlightWatch
        readonly property int followIntervalMs: 120
        interval: followIntervalMs
        repeat: true
        running: root.running && root.current && root.current.target
                 && root.current.target.length > 0
        onTriggered: root.refreshHighlight()
    }

    // Dim overlay with a hole around the target
    Item {
        anchors.fill: parent
        visible: root.running

        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            height: hasHighlight ? highlightRect.y : parent.height; color: Theme.photoScrim }
        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            height: hasHighlight ? Math.max(0, parent.height - highlightRect.y - highlightRect.height) : 0
            color: Theme.photoScrim }
        Rectangle { anchors.left: parent.left; anchors.top: parent.top; anchors.topMargin: highlightRect.y
            width: hasHighlight ? highlightRect.x : 0; height: highlightRect.height; color: Theme.photoScrim }
        Rectangle { anchors.right: parent.right; anchors.top: parent.top; anchors.topMargin: highlightRect.y
            width: hasHighlight ? Math.max(0, parent.width - highlightRect.x - highlightRect.width) : 0
            height: highlightRect.height; color: Theme.photoScrim }

        Rectangle {
            visible: hasHighlight
            x: highlightRect.x - 3
            y: highlightRect.y - 3
            width: highlightRect.width + 6
            height: highlightRect.height + 6
            radius: Theme.radiusSmall
            color: "transparent"
            border.color: Theme.bracket
            border.width: 3
        }

        MouseArea {
            anchors.fill: parent
            onClicked: { /* block taps through the dimmer */ }
        }
    }

    // Arrow from the card toward the target centre (portrait and landscape). It sits where
    // the ray leaves the card's rotation-aware bounding box, short of the target.
    Item {
        id: tourArrow
        visible: root.running && root.hasHighlight && len > 16
        z: 1100
        readonly property real targetCx: root.highlightRect.x + root.highlightRect.width * 0.5
        readonly property real targetCy: root.highlightRect.y + root.highlightRect.height * 0.5
        readonly property real cardCx: card.x + card.width * 0.5
        readonly property real cardCy: card.y + card.height * 0.5
        readonly property real dx: targetCx - cardCx
        readonly property real dy: targetCy - cardCy
        readonly property real angleDeg: Math.atan2(dy, dx) * 180 / Math.PI
        readonly property real len: Math.sqrt(dx * dx + dy * dy)
        readonly property real ux: len > 1 ? dx / len : 0
        readonly property real uy: len > 1 ? dy / len : 1
        readonly property real cardReach: {
            const absRot = Math.abs(card.rotation) % 180
            const turned = absRot > 45 && absRot < 135
            const hx = (turned ? card.height : card.width) * 0.5
            const hy = (turned ? card.width : card.height) * 0.5
            const sx = Math.abs(ux) > 1e-4 ? hx / Math.abs(ux) : 1e6
            const sy = Math.abs(uy) > 1e-4 ? hy / Math.abs(uy) : 1e6
            const edge = Math.min(sx, sy) + Theme.space2
            if (len > 1)
                return Math.min(edge, Math.max(Theme.space3, len - Theme.space5))
            return edge
        }
        x: cardCx + ux * cardReach - width * 0.5
        y: cardCy + uy * cardReach - height * 0.5
        width: 28
        height: 28
        rotation: angleDeg + 90
        transformOrigin: Item.Center
        opacity: visible ? 1 : 0

        Canvas {
            id: arrowCanvas
            anchors.fill: parent
            readonly property color fillColor: Theme.bracket
            onFillColorChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.fillStyle = fillColor
                ctx.beginPath()
                ctx.moveTo(width * 0.5, height * 0.12)
                ctx.lineTo(width * 0.88, height * 0.78)
                ctx.lineTo(width * 0.12, height * 0.78)
                ctx.closePath()
                ctx.fill()
            }
            Component.onCompleted: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
        }

        transform: Translate {
            id: arrowBob
            y: 0
        }

        SequentialAnimation {
            id: arrowBobAnim
            running: tourArrow.visible && root.arrowBobMs > 0
            loops: Animation.Infinite
            NumberAnimation {
                target: arrowBob
                property: "y"
                from: 0
                to: root.arrowBobPx
                duration: root.arrowBobMs
                easing.type: Easing.InOutQuad
            }
            NumberAnimation {
                target: arrowBob
                property: "y"
                from: root.arrowBobPx
                to: 0
                duration: root.arrowBobMs
                easing.type: Easing.InOutQuad
            }
        }
    }

    Rectangle {
        id: card
        x: root.cardLaidX
        y: root.cardLaidY
        width: root.cardLaidW > 0 ? root.cardLaidW
                                  : Math.min(root.width - Theme.space4 * 2, 360)
        height: root.cardLaidH > 0 ? root.cardLaidH
                                   : (cardColumn.implicitHeight + Theme.space5)
        rotation: root.cardLaidRotation
        transformOrigin: Item.Center
        radius: Theme.radiusSheet
        color: Theme.surface
        border.color: Theme.outline
        opacity: root.running ? 1 : 0
        scale: root.running ? 1 : 0.96
        Behavior on opacity {
            NumberAnimation { duration: Qt.styleHints.reduceAnimations ? 0 : 200 }
        }
        Behavior on scale {
            NumberAnimation { duration: Qt.styleHints.reduceAnimations ? 0 : 150 }
        }
        Behavior on x {
            NumberAnimation { duration: Qt.styleHints.reduceAnimations ? 0 : 150 }
        }
        Behavior on y {
            NumberAnimation { duration: Qt.styleHints.reduceAnimations ? 0 : 150 }
        }

        ColumnLayout {
            id: cardColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.space4
            spacing: Theme.space3

            RowLayout {
                spacing: Theme.space3
                Mascot {
                    pose: root.current.pose
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 86
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    Text {
                        text: root.current.title
                        color: Theme.ink
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.ExtraBold
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Text {
                        text: root.current.body
                        color: Theme.ink2
                        font.pixelSize: Theme.fontLabel
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.space2
                Repeater {
                    model: root.steps.length
                    delegate: Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: index === root.stepIndex ? Theme.primary : Theme.outline
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                KButton {
                    objectName: "mascotTourSkip"
                    variant: "tonal"
                    text: qsTr("Skip")
                    onClicked: root.skip()
                }
                Item { Layout.fillWidth: true }
                KButton {
                    objectName: "mascotTourNext"
                    variant: "primary"
                    text: root.isLast ? qsTr("Start") : qsTr("Next")
                    onClicked: root.next()
                }
            }
        }
    }

    Component.onCompleted: Qt.callLater(layoutCard)
}
