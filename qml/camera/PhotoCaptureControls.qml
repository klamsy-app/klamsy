import "../.."
import ".."
import QtQuick
import QtCore
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "cameraframe.js" as CameraFrame

// Camera chrome: top pack chip; bottom last-photo / shutter / switch-camera on a
// see-through band; four-dots + quick-settings strip above the shutter row. Landscape
// (desktop wide window): left pack column + right four-dots / switch / shutter / tile.
// On Android the window stays portrait; icons rotate with deviceOrientation instead.
Item {
    id: captureControls
    property CaptureSession captureSession
    property bool captureControlsPreview
    property bool previewAvailable: false
    property bool landscape: width > height
    // Viewfinder rectangle in this item's coordinates (set by CameraScreen).
    property rect viewfinderRect: Qt.rect(0, 0, 0, 0)
    property string aspect: quickStrip.aspect
    // Offscreen/visual: forward a two-entry list so SwitchCameraButton shows without MediaDevices.
    property var switchCameraChoicesOverride: null

    readonly property int topBarHeight: 64
    readonly property int chromeColumnWidth: 64
    readonly property int shutterColumnWidth: 112
    readonly property int lastPhotoSize: 52
    readonly property int shutterOuter: 84
    readonly property int shutterInner: 64
    readonly property int shutterRing: 5
    readonly property int bandPadAboveTag: Theme.space4
    readonly property int countdownFontSize: Theme.fontDisplay * 3
    readonly property real gridLineOpacity: 0.35
    readonly property real bandOpacity: 0.55
    readonly property real fourDotsChromeOpacity: 0.55
    readonly property int fourDotsSize: 40
    // Counter-rotate chrome icons so they read upright when the phone is sideways.
    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property int iconRotateMs: 250
    readonly property int packChipFadeOutMs: 150
    readonly property int packChipFadeInMs: 200
    readonly property int packChipMaxText: 160
    // Portrait phone turned: pack chip hides; the ⋮ menu shows the pack row instead.
    readonly property bool packChipHiddenForTurn: !landscape && deviceRotation !== 0
    readonly property string packChipLabel: {
        if (typeof dataController !== "undefined" && dataController && dataController.currentProject > 0
                && typeof mainWindow !== "undefined" && mainWindow)
            return mainWindow.workTitle
        if (typeof packManager === "undefined" || !packManager)
            return qsTr("No pack")
        const name = (packManager.active && packManager.active.name)
                     || packManager.activeId
                     || qsTr("No pack")
        return name
    }
    readonly property real chromeOpacity: {
        const r = (quickStrip.aspect || "4:3").toString().toLowerCase()
        return r === "full" ? bandOpacity : 1.0
    }
    readonly property bool viewfinderUnderShutter: {
        const r = (quickStrip.aspect || "4:3").toString().toLowerCase()
        if (r === "full" || r === "16:9")
            return true
        const f = captureControls.viewfinderRect
        if (f.width <= 0 || f.height <= 0)
            return false
        if (captureControls.landscape)
            return f.x + f.width > width - shutterColumnWidth
        return f.y + f.height > height - bottomBand.height
    }
    readonly property string cameraQuality: quickStrip.quality

    Settings {
        property alias captureControlsPreview: captureControls.captureControlsPreview
    }

    signal annotateSelected()
    signal qualityChanged(string quality)
    signal cameraSwitched()
    // Fired when the shutter commits a capture (sink-frame path in CameraScreen).
    signal captureRequested()

    anchors.fill: parent

    readonly property int photoSetCount: {
        if (typeof imageListView === "undefined" || !imageListView || !imageListView.model)
            return 0
        return imageListView.model.count
    }
    readonly property string lastPhotoThumbnail: {
        const n = captureControls.photoSetCount
        if (n <= 0)
            return ""
        const idx = imageListView.currentIndex
        const use = (idx >= 0 && idx < n) ? idx : (n - 1)
        const row = imageListView.model.get(use)
        return row && row.thumbnail ? row.thumbnail : ""
    }

    property int countdownRemaining: 0
    // Shutter stays locked from press until boxes are shown (or a failure unlocks it).
    property bool shutterCapturing: false
    readonly property bool captureBusy: {
        if (shutterCapturing)
            return true
        // An earlier capture's JPEG is still being written
        if (typeof cameraController !== "undefined" && cameraController
                && cameraController.saveCaptureInProgress)
            return true
        if (typeof mainWindow !== "undefined" && mainWindow) {
            if (mainWindow.captureDetectPending || mainWindow.captureHandoff)
                return true
        }
        return false
    }

    signal captureFlashRequested()

    function captureNow() {
        // Locked: touch no state (no timeline, flash, or captureRequested).
        if (captureBusy)
            return
        if (typeof mainWindow !== "undefined" && mainWindow
                && (mainWindow.captureHandoff || mainWindow.captureDetectPending))
            return
        shutterCapturing = true
        if (typeof mainWindow !== "undefined" && mainWindow
                && typeof mainWindow.beginCaptureTimeline === "function")
            mainWindow.beginCaptureTimeline()
        // beginCaptureTimeline is a no-op when already locked; do not fire capture then.
        if (typeof mainWindow !== "undefined" && mainWindow
                && !mainWindow.captureDetectPending) {
            shutterCapturing = false
            return
        }
        captureFlashRequested()
        captureRequested()
    }

    function endShutterCaptureFeedback() {
        shutterCapturing = false
    }

    function cancelCountdown() {
        countdownTimer.stop()
        countdownRemaining = 0
    }

    function onShutterClicked() {
        if (countdownRemaining > 0) {
            cancelCountdown()
            return
        }
        // Locked: ignore the tap before any countdown or capture state change.
        if (captureBusy)
            return
        const seconds = quickStrip.timerSeconds
        if (seconds > 0) {
            countdownRemaining = seconds
            countdownTimer.start()
            return
        }
        captureNow()
    }

    function setAspect(ratio) {
        quickStrip.aspect = CameraFrame.normalizeRatio(ratio)
        ratioPillOpen = false
        // Choosing a ratio returns to the strip when it was open for ratio picking.
        if (quickStrip.open)
            return
        if (openedRatioFromStrip) {
            openedRatioFromStrip = false
            quickStrip.openStrip()
        }
    }

    property bool ratioPillOpen: false
    property bool openedRatioFromStrip: false

    function openRatioFromStrip() {
        openedRatioFromStrip = true
        quickStrip.closeStrip()
        ratioPillOpen = true
    }

    function closeQuickStrip() {
        quickStrip.closeStrip()
    }

    onVisibleChanged: {
        if (visible)
            closeQuickStrip()
    }

    Timer {
        id: countdownTimer
        interval: 1000
        repeat: true
        onTriggered: {
            if (captureControls.countdownRemaining <= 1) {
                captureControls.cancelCountdown()
                captureControls.captureNow()
                return
            }
            captureControls.countdownRemaining -= 1
        }
    }

    FlashControl {
        id: flashControl
        cameraDevice: captureSession ? captureSession.camera : null
        showButton: false
    }

    CameraQuickStrip {
        id: quickStrip
        landscape: captureControls.landscape
        flashControl: flashControl
        onCaptureQualityChanged: function(q) { captureControls.qualityChanged(q) }
        onRequestRatioPill: captureControls.openRatioFromStrip()
    }

    // Rule-of-thirds grid over the viewfinder.
    Item {
        id: gridOverlay
        x: captureControls.viewfinderRect.x
        y: captureControls.viewfinderRect.y
        width: Math.max(0, captureControls.viewfinderRect.width)
        height: Math.max(0, captureControls.viewfinderRect.height)
        visible: quickStrip.gridEnabled && width > 0 && height > 0
        z: 1

        Repeater {
            model: 2
            Rectangle {
                required property int index
                width: 1
                height: gridOverlay.height
                x: gridOverlay.width * (index + 1) / 3
                y: 0
                color: Theme.photoInk
                opacity: captureControls.gridLineOpacity
            }
        }
        Repeater {
            model: 2
            Rectangle {
                required property int index
                width: gridOverlay.width
                height: 1
                x: 0
                y: gridOverlay.height * (index + 1) / 3
                color: Theme.photoInk
                opacity: captureControls.gridLineOpacity
            }
        }
    }

    Text {
        anchors.centerIn: parent
        z: 5
        visible: captureControls.countdownRemaining > 0
        text: captureControls.countdownRemaining
        color: Theme.photoInk
        font.pixelSize: captureControls.countdownFontSize
        font.weight: Font.Bold
        rotation: captureControls.iconRotation
        Behavior on rotation {
            RotationAnimation {
                duration: captureControls.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }
    }

    // Tap on the viewfinder (not chrome) closes the strip.
    MouseArea {
        anchors.fill: parent
        z: 0
        enabled: quickStrip.open && !captureControls.ratioPillOpen
        onClicked: quickStrip.closeStrip()
    }

    component LastPhotoTile: Item {
        id: tileRoot
        property string thumbnail: ""
        property int count: 0
        property int tileSize: 52
        property int borderWidth: 2
        property string objectNameValue: ""
        property int contentRotation: 0
        // True while a capture is in progress (shutter locked).
        property bool importLocked: false
        signal tapped()

        width: tileSize
        height: tileSize
        objectName: objectNameValue
        rotation: contentRotation
        Behavior on rotation {
            RotationAnimation {
                duration: captureControls.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }

        readonly property bool hasPhoto: count > 0 && thumbnail !== ""
        // Radius small enough that a rectangular clip stays inside the rounded border.
        readonly property int thumbRadius: Math.min(Theme.radiusControl, 6)

        Rectangle {
            id: thumbClip
            anchors.fill: parent
            anchors.margins: tileRoot.borderWidth
            visible: tileRoot.hasPhoto
            radius: Math.max(0, tileRoot.thumbRadius - tileRoot.borderWidth)
            color: Theme.photoChrome
            clip: true

            Image {
                anchors.fill: parent
                source: tileRoot.thumbnail
                fillMode: Image.PreserveAspectCrop
                autoTransform: true
                asynchronous: true
                sourceSize.width: 96
                sourceSize.height: 96
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: tileRoot.hasPhoto
            radius: tileRoot.thumbRadius
            color: "transparent"
            border.width: tileRoot.borderWidth
            border.color: Theme.photoInk
        }

        Rectangle {
            visible: tileRoot.hasPhoto && tileRoot.count > 1
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: -2
            anchors.topMargin: -2
            z: 2
            width: Math.max(Theme.space5, badgeText.implicitWidth + Theme.space2)
            height: Theme.space5
            radius: height / 2
            color: Theme.bracket
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: tileRoot.count
                color: Theme.detectionLabelInk
                font.pixelSize: Theme.fontCaption
                font.weight: Font.Bold
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: tileRoot.hasPhoto && !tileRoot.importLocked
            onClicked: tileRoot.tapped()
        }
    }

    component ShutterButton: Item {
        id: shutterRoot
        property string objectNameValue: ""
        property int outerSize: 84
        property int innerSize: 64
        property int ringWidth: 5
        // True from shutter tap until boxes are shown (or capture fails).
        property bool capturing: false
        property bool locked: false
        signal tapped()

        width: outerSize
        height: outerSize

        // Locked: ignore taps; sunk disc (capturing) is the in-progress look.
        readonly property bool pressedLook: shutterMouse.pressed || capturing || locked
        readonly property real innerScale: pressedLook ? 0.78 : 1.0

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.color: Theme.photoInk
            border.width: shutterRoot.ringWidth
            Rectangle {
                id: shutterInner
                anchors.centerIn: parent
                width: shutterRoot.innerSize * shutterRoot.innerScale
                height: shutterRoot.innerSize * shutterRoot.innerScale
                radius: width / 2
                color: shutterRoot.pressedLook ? Theme.shutterPressed : Theme.bracket
                Behavior on width {
                    NumberAnimation { duration: 70; easing.type: Easing.OutQuad }
                }
                Behavior on height {
                    NumberAnimation { duration: 70; easing.type: Easing.OutQuad }
                }
            }
            MouseArea {
                id: shutterMouse
                objectName: shutterRoot.objectNameValue
                anchors.fill: parent
                enabled: !shutterRoot.locked
                onClicked: shutterRoot.tapped()
            }
        }
    }

    component PackChip: Item {
        id: packRoot
        property string label: ""
        property int maxTextWidth: 120
        property string objectNameValue: ""
        property int contentRotation: 0
        signal tapped()

        readonly property int chipHeight: 36
        readonly property real textWidth: Math.min(Math.max(1, packLabel.implicitWidth),
                                                   Math.max(1, maxTextWidth))
        implicitWidth: textWidth + Theme.space3 * 2
        implicitHeight: chipHeight
        width: implicitWidth
        height: implicitHeight
        objectName: objectNameValue
        rotation: contentRotation
        Behavior on rotation {
            RotationAnimation {
                duration: captureControls.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusControl
            color: Theme.photoSurface
            Text {
                id: packLabel
                objectName: packRoot.objectNameValue !== ""
                            ? packRoot.objectNameValue + "Label" : ""
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Theme.space3
                width: packRoot.textWidth
                text: packRoot.label
                color: Theme.photoInk
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                maximumLineCount: 1
            }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: packRoot.tapped()
        }
    }

    component FourDotsButton: Item {
        id: dotsRoot
        property string objectNameValue: "cameraQuickSettingsButton"
        property bool dotsVisible: true
        property int contentRotation: 0
        signal tapped()

        width: captureControls.fourDotsSize
        height: captureControls.fourDotsSize
        visible: dotsVisible
        objectName: objectNameValue
        rotation: contentRotation
        Behavior on rotation {
            RotationAnimation {
                duration: captureControls.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: Theme.photoChrome
            opacity: captureControls.fourDotsChromeOpacity
        }

        KButton {
            anchors.fill: parent
            variant: "icon"
            overPhoto: true
            iconSource: "qrc:/icons/custom/four_dots.svg"
            onClicked: dotsRoot.tapped()
        }
    }

    // Portrait top bar — flash · pack chip · ⋮ (pack chip hides when the phone is turned).
    Item {
        id: topBar
        visible: !captureControls.landscape
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: systemBarsInsets.top
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        height: captureControls.topBarHeight
        z: 2

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: -systemBarsInsets.top
            height: parent.height + systemBarsInsets.top
            anchors.leftMargin: -Theme.space3
            anchors.rightMargin: -Theme.space3
            visible: captureControls.chromeOpacity >= 1.0
            color: Theme.photoChrome
            z: -1
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: -systemBarsInsets.top
            height: parent.height + systemBarsInsets.top
            anchors.leftMargin: -Theme.space3
            anchors.rightMargin: -Theme.space3
            visible: captureControls.chromeOpacity < 1.0
            z: -1
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: Qt.alpha(Theme.photoChrome, captureControls.bandOpacity)
                }
                GradientStop { position: 0.6; color: "transparent" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        PackChip {
            id: packChip
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            maxTextWidth: Math.min(
                captureControls.packChipMaxText,
                Math.max(48, captureControls.width - Theme.space3 * 4
                               - Theme.tapTarget * 2))
            contentRotation: 0
            objectNameValue: captureControls.landscape ? "" : "cameraPackChip"
            label: captureControls.packChipLabel
            opacity: captureControls.packChipHiddenForTurn ? 0 : 1
            visible: opacity > 0.01
            Behavior on opacity {
                NumberAnimation {
                    duration: captureControls.packChipHiddenForTurn
                              ? captureControls.packChipFadeOutMs
                              : captureControls.packChipFadeInMs
                }
            }
            onTapped: packPicker.openFrom(packChip)
        }

        // Flash on the left of the top bar, same state as the quick strip's flash item.
        // Dimmed and inert when the camera has neither flash nor torch.
        KButton {
            id: topFlashButton
            objectName: "cameraTopFlashButton"
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.tapTarget
            height: Theme.tapTarget
            variant: "icon"
            overPhoto: true
            iconSource: flashControl.iconSource
            enabled: flashControl.flashSupported
            opacity: enabled ? 1.0 : 0.4
            rotation: captureControls.iconRotation
            Behavior on rotation {
                RotationAnimation { duration: 250; direction: RotationAnimation.Shortest }
            }
            Accessible.name: flashControl.mode === "auto" ? qsTr("Flash: auto")
                           : flashControl.mode === "on" ? qsTr("Flash: on")
                           : flashControl.mode === "torch" ? qsTr("Torch: on")
                           : qsTr("Flash: off")
            onClicked: flashControl.next()
        }

        // Same ⋮ as the photo screen: stays put, counter-rotates, opens actionsMenu.
        KButton {
            id: cameraMoreButton
            objectName: "cameraMoreButton"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.tapTarget
            height: Theme.tapTarget
            variant: "icon"
            overPhoto: true
            iconSource: "qrc:/icons/material/more_vert.svg"
            rotation: captureControls.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: captureControls.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
            onClicked: {
                if (typeof actionsMenu === "undefined" || !actionsMenu)
                    return
                actionsMenu.context = "camera"
                actionsMenu.forceOpenFrom(cameraMoreButton)
            }
        }
    }

    RowLayout {
        anchors.right: parent.right
        anchors.top: topBar.bottom
        anchors.rightMargin: Theme.space3
        visible: !captureControls.landscape && SettingsManager && SettingsManager.usePreview
        spacing: Theme.space2
        z: 2
        Switch {
            id: previewControl
            objectName: "cameraPreviewSwitch"
            checked: captureControlsPreview
            onPositionChanged: captureControlsPreview = position
        }
        Text {
            text: qsTr("Preview")
            color: Theme.photoInk
            font.pixelSize: Theme.fontCaption
            Layout.alignment: Qt.AlignVCenter
        }
    }

    // Portrait bottom band over the picture
    Item {
        id: bottomBand
        visible: !captureControls.landscape
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        z: 2
        height: bottomBandColumn.implicitHeight + captureControls.bandPadAboveTag
                + systemBarsInsets.bottom

        // Solid chrome when the viewfinder sits clear of the band. When it overlaps,
        // only a soft bottom gradient — the saved crop is the whole frame, so no
        // dimming over the live preview.
        Rectangle {
            anchors.fill: parent
            visible: !captureControls.viewfinderUnderShutter
            color: Theme.photoChrome
        }
        Rectangle {
            anchors.fill: parent
            visible: captureControls.viewfinderUnderShutter
            gradient: Gradient {
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.4; color: "transparent" }
                GradientStop {
                    position: 1.0
                    color: Qt.alpha(Theme.photoChrome, captureControls.bandOpacity)
                }
            }
        }

        ColumnLayout {
            id: bottomBandColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: captureControls.bandPadAboveTag
            anchors.leftMargin: Theme.space6
            anchors.rightMargin: Theme.space6
            spacing: Theme.space3

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space4

                Item {
                    Layout.preferredWidth: captureControls.lastPhotoSize
                    Layout.preferredHeight: captureControls.lastPhotoSize
                    LastPhotoTile {
                        anchors.centerIn: parent
                        thumbnail: captureControls.lastPhotoThumbnail
                        count: captureControls.photoSetCount
                        tileSize: captureControls.lastPhotoSize
                        contentRotation: captureControls.iconRotation
                        importLocked: captureControls.captureBusy
                        objectNameValue: captureControls.landscape ? "" : "cameraLastPhotoTile"
                        onTapped: {
                            if (captureControls.captureBusy)
                                return
                            captureControls.cancelCountdown()
                            captureControls.annotateSelected()
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                ShutterButton {
                    Layout.alignment: Qt.AlignHCenter
                    objectNameValue: captureControls.landscape ? "" : "cameraShutter"
                    outerSize: captureControls.shutterOuter
                    innerSize: captureControls.shutterInner
                    ringWidth: captureControls.shutterRing
                    capturing: captureControls.shutterCapturing
                    locked: captureControls.captureBusy
                    onTapped: captureControls.onShutterClicked()
                }

                Item { Layout.fillWidth: true }

                Item {
                    id: switchCameraSlot
                    Layout.preferredWidth: captureControls.lastPhotoSize
                    Layout.preferredHeight: captureControls.lastPhotoSize
                    SwitchCameraButton {
                        id: cameraSwitchButton
                        objectName: captureControls.landscape ? "" : "cameraSwitchButton"
                        anchors.centerIn: parent
                        camera: captureSession ? captureSession.camera : null
                        choicesOverride: captureControls.switchCameraChoicesOverride
                        quality: captureControls.cameraQuality
                        aspect: captureControls.aspect
                        rotation: captureControls.iconRotation
                        onSwitched: captureControls.cameraSwitched()
                        Behavior on rotation {
                            RotationAnimation {
                                duration: captureControls.iconRotateMs
                                direction: RotationAnimation.Shortest
                            }
                        }
                    }
                }
            }

            // Caption size, elide/wrap inside the band. When the band is a soft gradient
            // (16:9 / Full under the shutter), opaque chrome behind the line keeps it
            // off the picture; solid bands already paint Theme.photoChrome.
            Text {
                id: offlineHint
                objectName: "cameraOfflineHint"
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignHCenter
                // Accurate for the build and the active pack: a cloud pack sends photos for
                // recognition; without a way to send (AppFeatures.sending) nothing else leaves.
                text: {
                    const active = (typeof packManager !== "undefined" && packManager) ? packManager.active : null
                    if (active && active.cloud && active.cloud.host)
                        return qsTr("This pack recognises online · photos go to %1").arg(active.cloud.host)
                    if (typeof AppFeatures !== "undefined" && AppFeatures && AppFeatures.sending)
                        return qsTr("Works offline · nothing leaves this device until you send")
                    return qsTr("Works offline · your photos stay on this device")
                }
                color: Theme.photoInk2
                font.pixelSize: Theme.fontCaption
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                wrapMode: Text.WordWrap
                maximumLineCount: 2

                Rectangle {
                    z: -1
                    visible: captureControls.viewfinderUnderShutter
                    anchors.fill: parent
                    anchors.leftMargin: -Theme.space6
                    anchors.rightMargin: -Theme.space6
                    anchors.topMargin: -Theme.space1
                    anchors.bottomMargin: -Theme.space1
                    color: Theme.photoChrome
                }
            }
        }
    }

    // Portrait four-dots: above and slightly right of the switch-camera button
    // (centre x ≈ width − 28; centre y ≈ 44 above the switch backing top).
    FourDotsButton {
        id: portraitFourDots
        z: 7
        contentRotation: captureControls.iconRotation
        dotsVisible: !captureControls.landscape && !quickStrip.open
                     && !captureControls.ratioPillOpen
        x: captureControls.width - 28 - width / 2
        // Above the switch-camera button. The geometry it depends on is named so the binding
        // re-evaluates once the band and its row have their final layout.
        y: {
            const deps = bottomBand.y + bottomBand.height + switchCameraSlot.y
                       + switchCameraSlot.parent.y + captureControls.height
            const switchTop = switchCameraSlot.mapToItem(captureControls, 0, 0).y
            return deps === deps ? switchTop - 44 - height / 2 : 0
        }
        onTapped: quickStrip.openStrip()
    }

    // Landscape left chrome column (pack only) — desktop wide window.
    Item {
        id: leftRail
        objectName: "cameraLeftRail"
        visible: captureControls.landscape
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.leftMargin: systemBarsInsets.left
        width: captureControls.chromeColumnWidth
        z: 2

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -systemBarsInsets.left
            width: parent.width + systemBarsInsets.left
            visible: captureControls.chromeOpacity >= 1.0
            color: Theme.photoChrome
        }
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -systemBarsInsets.left
            width: parent.width + systemBarsInsets.left
            visible: captureControls.chromeOpacity < 1.0
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: Qt.alpha(Theme.photoChrome, captureControls.bandOpacity) }
                GradientStop { position: 0.6; color: "transparent" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            // Clear the status bar across the top in landscape.
            anchors.topMargin: systemBarsInsets.top + Theme.space2
            anchors.bottomMargin: systemBarsInsets.bottom + Theme.space2
            spacing: Theme.space2

            PackChip {
                id: landscapePackChip
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: implicitWidth
                Layout.preferredHeight: implicitHeight
                maxTextWidth: Math.min(parent.width - 4, 56) - Theme.space3 * 2
                contentRotation: 0
                objectNameValue: captureControls.landscape ? "cameraPackChip" : ""
                label: captureControls.packChipLabel
                onTapped: packPicker.openFrom(landscapePackChip)
            }
            KButton {
                id: cameraMoreButtonLandscape
                objectName: "cameraMoreButton"
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: Theme.tapTarget
                Layout.preferredHeight: Theme.tapTarget
                variant: "icon"
                overPhoto: true
                iconSource: "qrc:/icons/material/more_vert.svg"
                onClicked: {
                    if (typeof actionsMenu === "undefined" || !actionsMenu)
                        return
                    actionsMenu.context = "camera"
                    actionsMenu.forceOpenFrom(cameraMoreButtonLandscape)
                }
            }
            Item { Layout.fillHeight: true }
        }
    }

    // Landscape right shutter column: four-dots+switch at top, shutter, last-photo.
    Item {
        id: rightRail
        objectName: "cameraRightRail"
        visible: captureControls.landscape
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.rightMargin: systemBarsInsets.right
        width: captureControls.shutterColumnWidth
        z: 2

        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            anchors.rightMargin: -systemBarsInsets.right
            width: parent.width + systemBarsInsets.right
            visible: !captureControls.viewfinderUnderShutter
            color: Theme.photoChrome
            opacity: captureControls.chromeOpacity
        }
        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            anchors.rightMargin: -systemBarsInsets.right
            width: parent.width + systemBarsInsets.right
            visible: captureControls.viewfinderUnderShutter
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.4; color: "transparent" }
                GradientStop {
                    position: 1.0
                    color: Qt.alpha(Theme.photoChrome, captureControls.bandOpacity)
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.space2
            anchors.rightMargin: Theme.space2
            // Keep the first controls clear of the status bar across the top.
            anchors.topMargin: systemBarsInsets.top + Theme.space2
            anchors.bottomMargin: systemBarsInsets.bottom + Theme.space2
            spacing: Theme.space3

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.space2
                FourDotsButton {
                    dotsVisible: captureControls.landscape && !quickStrip.open
                                 && !captureControls.ratioPillOpen
                    contentRotation: captureControls.iconRotation
                    onTapped: quickStrip.openStrip()
                }
                SwitchCameraButton {
                    objectName: captureControls.landscape ? "cameraSwitchButton" : ""
                    camera: captureSession ? captureSession.camera : null
                    choicesOverride: captureControls.switchCameraChoicesOverride
                    quality: captureControls.cameraQuality
                    aspect: captureControls.aspect
                    rotation: captureControls.iconRotation
                    onSwitched: captureControls.cameraSwitched()
                    Behavior on rotation {
                        RotationAnimation {
                            duration: captureControls.iconRotateMs
                            direction: RotationAnimation.Shortest
                        }
                    }
                }
            }
            ShutterButton {
                Layout.alignment: Qt.AlignHCenter
                objectNameValue: captureControls.landscape ? "cameraShutter" : ""
                outerSize: captureControls.shutterOuter
                innerSize: captureControls.shutterInner
                ringWidth: captureControls.shutterRing
                capturing: captureControls.shutterCapturing
                locked: captureControls.captureBusy
                onTapped: captureControls.onShutterClicked()
            }
            LastPhotoTile {
                Layout.alignment: Qt.AlignHCenter
                thumbnail: captureControls.lastPhotoThumbnail
                count: captureControls.photoSetCount
                tileSize: captureControls.lastPhotoSize
                contentRotation: captureControls.iconRotation
                importLocked: captureControls.captureBusy
                objectNameValue: captureControls.landscape ? "cameraLastPhotoTile" : ""
                onTapped: {
                    if (captureControls.captureBusy)
                        return
                    captureControls.cancelCountdown()
                    captureControls.annotateSelected()
                }
            }

            Item { Layout.fillHeight: true }
        }
    }

    // Position the shared quick strip: portrait above shutter row; landscape beside right rail.
    Binding {
        target: quickStrip
        property: "x"
        value: captureControls.landscape
               ? (rightRail.x - Theme.space2 - quickStrip.stripThickness)
               : Theme.space3
    }
    Binding {
        target: quickStrip
        property: "y"
        value: captureControls.landscape
               ? (systemBarsInsets.top + Theme.space2)
               : (bottomBand.y - Theme.space2 - quickStrip.stripThickness)
    }
    Binding {
        target: quickStrip
        property: "width"
        value: captureControls.landscape
               ? quickStrip.stripThickness
               : Math.max(0, captureControls.width - Theme.space3 * 2)
    }
    Binding {
        target: quickStrip
        property: "height"
        value: captureControls.landscape
               ? Math.max(0, captureControls.height - systemBarsInsets.top
                          - systemBarsInsets.bottom - Theme.space2 * 2)
               : quickStrip.stripThickness
    }
    Binding {
        target: quickStrip
        property: "z"
        value: 8
    }

    // Tap outside the pill closes it.
    MouseArea {
        anchors.fill: parent
        visible: captureControls.ratioPillOpen
        z: 5
        onClicked: {
            captureControls.ratioPillOpen = false
            if (captureControls.openedRatioFromStrip) {
                captureControls.openedRatioFromStrip = false
                quickStrip.openStrip()
            }
        }
    }

    // Aspect picker pill — same slot as the quick strip when opened from it.
    Rectangle {
        id: ratioPill
        objectName: "cameraRatioPill"
        visible: captureControls.ratioPillOpen
        z: 9
        color: Qt.alpha(Theme.photoChrome, 0.8)
        radius: height / 2
        readonly property int optionWidth: 48
        readonly property int optionHeight: captureControls.landscape ? 44 : 40
        readonly property int pillPad: Theme.space2
        readonly property int optionCount: 4
        readonly property int pillHeight: 40
        readonly property var options: captureControls.landscape
                                       ? ["full", "1:1", "16:9", "4:3"]
                                       : ["4:3", "16:9", "1:1", "full"]

        width: captureControls.landscape
               ? optionWidth
               : optionWidth * optionCount + pillPad
        height: captureControls.landscape
                ? optionHeight * optionCount + pillPad
                : pillHeight

        x: captureControls.landscape
           ? (rightRail.x - Theme.space2 - width)
           : Math.max(Theme.space3, (captureControls.width - width) / 2)
        y: captureControls.landscape
           ? Math.max(systemBarsInsets.top + Theme.space2,
                      (captureControls.height - height) / 2)
           : (bottomBand.y - Theme.space2 - height)

        Row {
            visible: !captureControls.landscape
            anchors.centerIn: parent
            spacing: 0
            Repeater {
                model: ratioPill.options
                Item {
                    required property string modelData
                    objectName: captureControls.landscape
                               ? "" : ("cameraRatioOption_" + modelData.replace(":", "_"))
                    width: ratioPill.optionWidth
                    height: ratioPill.optionHeight
                    Text {
                        anchors.centerIn: parent
                        text: CameraFrame.displayLabel(parent.modelData)
                        color: CameraFrame.normalizeRatio(quickStrip.aspect) === parent.modelData
                               ? Theme.bracket : Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.ExtraBold
                        rotation: captureControls.iconRotation
                        Behavior on rotation {
                            RotationAnimation {
                                duration: captureControls.iconRotateMs
                                direction: RotationAnimation.Shortest
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        z: 1
                        onClicked: captureControls.setAspect(parent.modelData)
                    }
                }
            }
        }

        Column {
            visible: captureControls.landscape
            anchors.centerIn: parent
            spacing: 0
            Repeater {
                model: ratioPill.options
                Item {
                    required property string modelData
                    objectName: captureControls.landscape
                               ? ("cameraRatioOption_" + modelData.replace(":", "_")) : ""
                    width: ratioPill.optionWidth
                    height: ratioPill.optionHeight
                    Text {
                        anchors.centerIn: parent
                        text: CameraFrame.displayLabel(parent.modelData)
                        color: CameraFrame.normalizeRatio(quickStrip.aspect) === parent.modelData
                               ? Theme.bracket : Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.ExtraBold
                        rotation: captureControls.iconRotation
                        Behavior on rotation {
                            RotationAnimation {
                                duration: captureControls.iconRotateMs
                                direction: RotationAnimation.Shortest
                            }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        z: 1
                        onClicked: captureControls.setAspect(parent.modelData)
                    }
                }
            }
        }
    }

    RoundButton {
        id: annotation
        visible: false
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 25
        width: 56
        height: 56
        icon.source: "qrc:/icons/material/pen.svg"
        icon.color: Theme.ink
        onClicked: annotateSelected()
    }
}
