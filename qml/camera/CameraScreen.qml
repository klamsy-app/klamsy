import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import "cameraframe.js" as CameraFrame
import "../components/RotatedAnchor.js" as RotatedAnchor

Rectangle {
    id : cameraUI
    //clip: true
    anchors.fill : parent
    // Camera and photo screens always sit on photo chrome (both themes).
    color: Theme.photoChrome
    // The camera covers the screen behind it: take every tap its own controls leave free, so
    // none reaches what is hidden underneath. Declared first, so every control stays above it.
    MouseArea {
        anchors.fill: parent
    }
    property alias camera : captureSession.camera
    property string capturedImagePath
    property rect photoRect: Qt.rect(0, 0, 0, 0) // where the annotation screen shows the photo
    property var currentResolution: camera.cameraFormat.resolution
    // True once the viewfinder is up (active camera + a frame has been shown).
    readonly property bool previewRunning: state === "PhotoCapture"
                                           && camera && camera.active
                                           && videoOutput && videoOutput.width > 0
                                           && videoOutput.framesToWait <= 0
    // No camera to show: no device, or the camera reported an error (busy, failed to open).
    readonly property bool cameraUnavailable: !camera
                                              || camera.cameraDevice.description === ""
                                              || camera.error !== Camera.NoError
    onCameraUnavailableChanged: {
        if (cameraUnavailable && typeof mainWindow !== "undefined" && mainWindow
                && typeof mainWindow.startupReadinessChanged === "function")
            Qt.callLater(mainWindow.startupReadinessChanged)
    }
    readonly property bool landscape: width > height
    readonly property int chromeStrip: 64
    // Still freeze source: VideoOutput.grabToImage at the shutter press.
    property url captureFreezeSource: ""
    // Defer camera.stop() on PhotoAnnotate until thisCaptureFreezeReady (avoids blanking VideoOutput).
    property bool pendingAnnotateCameraStop: false
    // Physical hold angle (0/90/180/270) at the shutter press.
    property int captureHoldRotation: 0
    // THIS capture's freeze is painted and can cover the stage alone.
    readonly property bool thisCaptureFreezeReady: capturedStill.visible
                                                   && captureFreezeSource.toString() !== ""
                                                   && capturedStill.status === Image.Ready
    // After shutter, Main clears imageUrl; keep the live viewfinder under Finding until the freeze is Ready.
    readonly property bool keepViewfinderUnderlay: {
        if (thisCaptureFreezeReady)
            return false
        if (findingOverlay.visible)
            return true
        if (typeof mainWindow === "undefined" || !mainWindow)
            return false
        return mainWindow.captureHandoff || mainWindow.captureDetectPending
    }
    // Same strip end as the photo screen (mainWindow.viewStart when available).
    readonly property int viewStart: {
        if (typeof mainWindow !== "undefined" && mainWindow && mainWindow.viewStart > 0)
            return mainWindow.viewStart
        if (landscape)
            return (typeof systemBarsInsets !== "undefined" ? systemBarsInsets.left : 0) + chromeStrip
        return (typeof systemBarsInsets !== "undefined" ? systemBarsInsets.top : 0) + chromeStrip
    }
    readonly property string aspect: stillControls.aspect || "4:3"
    // Same CameraFrame inputs as Main.photoFrame (viewStart / window / landscape flag).
    readonly property var viewfinderFrame: CameraFrame.frameRect(
                                              aspect, width, height, viewStart, landscape)
    readonly property rect mediaStageRect: Qt.rect(cameraRectangle.x, cameraRectangle.y,
                                                   cameraRectangle.width, cameraRectangle.height)
    readonly property var permissionDeniedPopup: cameraPermissionDeniedPopup

    property string layoutLogKey: ""
    function logViewfinderLayout(reason) {
        const insets = (typeof systemBarsInsets !== "undefined" && systemBarsInsets)
                       ? systemBarsInsets : null
        const il = insets ? insets.left : 0
        const it = insets ? insets.top : 0
        const ir = insets ? insets.right : 0
        const ib = insets ? insets.bottom : 0
        const vf = viewfinderFrame
        if (!vf) // still being created
            return
        const key = [width, height, il, it, ir, ib, viewStart, aspect,
                     vf.x, vf.y, vf.width, vf.height].join("|")
        if (key === layoutLogKey)
            return
        layoutLogKey = key
        console.log("Layout:", reason,
                    "win", Math.round(width) + "x" + Math.round(height),
                    "insets l/t/r/b", il, it, ir, ib,
                    "cutoutLeft", il,
                    "viewStart", viewStart,
                    "viewfinder", Math.round(vf.x) + "," + Math.round(vf.y)
                    + " " + Math.round(vf.width) + "x" + Math.round(vf.height),
                    "aspect", aspect)
    }
    onWidthChanged: logViewfinderLayout("cameraWin")
    onHeightChanged: logViewfinderLayout("cameraWin")
    onViewfinderFrameChanged: logViewfinderLayout("viewfinder")
    onViewStartChanged: logViewfinderLayout("viewStart")
    Connections {
        target: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
        ignoreUnknownSignals: true
        function onInsetsChanged() { cameraUI.logViewfinderLayout("insets") }
    }

    signal cameraActiveChanged(bool active)
    signal qmlCapturedImageSavedSignal(string imagePath)

    function applyCaptureQuality(qualityName) {
        if (!camera)
            return
        const quality = qualityName || "High"
        const frameAspect = cameraUI.aspect || "4:3"
        console.log("Supported Resolutions for quality:", quality, "aspect:", frameAspect)
        const resolution = cameraController.getCameraResolutionForQuality(
                               camera, quality, frameAspect)
        console.log("chosen resolution ", resolution)
        if (resolution.width !== -1 && resolution.height !== -1) {
            // Preview format matches the viewfinder aspect so PreserveAspectCrop shows the
            // same field of view that the sink-frame crop keeps in the file.
            const format = cameraController.getCameraFormat(camera, resolution)
            if (format && format.resolution.width > 0) {
                camera.cameraFormat = format
                console.log("camera format resolution:", camera.cameraFormat.resolution)
            }
        }
    }

    onAspectChanged: {
        if (camera && cameraUI.state === "PhotoCapture")
            applyCaptureQuality(stillControls.cameraQuality)
    }

    states: [
        // Silent boot state: camera stopped until permission finishes, then PhotoCapture.
        // Registration is RegistrationDialog (not a CameraScreen state).
        State {
            name: "Startup"
            StateChangeScript {
                script: {
                    console.log("New state Startup, camera stopped");
                    camera.stop()
                    // Keep the Java onCreate portrait lock through boot into PhotoCapture.
                    if (typeof deviceOrientation !== "undefined" && deviceOrientation)
                        deviceOrientation.setPortraitScreen(true)
                }
            }
        },
        State {
            name: "CameraScreenUnused"
            StateChangeScript {
                script: {
                    camera.stop()
                    console.log("New state CameraScreenUnused, camera stopped");
                    if (typeof deviceOrientation !== "undefined" && deviceOrientation)
                        deviceOrientation.setPortraitScreen(false)
                }
            }
        },
        State {
            name: "PhotoCapture"
            StateChangeScript {
                script: {
                    cameraUI.applyCaptureQuality(stillControls.cameraQuality)
                    cameraUI.pendingAnnotateCameraStop = false
                    camera.start()
                    capturedStill.visible = false
                    captureFreezeSource = ""
                    freezePendingSource = ""
                    freezePreload.source = ""
                    console.log("New state PhotoCapture, camera start");
                    cameraUI.visible = true
                    stillControls.closeQuickStrip()
                    if (typeof deviceOrientation !== "undefined" && deviceOrientation)
                        deviceOrientation.setPortraitScreen(true)
                }
            }
        },
        State {
            name: "PhotoPreview"
            StateChangeScript {
                script: {
                    console.log("New state PhotoPreview, camera stop");
                    photoPreview.preview.visible = true;
                    // capturedStill stays up until the annotate image is Ready.
                    if (typeof deviceOrientation !== "undefined" && deviceOrientation)
                        deviceOrientation.setPortraitScreen(false)
                }
            }
        },
        State {
            name: "PhotoAnnotate"
            StateChangeScript {
                script: {
                    // Stop only once THIS capture's freeze covers the stage; until then the live
                    // VideoOutput is the only thing drawn under Finding.
                    // Outside a capture (gallery, last-photo tile, session restore, Back) no
                    // freeze will come, so stop at once.
                    if (cameraUI.thisCaptureFreezeReady || !cameraUI.captureInFlight()) {
                        cameraUI.pendingAnnotateCameraStop = false
                        camera.stop()
                    } else {
                        cameraUI.pendingAnnotateCameraStop = true
                    }
                    console.log("PhotoAnnotate StateChangeScript. sending ", capturedImagePath );
                    // Keep the frozen still visible until Main paints the capture (captureHandoff).
                    if (typeof deviceOrientation !== "undefined" && deviceOrientation)
                        deviceOrientation.setPortraitScreen(true)

                    var path = capturedImagePath
                    capturedImagePath = ""
                    // Defer the sync save so chrome can settle at the device angle first;
                    // a mid-tween freeze left icons at ~45° while this blocked the GUI thread.
                    if (path !== "") {
                        if (typeof mainWindow !== "undefined" && mainWindow
                                && typeof mainWindow.logCapture === "function")
                            mainWindow.logCapture("crop done")
                        Qt.callLater(function() {
                            qmlCapturedImageSavedSignal(path)
                        })
                    }
                }
            }
        }
    ]

    Component.onCompleted: {
        cameraController.imageCropped.connect(onImageCropped)
        cameraController.previewFrameSaved.connect(onPreviewFrameSaved)
        permissionsManager.checkAndRequestPermissionFinished.connect(onStartupPermissionFinished)
        permissionsManager.checkAndRequestPermission()
    }

    property string deniedPermissionKind: ""

    function showPermissionDenied(kind) {
        deniedPermissionKind = kind || "camera"
        cameraPermissionDeniedPopup.open()
    }

    function restartCameraSession() {
        console.log("Capture: restart camera session")
        camera.stop()
        camera.start()
    }

    // True once this shutter press has entered the sink/save pipeline; extra taps are no-ops.
    property bool capturePipelineActive: false

    // Shutter: copy the live sink frame now, grab the on-screen VideoOutput for the freeze
    // and orientation match, save the oriented+cropped JPEG, then continue from jpeg saved.
    function captureFromViewfinder() {
        // Locked: a second press must not re-arm sink/save or clear the in-flight capture.
        // Main has already begun this press's timeline, so undo that and leave the earlier
        // save alone.
        if (capturePipelineActive
                || (cameraController && cameraController.saveCaptureInProgress)) {
            console.log("Capture: earlier save still running, press dropped")
            abandonShutterPress()
            return
        }

        const active = !!(camera && camera.active)
        console.log("Capture: camera active", active)

        capturePipelineActive = true
        pendingAnnotateCameraStop = false
        findingOverlay.visible = true
        if (typeof mainWindow !== "undefined" && mainWindow)
            mainWindow.captureHandoff = true

        if (!cameraController.takeSinkFrameForCapture(videoOutput.videoSink, camera)) {
            console.log("Capture: no preview frame")
            handleCaptureFailure()
            return
        }

        const frame = cameraUI.viewfinderFrame
        const targetAspect = (frame.height > 0) ? (frame.width / frame.height) : 1.0

        const grabOk = videoOutput.grabToImage(function(result) {
            if (!cameraUI.capturePipelineActive)
                return
            if (result && result.url && result.url.toString() !== "") {
                setFreezeSourceWhenReady(result.url)
            } else {
                // Grab failed: clear any previous still so it cannot flash; live underlay holds.
                capturedStill.visible = false
                captureFreezeSource = ""
                freezePendingSource = ""
            }
            const grabImage = (result && result.image) ? result.image : null
            cameraController.saveCaptureFromTakenFrame(grabImage, targetAspect, 0)
        })
        if (!grabOk) {
            capturedStill.visible = false
            captureFreezeSource = ""
            freezePendingSource = ""
            cameraController.saveCaptureFromTakenFrame(null, targetAspect, 0)
        }
    }

    // Finding overlay only (freeze comes from captureFromViewfinder grab).
    function beginShutterFinding() {
        captureHoldRotation = (typeof deviceOrientation !== "undefined" && deviceOrientation)
                              ? deviceOrientation.rotation : 0
        pendingAnnotateCameraStop = false
        findingOverlay.visible = true
        if (typeof mainWindow !== "undefined" && mainWindow)
            mainWindow.captureHandoff = true
    }

    // Swap freeze source only once the next Image is Ready (no black frame / no prior photo).
    property url freezePendingSource: ""
    function setFreezeSourceWhenReady(url) {
        if (!url || url.toString() === "")
            return
        const current = captureFreezeSource ? captureFreezeSource.toString() : ""
        if (current === "" || !capturedStill.visible
                || capturedStill.status !== Image.Ready) {
            captureFreezeSource = url
            capturedStill.visible = true
            freezePendingSource = ""
            return
        }
        if (current === url.toString()) {
            capturedStill.visible = true
            freezePendingSource = ""
            return
        }
        freezePendingSource = url
        freezePreload.source = url
    }

    function showCapturePreviewUi() {
        // Only reveal the freeze when it points at this capture's preview (or a fresh frame).
        if (captureFreezeSource && captureFreezeSource.toString() !== "")
            capturedStill.visible = true
        findingOverlay.visible = true
        if (typeof mainWindow !== "undefined" && mainWindow) {
            mainWindow.captureHandoff = true
            if (typeof mainWindow.logCapture === "function")
                mainWindow.logCapture("preview shown")
        }
        cameraUI.stopCameraIfAnnotateFreezeReady()
    }

    function stopCameraIfAnnotateFreezeReady() {
        if (!pendingAnnotateCameraStop || !thisCaptureFreezeReady)
            return
        // A deferred stop from annotate handoff must never run after PhotoCapture's start().
        if (cameraUI.state !== "PhotoAnnotate") {
            pendingAnnotateCameraStop = false
            return
        }
        pendingAnnotateCameraStop = false
        camera.stop()
    }

    function applySavedCapturePath(path) {
        currentResolution = camera.cameraFormat.resolution

        const frame = cameraUI.viewfinderFrame
        const targetAspect = (frame.height > 0) ? (frame.width / frame.height) : 1.0
        // The saved frame matches the portrait-locked screen; the hold angle taken at the press
        // turns a sideways shot into an upright landscape photo before the aspect crop.
        console.log("Rotation: applySavedCapturePath deviceRotation", captureHoldRotation, path)
        cameraController.cropImageToAspect(path, targetAspect, captureHoldRotation)
    }

    function showCaptureFailedMessage() {
        if (typeof mainWindow !== "undefined" && mainWindow
                && typeof mainWindow.showMessageWithTimer === "function")
            mainWindow.showMessageWithTimer(qsTr("Could not take the photo. Try again."), 16)
    }

    // A shutter press is still being handled: crop, freeze or recognition not done.
    function captureInFlight() {
        if (capturePipelineActive)
            return true
        return typeof mainWindow !== "undefined" && mainWindow
                && (mainWindow.captureHandoff || mainWindow.captureDetectPending)
    }

    // Drop the capture in flight (failure, or Retake on the preview screen): unlock the
    // shutter and clear Finding.
    function dropCurrentCapture() {
        capturedImagePath = ""
        capturePipelineActive = false
        abandonShutterPress()
    }

    // Undo what a shutter press began in Main (flags, Finding, cleared photo) without
    // touching the capture pipeline state here.
    function abandonShutterPress() {
        if (typeof mainWindow !== "undefined" && mainWindow
                && typeof mainWindow.clearCaptureHandoffFlags === "function") {
            mainWindow.clearCaptureHandoffFlags()
            if (typeof mainWindow.stopProcessing === "function")
                mainWindow.stopProcessing()
            if (typeof mainWindow.showMessage === "function")
                mainWindow.showMessage("")
            if (typeof mainWindow.restorePhotoBeforeCapture === "function")
                mainWindow.restorePhotoBeforeCapture()
        } else {
            stillControls.endShutterCaptureFeedback()
            findingOverlay.visible = false
            clearCaptureStill()
        }
    }

    function handleCaptureFailure() {
        console.log("Capture: failure")
        dropCurrentCapture()
        if (cameraUI.state === "PhotoCapture")
            restartCameraSession()
        showCaptureFailedMessage()
    }

    function onPreviewFrameSaved(ok, path) {
        if (!ok || !path) {
            console.log("Capture: no preview frame")
            handleCaptureFailure()
            return
        }
        console.log("Capture: preview frame saved", path)
        if (typeof mainWindow !== "undefined" && mainWindow
                && typeof mainWindow.logCapture === "function")
            mainWindow.logCapture("jpeg saved")
        // Freeze stays the shutter grab; do not replace it with the saved JPEG.
        showCapturePreviewUi()
        applySavedCapturePath(path)
    }

    Connections {
        target: stillControls
        function onCaptureRequested() {
            cameraUI.captureFromViewfinder()
        }
    }

    function onStartupPermissionFinished(success, deniedKind) {
        if (cameraUI.state === "Startup") {
            if (!success) {
                deniedPermissionKind = deniedKind || "camera"
                cameraPermissionDeniedPopup.open()
            }
            SettingsManager.setUserLastLogin(new Date())
            SettingsManager.saveSettings()
            cameraUI.state = "PhotoCapture"
            return
        }
        if (success) {
            deniedPermissionKind = ""
            if (cameraUI.state === "PhotoCapture")
                camera.start()
        } else {
            deniedPermissionKind = deniedKind || "camera"
        }
    }

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state !== Qt.ApplicationActive)
                return
            if (cameraUI.state !== "PhotoCapture")
                return
            permissionsManager.recheckPermission()
        }
    }

    function clearCaptureStill() {
        capturedStill.visible = false
        // Keep Finding on the camera freeze until recognition finishes; Main clears via
        // endCaptureFinding when boxes (or zero results) are shown.
        if (typeof mainWindow === "undefined" || !mainWindow
                || !mainWindow.captureDetectPending)
            findingOverlay.visible = false
        captureFreezeSource = ""
        freezePendingSource = ""
        freezePreload.source = ""
        if (pendingAnnotateCameraStop && cameraUI.state === "PhotoAnnotate")
            camera.stop()
        pendingAnnotateCameraStop = false
    }

    function endCaptureFinding() {
        findingOverlay.visible = false
        stillControls.endShutterCaptureFeedback()
        capturePipelineActive = false
    }

    function onImageCropped(success, imageUrl) {
        if (success) {
            console.log("Cropped image available at:", imageUrl);
            capturedImagePath = imageUrl
            // Prefer the shutter grab freeze; fall back to the crop file if grab never painted.
            if (!captureFreezeSource || captureFreezeSource.toString() === "") {
                setFreezeSourceWhenReady(
                            imageUrl.indexOf("file:") === 0 ? imageUrl : ("file://" + imageUrl))
            }
            showCapturePreviewUi()

            console.log("preview = ", stillControls.captureControlsPreview);
            if (stillControls.captureControlsPreview) {
                cameraUI.state = "PhotoPreview"
            } else {
                cameraUI.state = "PhotoAnnotate"
            }
        } else {
            dropCurrentCapture()
            console.log("Image cropping failed.");
            showCaptureFailedMessage()
        }
    }

    // App-drawn rationale after the system permission dialog is denied (or photos denied).
    // The Android runtime permission dialog itself is a system window and stays portrait-locked.
    Popup {
        id: cameraPermissionDeniedPopup
        objectName: "cameraPermissionDeniedPopup"
        modal: true
        focus: true
        dim: true
        padding: 0
        property int openRotation: 0
        property real laidBoxX: 0
        property real laidBoxY: 0
        property real laidBoxW: 200
        property real laidBoxH: 200
        property real laidPanelW: 200
        property real laidPanelH: 200
        property real laidRotation: 0
        readonly property bool useTurnedLayout: openRotation !== 0
        readonly property int liveDeviceRotation: {
            if (typeof deviceOrientation === "undefined" || !deviceOrientation)
                return 0
            return RotatedAnchor.liveRotation(deviceOrientation)
        }

        x: useTurnedLayout ? 0 : (parent.width - width) / 2
        y: useTurnedLayout ? 0 : (parent.height - height) / 2
        width: useTurnedLayout ? (parent ? parent.width : 390) : parent.width / 1.5
        height: useTurnedLayout ? (parent ? parent.height : 844)
                                : Math.min(parent.height / 2.5, permissionColumn.implicitHeight + 48)

        Overlay.modal: Rectangle { color: Theme.photoScrim }

        function layoutTurned() {
            if (!parent || openRotation === 0) {
                laidRotation = 0
                return
            }
            const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
            const panelW = Math.min(parent.width / 1.5, 360)
            const panelH = Math.min(Math.max(180, permissionColumn.implicitHeight + 32), 320)
            const placed = RotatedAnchor.layout(parent.width, parent.height, openRotation,
                                                panelW, panelH, insets, Theme.space2, "centre", null)
            laidBoxX = placed.box.x
            laidBoxY = placed.box.y
            laidBoxW = placed.box.width
            laidBoxH = placed.box.height
            laidPanelW = placed.panel.width
            laidPanelH = placed.panel.height
            laidRotation = placed.rotation
        }

        onLiveDeviceRotationChanged: {
            if (!opened)
                return
            openRotation = liveDeviceRotation
            layoutTurned()
        }

        onAboutToShow: {
            openRotation = liveDeviceRotation
            layoutTurned()
            if (typeof mainWindow !== "undefined" && mainWindow
                    && typeof mainWindow.startupReadinessChanged === "function")
                mainWindow.startupReadinessChanged()
        }

        onWidthChanged: if (opened && useTurnedLayout) layoutTurned()
        onHeightChanged: if (opened && useTurnedLayout) layoutTurned()

        contentItem: Item {
            anchors.fill: parent
            Rectangle {
                id: permissionPanel
                color: Theme.surface
                radius: Theme.radiusSheet
                border.color: Theme.outline
                width: cameraPermissionDeniedPopup.useTurnedLayout
                       ? cameraPermissionDeniedPopup.laidPanelW
                       : parent.width
                height: cameraPermissionDeniedPopup.useTurnedLayout
                        ? cameraPermissionDeniedPopup.laidPanelH
                        : parent.height
                x: cameraPermissionDeniedPopup.useTurnedLayout
                   ? cameraPermissionDeniedPopup.laidBoxX
                     + cameraPermissionDeniedPopup.laidBoxW * 0.5
                     - width * 0.5
                   : 0
                y: cameraPermissionDeniedPopup.useTurnedLayout
                   ? cameraPermissionDeniedPopup.laidBoxY
                     + cameraPermissionDeniedPopup.laidBoxH * 0.5
                     - height * 0.5
                   : 0
                rotation: cameraPermissionDeniedPopup.laidRotation
                transformOrigin: Item.Center

                ColumnLayout {
                    id: permissionColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 12
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                        text: cameraUI.deniedPermissionKind === "photos"
                              ? qsTr("Photos permission is required to open pictures from the gallery. You can enable it in app settings.")
                              : qsTr("Camera permission is required to take photos. You can enable it in app settings.")
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 10
                        Button {
                            text: qsTr("Open settings")
                            onClicked: {
                                permissionsManager.openAppSettings()
                                cameraPermissionDeniedPopup.close()
                            }
                        }
                        Button {
                            text: qsTr("OK")
                            onClicked: cameraPermissionDeniedPopup.close()
                        }
                    }
                }
            }
        }
    }

    Rectangle
    {
        id: cameraRectangle
        objectName: "cameraMediaStage"
        x: cameraUI.viewfinderFrame.x
        y: cameraUI.viewfinderFrame.y
        width: cameraUI.viewfinderFrame.width
        height: cameraUI.viewfinderFrame.height
        // Stay up through annotate handoff: freeze, or live viewfinder until the freeze is Ready.
        visible: (cameraUI.state === "PhotoCapture") || (cameraUI.state === "PhotoPreview")
                 || capturedStill.visible || cameraUI.keepViewfinderUnderlay
        clip: true
        color: Theme.photoChrome
        z: 0

        CaptureSession {
            id: captureSession
            // Still JPEG comes from the viewfinder sink frame (not QImageCapture).
            camera: Camera {
                id: camera
                active: false

                Component.onCompleted: {
                    cameraUI.applyCaptureQuality(stillControls.cameraQuality)
                }
            }
            videoOutput: videoOutput
        }

         PhotoPreview {
            id : photoPreview
            anchors.fill : parent
            onClosed: cameraUI.state = "PhotoCapture"
            visible: (cameraUI.state === "PhotoPreview")
            focus: visible
            source: cameraUI.captureFreezeSource
        }

        VideoOutput {
            id: videoOutput
            // Live last frame until THIS capture's freeze is Ready (state may already be PhotoAnnotate).
            visible: (cameraUI.state === "PhotoCapture") || cameraUI.keepViewfinderUnderlay
            anchors.fill: parent
            fillMode: VideoOutput.PreserveAspectCrop

            // Qt 6.7 Android (QAndroidCamera::rotation) sets every frame's rotation to
            // sensor - device * sign, with device taken from QScreen::orientation
            // (Landscape = 270, InvertedPortrait = 180, InvertedLandscape = 90) and sign = -1 for
            // the back camera, +1 for the front one. QSGVideoNode draws the frame turned by
            // VideoOutput.orientation + frame rotation. The camera screen is portrait-locked, so
            // the device term only appears while QScreen::orientation lags behind the lock; this
            // orientation cancels it and the viewfinder keeps the sensor angle.
            readonly property int qtDeviceDegrees: {
                switch (Screen.orientation) {
                case Qt.LandscapeOrientation: return 270
                case Qt.InvertedPortraitOrientation: return 180
                case Qt.InvertedLandscapeOrientation: return 90
                default: return 0
                }
            }
            orientation: Qt.platform.os !== "android" ? 0
                         : frontCamera ? qtDeviceDegrees
                                       : (360 - qtDeviceDegrees) % 360
            onOrientationChanged: {
                console.log("Rotation: VideoOutput.orientation", orientation,
                            "qtDeviceDegrees", qtDeviceDegrees)
            }

            // Qt 6.7 Android mirrors a front-camera frame twice: once in sensor space
            // (QQuickVideoOutput reads the format's mirrored flag) and once on screen
            // (QSGVideoNode reads the frame's). When the frame turns by 90 or 270 degrees
            // (portrait), the pair adds up to a half turn, so the preview shows upside down
            // and not mirrored. A vertical flip turns that into the usual mirrored selfie.
            // The flip follows the camera whose frames are on screen: after a switch the last
            // frame of the previous camera stays up until the new one delivers, so the preview
            // is hidden and keeps its flip until a couple of new frames have arrived.
            readonly property bool frontCamera: camera.cameraDevice.position === CameraDevice.FrontFace
            readonly property bool portraitScreen: Screen.orientation === Qt.PortraitOrientation
                                                   || Screen.orientation === Qt.InvertedPortraitOrientation
            property bool shownFront: false // set from frames, never bound to frontCamera
            property int framesToWait: 0
            opacity: framesToWait > 0 ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 120 } }
            Connections {
                target: camera
                function onCameraDeviceChanged() { videoOutput.framesToWait = 2 }
            }
            Connections {
                target: videoOutput.videoSink
                function onVideoFrameChanged() {
                    if (videoOutput.framesToWait <= 0)
                        return
                    videoOutput.framesToWait -= 1
                    if (videoOutput.framesToWait === 0)
                        videoOutput.shownFront = videoOutput.frontCamera
                }
            }
            transform: Scale {
                origin.y: videoOutput.height / 2
                yScale: Qt.platform.os === "android" && videoOutput.shownFront
                        && videoOutput.portraitScreen ? -1 : 1
            }

            MouseArea {
                anchors.fill: parent;
            }

            PinchArea{
                id: pinch
                anchors.fill: parent
                enabled: true

                onPinchUpdated: (pinch)=> {
                                    if(pinch.scale >= camera.minimumZoomFactor && pinch.scale <= camera.maximumZoomFactor && pinch.angle/* Withoud "pinch.angle" pinch doesn't work*/)
                                    {
                                        camera.zoomTo(pinch.scale, 0.5)
                                    }
                                }
            }
            Component.onCompleted: {
                shownFront = frontCamera
                console.log("VideoOutput videoOutput sourceRect = ", videoOutput.sourceRect)
                console.log("VideoOutput videoOutput contentRect = ", videoOutput.contentRect)
                console.log("Rotation: VideoOutput.orientation", orientation,
                            "qtDeviceDegrees", qtDeviceDegrees)
            }
        }

        Connections {
            target: Screen
            function onOrientationChanged() {
                console.log("Rotation: Screen.orientation", Screen.orientation,
                            "primary", Screen.primaryOrientation)
            }
            function onPrimaryOrientationChanged() {
                console.log("Rotation: Screen.orientation", Screen.orientation,
                            "primary", Screen.primaryOrientation)
            }
        }

        // Sink frame rotation in the log, for service mode only
        Timer {
            readonly property int logIntervalMs: 1000
            interval: logIntervalMs
            repeat: true
            running: SettingsManager.serviceMode === true
                     && cameraUI.visible && cameraUI.state === "PhotoCapture"
            onTriggered: cameraController.logVideoSinkFrameRotation(videoOutput.videoSink)
        }

        // Hidden preload so the next freeze source can paint before we swap (no black frame).
        Image {
            id: freezePreload
            width: 1
            height: 1
            visible: false
            asynchronous: true
            onStatusChanged: {
                if (status !== Image.Ready)
                    return
                if (!cameraUI.freezePendingSource
                        || freezePreload.source.toString()
                           !== cameraUI.freezePendingSource.toString())
                    return
                cameraUI.captureFreezeSource = cameraUI.freezePendingSource
                cameraUI.freezePendingSource = ""
                capturedStill.visible = true
                cameraUI.stopCameraIfAnnotateFreezeReady()
            }
        }

        // Shutter freeze (VideoOutput.grabToImage) or later preview/file, until mainImage is Ready.
        // Same geometry as videoOutput; Stretch matches the already-cropped grab pixels.
        Image {
            id: capturedStill
            anchors.fill: parent
            fillMode: Image.Stretch
            source: cameraUI.captureFreezeSource
            visible: false
            asynchronous: true
            onStatusChanged: {
                if (status === Image.Ready)
                    cameraUI.stopCameraIfAnnotateFreezeReady()
            }
            MouseArea { anchors.fill: parent }
        }

        // Upright to the holder (counter-rotated like other chrome).
        Column {
            id: findingOverlay
            anchors.centerIn: parent
            spacing: Theme.space2
            visible: false
            z: 3
            rotation: {
                if (typeof deviceOrientation === "undefined" || !deviceOrientation)
                    return 0
                return -RotatedAnchor.liveRotation(deviceOrientation)
            }
            transformOrigin: Item.Center
            BusyIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 48
                height: 48
                running: findingOverlay.visible
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Finding things…")
                color: Theme.photoInk
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
            }
        }

        // Brief white flash over the viewfinder when the shutter fires.
        Rectangle {
            id: captureFlash
            anchors.fill: parent
            color: Theme.captureFlash
            opacity: 0
            z: 4
            visible: opacity > 0.01
            SequentialAnimation {
                id: captureFlashAnim
                NumberAnimation {
                    target: captureFlash
                    property: "opacity"
                    to: 1
                    duration: 40
                }
                NumberAnimation {
                    target: captureFlash
                    property: "opacity"
                    to: 0
                    duration: 180
                }
            }
        }
    }

    // Chrome above the viewfinder so the band and rails stay tappable.
    // Stay visible (disabled / sunk shutter) through annotate handoff until the photo
    // chrome can show — never a frame with neither camera nor photo controls.
    PhotoCaptureControls {
        id: stillControls
        captureSession: captureSession
        anchors.fill: parent
        z: 2
        visible: (cameraUI.state === "PhotoCapture")
                 || ((cameraUI.state === "PhotoAnnotate")
                     && typeof mainWindow !== "undefined" && mainWindow
                     && mainWindow.captureCameraOverlayActive)
        viewfinderRect: Qt.rect(cameraRectangle.x, cameraRectangle.y,
                                cameraRectangle.width, cameraRectangle.height)
        onCaptureFlashRequested: {
            captureFlash.opacity = 0
            captureFlashAnim.restart()
        }
        onAnnotateSelected: ()=> {
                                capturedImagePath = ""
                                cameraUI.state = "PhotoAnnotate"
                            }
        onQualityChanged: function(quality) {
            cameraUI.applyCaptureQuality(quality)
        }
        onCameraSwitched: cameraUI.applyCaptureQuality(stillControls.cameraQuality)
    }

    PhotoPreviewControls {
        id: previewControls
        captureSession: captureSession
        photoPreview: photoPreview
        anchors.fill: parent
        z: 2
        visible: (cameraUI.state === "PhotoPreview")
        onCaptureSelected: {
            cameraUI.dropCurrentCapture()
            cameraUI.state = "PhotoCapture"
        }
        onAnnotateSelected: cameraUI.state = "PhotoAnnotate"
    }
}
