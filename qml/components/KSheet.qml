import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "RotatedAnchor.js" as RotatedAnchor

// Bottom sheet with drag handle and 28 dp top radius (Main.dc.html / Edit.dc.html).
// At rotation 0 it is a portrait bottom sheet. When the phone is turned
// (deviceOrientation.rotation 90/180/270) it opens as an upright overlay from the
// opener (openFrom) or from the holder's bottom edge.
Popup {
    id: root
    // Full-window overlay; safe-area insets are applied when placing the panel.
    topMargin: 0
    bottomMargin: 0
    leftMargin: 0
    rightMargin: 0

    property alias title: titleLabel.text
    property alias sheetContent: body.data
    // Default children go in the scrolling body; footer stays fixed below it.
    default property alias contentData: body.data
    property alias footer: footerColumn.data

    property int openRotation: 0
    property var anchorItem: null
    property real anchorX: 0
    property real anchorY: 0
    property real anchorW: 0
    property real anchorH: 0
    property bool hasAnchor: false
    // "edge" (chip along an edge) or "corner" (nearest outer corner at the opener, grow to centre).
    property string anchorMode: "edge"
    property real outerCornerX: 0
    property real outerCornerY: 0
    // Keep an open sheet and re-lay it when the phone turns (0/90/180/270).
    property bool closeOnRotationChange: false
    property real laidBoxX: 0
    property real laidBoxY: 0
    property real laidBoxW: 0
    property real laidBoxH: 0
    property real laidPanelW: 0
    property real laidPanelH: 0
    property real laidPanelRotation: 0
    readonly property int preferredPanelWidth: 360
    readonly property int panelPad: Theme.space2
    readonly property bool useTurnedLayout: openRotation !== 0

    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    modal: true
    focus: true
    padding: 0
    // Outside taps always use the full-window scrim MouseArea. Back is handled here
    // and by Main.onClosing (CloseOnEscape is omitted so Android Back does not race
    // the window handler the way it did for the ⋮ menu).
    closePolicy: Popup.NoAutoClose
    dim: true

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    // Full-window popup in every rotation so the scrim covers the photo; the panel
    // sits at the bottom (portrait) or in the turned overlay box.
    width: parent ? parent.width : 390
    height: parent ? parent.height : 844
    x: 0
    y: 0
    implicitHeight: sheetColumn.implicitHeight + Theme.space5

    background: Rectangle {
        // Transparent full-window chrome; portrait still reports Theme.radiusSheet for layout checks.
        color: "transparent"
        radius: useTurnedLayout ? 0 : Theme.radiusSheet
    }

    function currentDeviceRotation() {
        // Read .rotation here so Connections / property changes always see the live angle
        // (RotatedAnchor.liveRotation in a pragma library may not rebind this property).
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.normalizeRotation(deviceOrientation.rotation)
    }

    function applyLiveRotation() {
        if (!opened)
            return
        const rot = currentDeviceRotation()
        if (rot === openRotation)
            return
        if (closeOnRotationChange) {
            close()
            return
        }
        openRotation = rot
        if (anchorItem)
            captureAnchor(anchorItem)
        layoutTurnedOverlay()
        Qt.callLater(function() {
            if (opened && openRotation === currentDeviceRotation())
                layoutTurnedOverlay()
        })
    }

    onLiveDeviceRotationChanged: applyLiveRotation()

    Connections {
        target: (typeof deviceOrientation !== "undefined") ? deviceOrientation : null
        function onRotationChanged() {
            root.applyLiveRotation()
        }
    }

    // Left by the back arrow or system Back, not by choosing something in it
    signal backedOut()

    // What Back and Escape do; a sheet with more than one step goes to the step before
    function goBack() {
        close()
        backedOut()
    }

    function popupHost() {
        if (parent)
            return parent
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            return Overlay.overlay
        return null
    }

    function captureAnchor(item) {
        if (!item) {
            hasAnchor = false
            anchorItem = null
            return
        }
        anchorItem = item
        const host = popupHost()
        const r = RotatedAnchor.itemVisualRect(item, host || root)
        anchorX = r.x
        anchorY = r.y
        anchorW = r.width
        anchorH = r.height
        hasAnchor = r.width > 0 || r.height > 0
        if (host) {
            const outer = RotatedAnchor.outerCorner(item, host)
            outerCornerX = outer.x
            outerCornerY = outer.y
        } else {
            outerCornerX = r.x
            outerCornerY = r.y
        }
    }

    function measuredPanelHeight() {
        // The column below, item by item: the body lives in a fill-height Flickable while
        // turned, so it counts at its content height. The title counts at its line height.
        // Uses the rows' own conditions, not .visible, which is false before the popup shows.
        const gap = sheetColumn.spacing
        let h = handleRow.Layout.preferredHeight
        if (titleLabel.text !== "")
            h += gap + titleLabel.implicitHeight
        h += gap + body.implicitHeight
        if (footerColumn.children.length > 0)
            h += gap + footerColumn.implicitHeight + footerColumn.Layout.bottomMargin
        else
            h += Theme.space5
        return Math.max(Theme.tapTarget * 3, h)
    }

    // Wrapped text changes its height once the turned panel has its width, and content
    // can change while open: lay the turned panel out again whenever its content's
    // height changes.
    function relayoutTurnedSoon() {
        if (opened && useTurnedLayout)
            Qt.callLater(layoutTurnedOverlay)
    }

    // A sheet opened from the top of the screen stays at the top, under the header, so that a
    // menu opened from another one does not jump across the screen
    property bool dropsFromTop: false
    // A screen of its own on a phone: the whole window from the top, with a way back in its
    // title. The desktop, and a phone held sideways, keep the sheet
    property bool page: false
    property bool phoneLook: Qt.platform.os === "android" || Qt.platform.os === "ios"
    readonly property bool asPage: page && phoneLook && !useTurnedLayout
    readonly property real statusBar: typeof systemBarsInsets !== "undefined" && systemBarsInsets
                                      ? systemBarsInsets.top : 0
    readonly property real portraitTopGap: {
        const bars = typeof systemBarsInsets !== "undefined" && systemBarsInsets
                   ? systemBarsInsets.top : 0
        return bars + Theme.tapTarget + Theme.space2
    }

    // Where the on-screen keyboard is, in the window's coordinates; empty while it is hidden
    property rect keyboardArea: Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle
                                                       : Qt.rect(0, 0, 0, 0)
    // How much of the window the keyboard covers; none where the window itself shrinks for it
    readonly property real keyboardCover: {
        if (!parent || keyboardArea.height <= 0 || keyboardArea.y <= 0)
            return 0
        return Math.max(0, parent.height - keyboardArea.y)
    }

    readonly property int portraitBottomGap: {
        const bars = typeof systemBarsInsets !== "undefined" && systemBarsInsets
                   ? systemBarsInsets.bottom : 0
        return Math.max(bars, keyboardCover)
    }

    function visualRect() {
        // Panel bounds only (popup itself is full-window for the scrim).
        if (!useTurnedLayout) {
            const h = portraitSheetHeight
            const top = asPage ? 0 : dropsFromTop ? portraitTopGap : height - h - portraitBottomGap
            return Qt.rect(0, top, width, h)
        }
        return Qt.rect(laidBoxX, laidBoxY, laidBoxW, laidBoxH)
    }

    function layoutTurnedOverlay() {
        if (!useTurnedLayout)
            return
        const host = popupHost()
        if (!host || host.width <= 0 || host.height <= 0)
            return
        const rot = openRotation
        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const reading = RotatedAnchor.readingSize(host.width, host.height, rot,
                                                  preferredPanelWidth, insets, panelPad)
        const contentW = reading.width
        let contentH = Math.min(measuredPanelHeight(), reading.maxHeight)
        const minH = Theme.tapTarget * 3
        if (contentH < minH)
            contentH = Math.min(reading.maxHeight, minH)

        let mode = "bottom"
        let anchor = null
        if (hasAnchor) {
            if (anchorMode === "corner") {
                mode = "corner"
                anchor = { x: outerCornerX, y: outerCornerY }
            } else {
                mode = "edge"
                anchor = { x: anchorX, y: anchorY, width: anchorW, height: anchorH }
            }
        }

        const placed = RotatedAnchor.layout(host.width, host.height, rot, contentW, contentH,
                                            insets, panelPad, mode, anchor)
        laidBoxX = placed.box.x
        laidBoxY = placed.box.y
        laidBoxW = placed.box.width
        laidBoxH = placed.box.height
        laidPanelW = placed.panel.width
        laidPanelH = placed.panel.height
        laidPanelRotation = placed.rotation
    }

    function openFrom(item) {
        captureAnchor(item)
        openRotation = liveDeviceRotation
        open()
        if (useTurnedLayout) {
            layoutTurnedOverlay()
            Qt.callLater(function() {
                if (opened)
                    layoutTurnedOverlay()
            })
        }
    }

    onAboutToShow: {
        if (openRotation === 0)
            openRotation = liveDeviceRotation
        if (useTurnedLayout)
            layoutTurnedOverlay()
    }

    onOpened: {
        if (useTurnedLayout)
            layoutTurnedOverlay()
        if (contentItem)
            contentItem.forceActiveFocus()
    }

    onClosed: {
        hasAnchor = false
        anchorItem = null
        openRotation = 0
        laidPanelRotation = 0
    }

    readonly property real portraitSheetHeight: {
        const hostH = parent ? parent.height : 844
        if (asPage)
            return hostH - portraitBottomGap
        const room = dropsFromTop ? hostH - portraitTopGap - portraitBottomGap
                                  : (hostH - keyboardCover) * 0.92
        return Math.min(sheetColumn.implicitHeight + Theme.space5, room)
    }

    contentItem: Item {
        id: contentRoot
        implicitHeight: root.parent ? root.parent.height : 844
        width: root.width
        height: root.height
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape) {
                event.accepted = true
                root.goBack()
            }
        }

        // Full-window scrim above the dimmer; taps outside the panel close the sheet.
        MouseArea {
            id: sheetScrim
            objectName: "kSheetScrim"
            anchors.fill: parent
            z: 0
            // With the keyboard up, the first tap outside only puts it away
            onClicked: {
                if (root.keyboardCover > 0)
                    Qt.inputMethod.hide()
                else
                    root.close()
            }
        }

        Item {
            id: visualBox
            objectName: "kSheetVisualBox"
            z: 1
            x: useTurnedLayout ? root.laidBoxX : 0
            y: useTurnedLayout ? root.laidBoxY
                               : root.asPage ? 0
                               : root.dropsFromTop ? root.portraitTopGap
                               : (parent.height - root.portraitSheetHeight - root.portraitBottomGap)
            width: useTurnedLayout ? root.laidBoxW : parent.width
            height: useTurnedLayout ? root.laidBoxH : root.portraitSheetHeight

            Item {
                id: rotatedPanel
                objectName: "kSheetRotatedPanel"
                anchors.centerIn: parent
                width: useTurnedLayout ? root.laidPanelW : parent.width
                height: useTurnedLayout ? root.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? root.laidPanelRotation : 0
                // Turned panels are short (holder reading height); clip so body never draws outside.
                clip: useTurnedLayout

                // Hit-test follows the rotated panel, not the AABB around it.
                MouseArea {
                    anchors.fill: parent
                    z: -1
                    onClicked: Qt.inputMethod.hide()
                }

                Rectangle {
                    anchors.fill: parent
                    radius: useTurnedLayout ? Theme.radiusSmall : root.asPage ? 0 : Theme.radiusSheet
                    color: Theme.background
                    border.color: useTurnedLayout ? Theme.edge : "transparent"
                    border.width: useTurnedLayout ? 1 : 0
                }

                ColumnLayout {
                    id: sheetColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    // Held to the panel, so that a long body scrolls and the footer stays in it
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: useTurnedLayout ? 0 : Theme.space5
                    anchors.topMargin: root.asPage ? root.statusBar : 0
                    spacing: Theme.space3
                    width: parent.width

                    Item {
                        id: handleRow
                        visible: !root.asPage
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.space5
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: parent.top
                            anchors.topMargin: 10
                            width: 40
                            height: 5
                            radius: 3
                            color: Theme.outline
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space4
                        Layout.rightMargin: Theme.space4
                        visible: titleLabel.text !== "" || root.asPage
                        spacing: Theme.space2
                        // The way back sits where Settings has it
                        Layout.topMargin: root.asPage ? Theme.space4 + Theme.space3 : 0
                        KButton {
                            objectName: "kSheetBack"
                            visible: root.asPage
                            variant: "icon"
                            iconSource: "qrc:/icons/material/arrow_back.svg"
                            focusPolicy: Qt.NoFocus
                            Accessible.name: qsTr("Back")
                            onClicked: root.goBack()
                        }
                        Text {
                            id: titleLabel
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                            color: Theme.ink
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.ExtraBold
                        }
                    }

                    Flickable {
                        id: bodyFlick
                        objectName: "kSheetBodyFlick"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: useTurnedLayout ? 0 : body.implicitHeight
                        Layout.leftMargin: Theme.space4
                        // The rest of the margin is the scroll bar's strip, inside the Flickable
                        Layout.rightMargin: Theme.space4 - bodyBar.strip
                        Layout.bottomMargin: footerColumn.visible ? 0 : Theme.space5
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        contentWidth: width
                        contentHeight: body.implicitHeight
                        interactive: contentHeight > height + 1
                        onDraggingChanged: if (dragging) Qt.inputMethod.hide()
                        ScrollBar.vertical: KScrollBar {
                            id: bodyBar
                            policy: bodyFlick.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                        }

                        ColumnLayout {
                            id: body
                            width: bodyFlick.width - bodyBar.strip
                            spacing: Theme.space3
                            onImplicitHeightChanged: root.relayoutTurnedSoon()
                        }
                    }

                    // Action buttons stay below the scroll area (portrait and turned).
                    ColumnLayout {
                        id: footerColumn
                        objectName: "kSheetFooter"
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space4
                        Layout.rightMargin: Theme.space4
                        Layout.bottomMargin: Theme.space5
                        spacing: Theme.space3
                        visible: children.length > 0
                        onImplicitHeightChanged: root.relayoutTurnedSoon()
                    }
                }
            }
        }
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160 }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 140 }
    }

    // After open, ensure body width is known so WrapAnywhere paths size inside the panel.
    onLaidPanelWChanged: {
        if (opened && useTurnedLayout)
            bodyFlick.contentWidth = bodyFlick.width
    }
}
