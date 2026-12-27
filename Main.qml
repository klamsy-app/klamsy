import QtQuick
import QtQuick.Window
//import QtQuick.Controls 2.0
import QtQuick.Controls 2.15
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Shapes
//import Qt.labs.platform
import QtMultimedia
import Qt.labs.folderlistmodel 2.5
import QtCore

import AppTypes 1.0
import "qml/components"
import "qml/photo/lasso.js" as Lasso
import "qml/camera/cameraframe.js" as CameraFrame
import "qml/photo/annotationEdit.js" as AnnotationEdit
import "qml/photo/boxGesture.js" as BoxGesture
import "qml/components/RotatedAnchor.js" as RotatedAnchor


ApplicationWindow {
    id: mainWindow
    readonly property int fontSizeExtraSmall: Qt.application.font.pixelSize * 0.8

    // Properties to store the scaled image width and height
    property real scaledImageWidth: mainImage.paintedWidth // TODO - for really tiny pictures the scalled factor is 1 qml: 92.66666666666666 321.3333333333333 396 396 0 but the image is <width>259</width>\n  <height>194</height>
    property real scaledImageHeight: mainImage.paintedHeight

    // Properties to store the scale factor of the image width and height
    property real widthScaleFactor: scaledImageWidth / mainImage.sourceSize.width
    property real heightScaleFactor: scaledImageHeight / mainImage.sourceSize.height

    signal qmlSendCurrentImageToRecognize()
    //signal qmlSendButtonClickedSignal()
    signal qmlForceSendAnnotationToSave()
    signal qmlSaveCaptureButtonClickedSignal(string path)
    // recognizeIfMissing: false for session restore (never re-detect); true for new photos.
    signal qmlProcessFirstImage(string path, bool recognizeIfMissing);
    signal qmlSendImagesForProcessing(var imagesList, bool recognizeIfMissing)
    signal qmlImportXmlAnnotations(string path)
    signal qmlRemoveImage(string path)

    //signal qmlSendAnnotationsIfChangedSignal(var annotations)

    width: 460
    height: 640
    visible: true
    title: brandAppName + " - " + dataController.getVersion()

    // Camera and photo screens use photo chrome edge to edge, under the system bars too
    readonly property bool annotateBarShown: Theme.mascot
                                             && cameraScreen.state === "PhotoAnnotate"
                                             && mainImage.visible
    readonly property bool photoChromeShown: frame.cameraScreenVisible || photoTopChrome.visible
    readonly property bool photoAnnotateActive: cameraScreen.state === "PhotoAnnotate"
                                                && mainImage.visible
    readonly property bool photoLandscape: frame.width > frame.height
    readonly property int photoChromeStrip: 64
    readonly property int iconRotateMs: 250
    // Physical turn while the window stays portrait (Android phone). Desktop stays 0.
    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property bool photoChromeRotated: photoAnnotateActive && !photoLandscape
                                               && deviceRotation !== 0
    // Shared with the camera viewfinder: chrome strip ends here (status/left inset + 64).
    // Camera and annotate stages go edge-to-edge when photo chrome is shown, so this
    // matches window coordinates.
    readonly property int viewStart: photoLandscape
                                     ? systemBarsInsets.left + photoChromeStrip
                                     : systemBarsInsets.top + photoChromeStrip
    // Free band between top chrome and the thumbnail/icon stack (portrait phone).
    readonly property real photoFreeTop: viewStart
    readonly property real photoFreeBottom: {
        if (!photoAnnotateActive || photoLandscape)
            return frame.height
        if (photoBottomStack.height > 0)
            return photoBottomStack.y
        // Thumbs (50) + icon row (64) above the nav inset.
        return Math.max(viewStart, frame.height - systemBarsInsets.bottom - 50 - 64)
    }
    readonly property real photoFreeHeight: Math.max(0, photoFreeBottom - photoFreeTop)
    // Oriented pixel size for placement: autoTransform can disagree with sourceSize, so when
    // the painted aspect is swapped relative to sourceSize use the transposed dimensions.
    // Set by hand: the painted size follows the item's size, which follows these numbers, so a
    // binding on it would be a loop.
    property bool photoSidesSwapped: false
    readonly property int photoNaturalWidth: photoSide(mainImage.sourceSize.width,
                                                       mainImage.sourceSize.height, photoSidesSwapped)
    readonly property int photoNaturalHeight: photoSide(mainImage.sourceSize.height,
                                                        mainImage.sourceSize.width, photoSidesSwapped)

    function photoSide(own, other, swapped) {
        if (!(own > 0) || !(other > 0))
            return 0
        return swapped ? other : own
    }

    function updatePhotoSides() {
        const sw = mainImage.sourceSize.width
        const sh = mainImage.sourceSize.height
        photoSidesSwapped = sw > 0 && sh > 0 && mainImage.status === Image.Ready
                && mainImage.paintedWidth > 0 && mainImage.paintedHeight > 0
                && (mainImage.paintedWidth >= mainImage.paintedHeight) !== (sw >= sh)
    }

    Connections {
        target: mainImage
        function onStatusChanged() { mainWindow.updatePhotoSides() }
        function onSourceSizeChanged() { mainWindow.updatePhotoSides() }
        function onPaintedGeometryChanged() { mainWindow.updatePhotoSides() }
    }

    // Same frame maths as the camera viewfinder (cameraframe.js). When the phone is
    // turned 90/270 the photo item swaps width/height so a landscape shot fills the long side.
    readonly property var photoFrame: {
        if (!photoAnnotateActive)
            return { x: 0, y: 0, width: 0, height: 0 }
        if (photoChromeRotated && (deviceRotation === 90 || deviceRotation === 270)) {
            const freeW = frame.width
            const freeH = photoFreeHeight
            return {
                x: (freeW - freeH) / 2,
                y: photoFreeTop + (freeH - freeW) / 2,
                width: freeH,
                height: freeW
            }
        }
        const sw = mainWindow.photoNaturalWidth
        const sh = mainWindow.photoNaturalHeight
        if (!(sw > 0) || !(sh > 0))
            return CameraFrame.frameRect("4:3", frame.width, frame.height,
                                         viewStart, photoLandscape)
        return CameraFrame.frameRectForImage(sw, sh, frame.width, frame.height,
                                             viewStart, photoLandscape)
    }

    function resetPhotoZoomPan() {
        zoomScale = 1.0
        if (typeof zoomSlider !== "undefined" && zoomSlider)
            zoomSlider.value = 1.0
        // PinchHandler can keep an active gesture; drop it before snapping geometry.
        // Only touch enabled when a gesture is live, and restore the state binding after:
        // a plain assignment would replace imagePinch's PhotoAnnotate binding for good.
        const pinch = (typeof imagePinch !== "undefined") ? imagePinch : null
        const cancelPinch = !!(pinch && pinch.active)
        if (cancelPinch)
            pinch.enabled = false
        if (typeof mainImage === "undefined" || !mainImage) {
            if (cancelPinch)
                restoreImagePinchBinding()
            return
        }
        // Pan/pinch write plain values over x/y/scale on the image inside photoTurnHost;
        // snap back to the fitted host origin. Frame geometry and turn stay on the host.
        mainImage.x = 0
        mainImage.y = 0
        mainImage.scale = Qt.binding(function() { return zoomScale })
        if (cancelPinch)
            restoreImagePinchBinding()
    }

    function restoreImagePinchBinding() {
        imagePinch.enabled = Qt.binding(function() { return photoAnnotateActive })
    }

    // New imageUrl (strip switch, capture, open): always open fitted — never keep prior pan/zoom.
    onImageUrlChanged: {
        forgetSnap()
        refreshPhotoPack()
        resetPhotoZoomPan()
    }

    onDeviceRotationChanged: {
        if (photoAnnotateActive)
            resetPhotoZoomPan()
    }

    // One Layout: line per geometry change so device logs can compare insets / frames.
    property string layoutLogKey: ""
    function logPhotoLayout(reason) {
        const insets = (typeof systemBarsInsets !== "undefined" && systemBarsInsets)
                       ? systemBarsInsets : null
        const il = insets ? insets.left : 0
        const it = insets ? insets.top : 0
        const ir = insets ? insets.right : 0
        const ib = insets ? insets.bottom : 0
        const pf = photoFrame
        const key = [width, height, il, it, ir, ib, viewStart,
                     pf.x, pf.y, pf.width, pf.height,
                     photoAnnotateActive ? 1 : 0, deviceRotation].join("|")
        if (key === layoutLogKey)
            return
        layoutLogKey = key
        console.log("Layout:", reason,
                    "win", Math.round(width) + "x" + Math.round(height),
                    "insets l/t/r/b", il, it, ir, ib,
                    "cutoutLeft", il,
                    "viewStart", viewStart,
                    "photo", Math.round(pf.x) + "," + Math.round(pf.y)
                    + " " + Math.round(pf.width) + "x" + Math.round(pf.height),
                    "rot", deviceRotation)
    }
    onPhotoFrameChanged: logPhotoLayout("photoFrame")
    Connections {
        target: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
        ignoreUnknownSignals: true
        function onInsetsChanged() { mainWindow.logPhotoLayout("insets") }
    }
    color: photoChromeShown ? Theme.photoChrome : Theme.background
    // Material is the Android style: its controls and dialogs take the brand theme
    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Theme.primary
    Material.primary: Theme.primary
    Material.background: Theme.surface
    Material.foreground: Theme.ink
    // The native style of a computer ignores Material.theme. The system is asked for the app's
    // theme (see Theme.qml); where it cannot give it, the window's palette stands in
    StateGroup {
        states: State {
            when: Theme.dark !== (Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
            PropertyChanges {
                mainWindow.palette.window: Theme.background
                mainWindow.palette.windowText: Theme.ink
                mainWindow.palette.base: Theme.surface
                mainWindow.palette.text: Theme.ink
                mainWindow.palette.button: Theme.surface2
                mainWindow.palette.buttonText: Theme.ink
                mainWindow.palette.placeholderText: Theme.ink2
            }
        }
    }

    // Session restore must not run the detector on reopened photos.
    property bool restoreSkipDetect: false
    // Startup timing: ms since ApplicationWindow construction (phone log: Startup: … +ms).
    property double startupT0: Date.now()
    property bool startupLoggedQml: false
    property bool startupSplashReleaseArmed: false
    property bool startupLoggedSplashReleased: false
    property bool startupLoggedFirstFrame: false
    property bool startupLoggedFirstPhoto: false
    // Capture timeline: shutter → boxes (phone log: Capture: … +ms).
    property double captureT0: 0
    property bool captureHandoff: false
    property string captureHandoffPath: ""
    // True from capture process start until predictionsComputed paints the final boxes.
    property bool captureDetectPending: false
    property string findingMessage: qsTr("Finding things…")
    // Photo shown before the shutter; put back when this capture fails or is dropped.
    property bool captureRestorePending: false
    property string captureRestoreUrl: ""
    property var captureRestoreAnnotations: []

    function logStartup(step) {
        console.log("Startup: " + step + " +" + Math.round(Date.now() - startupT0))
    }

    function logCapture(step) {
        if (captureT0 <= 0)
            captureT0 = Date.now()
        console.log("Capture: " + step + " +" + Math.round(Date.now() - captureT0))
    }

    // True while the camera overlay still covers the photo chrome (freeze / Finding).
    // Safety: once the photo is ready and inference has finished, never keep the overlay
    // even if a leftover captureHandoff flag was not cleared.
    readonly property bool captureCameraOverlayActive: {
        if (!captureHandoff)
            return false
        if (photoAnnotateActive && !captureDetectPending
                && typeof mainImage !== "undefined" && mainImage
                && mainImage.status === Image.Ready
                && mainImage.paintedWidth > 0 && mainImage.paintedHeight > 0)
            return false
        return true
    }

    // Clears every capture-handoff flag and the camera freeze / Finding UI.
    // Call from every end path (boxes, zero results, failure, leave photo / camera).
    function clearCaptureHandoffFlags() {
        captureT0 = 0
        captureHandoff = false
        captureDetectPending = false
        captureHandoffPath = ""
        if (cameraScreen) {
            if (typeof cameraScreen.endCaptureFinding === "function")
                cameraScreen.endCaptureFinding()
            if (typeof cameraScreen.clearCaptureStill === "function")
                cameraScreen.clearCaptureStill()
        }
    }

    function beginCaptureTimeline() {
        // Locked: ignore a second shutter that slipped past the control guard.
        if (captureHandoff || captureDetectPending)
            return
        captureT0 = Date.now()
        captureHandoff = true
        captureHandoffPath = ""
        // Finding runs from shutter until predictions finish (one continuous overlay). A project
        // without a model searches nothing
        const searching = dataController.projectHasModel
        captureDetectPending = searching
        // While the person is asked about the photo nothing is being searched for yet
        const announce = searching && !(SettingsManager && SettingsManager.usePreview)
        captureRestoreUrl = imageUrl
        captureRestoreAnnotations = annotations
        captureRestorePending = true
        // Drop the previous annotate source immediately so it cannot flash during handoff.
        annotations = []
        if (typeof mainImage !== "undefined" && mainImage)
            mainImage.removeRectangles()
        imageUrl = ""
        if (announce) {
            startProcessing()
            showMessage(findingMessage)
        }
        // Freeze + sink JPEG are started from CameraScreen.captureFromViewfinder (same press).
        if (cameraScreen && typeof cameraScreen.beginShutterFinding === "function")
            cameraScreen.beginShutterFinding(announce)
        logCapture("shutter")
    }

    // The new capture is stored; the earlier photo is no longer needed as a fallback.
    function forgetPhotoBeforeCapture() {
        captureRestorePending = false
        captureRestoreUrl = ""
        captureRestoreAnnotations = []
    }

    // A capture failed or was dropped before its photo was stored: show the earlier photo
    // and its boxes again.
    function restorePhotoBeforeCapture() {
        if (!captureRestorePending)
            return
        const url = captureRestoreUrl
        const restored = captureRestoreAnnotations
        forgetPhotoBeforeCapture()
        imageUrl = url
        annotations = restored
        drawRectangles(annotations)
    }

    function endCaptureHandoffIfReady() {
        if (!captureHandoff)
            return
        if (mainImage.status !== Image.Ready || mainImage.paintedWidth <= 0
                || mainImage.paintedHeight <= 0)
            return
        // Wait for the final gallery path only — never drop the freeze on a temp crop load.
        if (captureHandoffPath === "" || String(imageUrl) !== String(captureHandoffPath))
            return
        logCapture("photo shown")
        if (!captureDetectPending) {
            // Nothing more is coming, as in a project without a model: unlock the shutter too
            clearCaptureHandoffFlags()
            return
        }
        captureHandoff = false
        if (cameraScreen)
            cameraScreen.clearCaptureStill()
    }

    // A recognition result (or failure) is for the capture in flight only when it names the
    // captured photo; before that photo is stored, any result is for an earlier photo.
    function recognitionIsForCapture() {
        if (!captureDetectPending)
            return true
        if (captureHandoffPath === "")
            return false
        return dataController.lastRecognitionWasFor(captureHandoffPath)
    }

    // Detection finished. If the captured photo is still loading, keep the freeze until it
    // paints (endCaptureHandoffIfReady / captureCameraOverlayActive end the handoff then).
    function finishCaptureDetection() {
        const photoLoading = typeof mainImage !== "undefined" && mainImage
                && (mainImage.status === Image.Loading
                    || (mainImage.status === Image.Ready
                        && (mainImage.paintedWidth <= 0 || mainImage.paintedHeight <= 0)))
        if (captureHandoff && photoLoading) {
            captureDetectPending = false
            if (cameraScreen && typeof cameraScreen.endCaptureFinding === "function")
                cameraScreen.endCaptureFinding()
            return
        }
        clearCaptureHandoffFlags()
    }

    // Leftover handoff after inference must not keep covering photo chrome.
    onCaptureCameraOverlayActiveChanged: {
        // Later: clearing here would change what the property is computed from while it is
        if (!captureCameraOverlayActive && captureHandoff && !captureDetectPending)
            Qt.callLater(clearCaptureHandoffFlags)
    }

    //property var imagesPredictionsData: [] // arrays of annotation arrays declared in C++ code for better binding between QML and C++
    property var annotations: []
    property bool predictionsChanged: false
    property string imageUrl: "images/start/placeholder.svg"
    property bool resizing: false
    // Annotate toolbar: when false, detection labels omit the confidence percent.
    // Session may store the flag as the string "true" / "false".
    property bool showConfidence: {
        const v = sessionSettings.value("showConfidence", true)
        return v === true || v === "true"
    }
    onShowConfidenceChanged: {
        sessionSettings.setValue("showConfidence", showConfidence)
        sessionSettings.sync()
    }

    // A box drawn around an object is pulled in to the object the model sees there
    property bool snapBoxes: {
        const v = sessionSettings.value("snapBoxes", false)
        return v === true || v === "true"
    }
    onSnapBoxesChanged: {
        sessionSettings.setValue("snapBoxes", snapBoxes)
        sessionSettings.sync()
    }
    // Off until turned on; asked once, with the first drawn box, unless already set
    property bool snapOfferDue: false

    function offerSnapOnce() {
        const saved = String(sessionSettings.value("snapBoxes", ""))
        const offered = String(sessionSettings.value("snapOffered", ""))
        if (saved !== "" || offered !== "")
            return
        sessionSettings.setValue("snapOffered", true)
        sessionSettings.sync()
        snapOfferDue = true
    }

    function answerSnapOffer(yes) {
        snapOfferDue = false
        snapBoxes = yes
        sessionSettings.setValue("snapBoxes", yes)
        sessionSettings.sync()
    }

    property int snapRequest: 0
    property var snapDrawn: null // the person's own box, in photo pixels, as a prediction has it
    property var snapTight: null // the box it was pulled in to; set while that can be undone

    function forgetSnap() {
        snapRequest += 1
        snapDrawn = null
        snapTight = null
    }

    function requestTightBox() {
        forgetSnap()
        if (!snapBoxes || !currentPrediction)
            return
        snapDrawn = { x: currentPrediction.x, y: currentPrediction.y,
                      width: currentPrediction.width, height: currentPrediction.height }
        dataController.findTightBox(imageUrl, snapDrawn.x, snapDrawn.y, snapDrawn.width,
                                    snapDrawn.height, snapRequest)
    }

    function applyTightBox(request, x, y, width, height) {
        if (request !== snapRequest || !snapDrawn)
            return
        const tight = { x: x, y: y, width: width, height: height }
        if (setBoxGeometry(snapDrawn, tight))
            snapTight = tight
    }

    function undoSnap() {
        if (snapDrawn && snapTight)
            setBoxGeometry(snapTight, snapDrawn)
        forgetSnap()
    }

    // How far, in photo pixels, two boxes may differ and still be the same box
    readonly property real sameBoxTolerance: 0.5

    function sameGeometry(a, b) {
        return Math.abs(a.x - b.x) < sameBoxTolerance && Math.abs(a.y - b.y) < sameBoxTolerance
                && Math.abs(a.width - b.width) < sameBoxTolerance
                && Math.abs(a.height - b.height) < sameBoxTolerance
    }

    // Moves the box that is exactly at from; a box since moved or resized by hand is not
    function setBoxGeometry(from, to) {
        const at = box => sameGeometry(box, from)
        if (selectedRectangle) {
            // Only the new box still waiting for its class; never one being edited
            if (selectedRectangle.classChosen || editingAnnotationIndex >= 0
                    || !currentPrediction || !at(currentPrediction))
                return false
            currentPrediction = Object.assign({}, currentPrediction, to)
            selectedRectangle.x = (to.x - to.width / 2) * widthScaleFactor
                    + (mainImage.width - scaledImageWidth) / 2
            selectedRectangle.y = (to.y - to.height / 2) * heightScaleFactor
                    + (mainImage.height - scaledImageHeight) / 2
            selectedRectangle.width = to.width * widthScaleFactor
            selectedRectangle.height = to.height * heightScaleFactor
            return true
        }
        const index = annotations.findIndex(at)
        if (index < 0)
            return false
        const moved = annotations.slice()
        moved[index] = Object.assign({}, moved[index], to)
        annotations = moved
        dismissUndo(imageUrl)
        dataController.insertOrUpdatePrediction(imageUrl, annotations)
        setPredictionsChanged(true)
        drawRectangles(annotations)
        return true
    }

    // Confirmed boxes on the open photo (title + photo-info sheet share this).
    // An in-progress new contour is not counted until it is committed; editing an
    // existing box keeps the same count (the overlay replaces its PredictionRectangle).
    readonly property int photoBoxCount: annotations ? annotations.length : 0
    // Same window as the centre Finding spinner (captureT0 + processing): never show a
    // previous photo's count while this capture is still recognising.
    readonly property bool photoFindingActive: captureDetectPending
                                              || (captureHandoff && captureT0 > 0)
                                              || (processing && captureT0 > 0)
    readonly property string photoFoundTitleText: {
        if (photoFindingActive)
            return findingMessage
        // Without a model nothing was searched for, so nothing was "found"
        if (!dataController.projectHasModel)
            return qsTr("Boxes: %1").arg(photoBoxCount)
        if (photoBoxCount === 1)
            return qsTr("Found 1 thing")
        return qsTr("Found %1 things").arg(photoBoxCount)
    }
    // What the header line names: the open project of one's own, else the model in use
    readonly property string workTitle: {
        const project = dataController.currentProjectName
        if (!project)
            return packManager.active.name || packManager.activeId || ""
        return dataController.projectHasModel ? project : qsTr("%1 · no model").arg(project)
    }
    readonly property string photoPackSubtitleText: {
        if (photoFindingActive)
            return workTitle
        const pack = workTitle
        const n = imageListView.model.count
        if (n < 1)
            return pack
        // Over a project's photos the handle above the strip says the place
        if (dataController.currentProject > 0 && !photoLandscape)
            return pack
        const position = qsTr("photo %1 of %2").arg(imageListView.currentIndex + 1).arg(n)
        return pack ? pack + " · " + position : position
    }

    // Settings properties
    property int timerInterval: 10

    // Declare the answer property, here we hold curent answer from C++
    property var answerSendImageToSave
    property var answerSendAnnotationToSave
    // message upon the image while processing
    property string message: ""
    property bool processing: false

    property var currentPrediction // current prediction based on current selection

    property Rectangle selectedRectangle : null
    // Index in annotations while an existing box is edited; -1 for a newly drawn (unconfirmed) box.
    property int editingAnnotationIndex: -1
    // Value copy of the annotation under edit, to find its slot again if the list changed meanwhile.
    property var editingOriginal: null

    // Touch (and desktop when forced): one finger draws a free-hand outline; mouse desktop keeps
    // the rectangle drag. Flip this in tests or the console to try the outline on desktop.
    property bool lassoDrawing: Qt.platform.os === "android" || Qt.platform.os === "ios"

    property int activeImageIndex: 0
    property var selectedImages: [] // Array to store selected image URLs

    // The opened photos survive Android killing the app in the background: saved when the app
    // leaves the foreground, reopened on the next start once the camera screen is reached.
    // Read and written with value()/setValue() + sync(): Settings properties are stored on a
    // delayed timer, which never fires once Android freezes the app in the background.
    Settings {
        id: sessionSettings
        category: "Session"
    }
    // Pack ids whose model notice the user closed (newline-separated; one id per line).
    Settings {
        id: packNoticeSettings
        category: "PackNotice"
        property string dismissedIds: ""
    }
    function packNoticeDismissed(packId) {
        if (!packId)
            return false
        const lines = packNoticeSettings.dismissedIds.split("\n")
        for (let i = 0; i < lines.length; ++i) {
            if (lines[i] === packId)
                return true
        }
        return false
    }
    function dismissPackNotice(packId) {
        if (!packId || packNoticeDismissed(packId))
            return
        const cur = packNoticeSettings.dismissedIds
        packNoticeSettings.dismissedIds = cur.length > 0 ? (cur + "\n" + packId) : packId
    }
    property bool sessionRestoreChecked: false

    // The project whose photos the strip holds; every project has a strip of its own
    property int stripProject: 0

    function stripKey(projectId) {
        return "openedImages_" + projectId
    }

    // The photos of the strip: those of the project, as the database has them. Only while no
    // project is open yet does the strip live in the settings
    function stripList() {
        if (stripProject > 0) {
            dataController.adoptSavedStrips()
            return dataController.photosOfProject()
        }
        try {
            return JSON.parse(sessionSettings.value(stripKey(0), "")
                              || sessionSettings.value("openedImages", "[]"))
        } catch (e) {
            console.log("Session: cannot read the saved list", e)
            return []
        }
    }

    // Puts away the strip of the project left and brings back the one of the project opened
    function showPhotosOfOpenProject() {
        if (dataController.currentProject === stripProject)
            return
        saveSession()
        stripProject = dataController.currentProject
        restoreSkipDetect = false
        clearCurrentOpenedImages()
        sessionSettings.sync()
        if (stripList().length > 0)
            restoreSession()
        else if (cameraScreen.state === "PhotoAnnotate")
            cameraScreen.state = "PhotoCapture"
    }

    function copyPhotos(paths, projectId, name) {
        endSelectionEdit()
        let problem = ""
        for (const path of paths)
            problem = dataController.copyPhotoToProject(path, projectId) || problem
        showMessageWithTimer(problem !== "" ? problem : qsTr("Copied to “%1”").arg(name))
    }

    function placeKey() {
        return "lastPhoto_" + stripProject
    }

    function rememberPlace() {
        if (imageListView.currentIndex >= 0 && imageListView.currentIndex < imageListView.model.count)
            sessionSettings.setValue(placeKey(), String(imageListView.model.get(imageListView.currentIndex).originalImage))
    }

    function saveSession() {
        var active = Math.max(0, imageListView.currentIndex);
        if (stripProject === 0)
            sessionSettings.setValue(stripKey(0), JSON.stringify(stripPaths()));
        sessionSettings.setValue("activeIndex", active);
        sessionSettings.sync();
        console.log("Session saved: project", stripProject, "active", active);
    }

    function restoreSession() {
        if (stripProject === 0)
            stripProject = dataController.currentProject;
        sessionSettings.sync();
        var list = stripList().slice();
        list = list.filter(function(path) { return dataController.imageFileExists(path); });
        if (stripProject === 0 && typeof dataController.orderImagePathsByCapture === "function")
            list = dataController.orderImagePathsByCapture(list);
        logStartup("session list read (" + list.length + ")");
        console.log("Session restore:", list.length, "images");
        if (list.length === 0) {
            return;
        }
        // The strip lists every photo at once. A photo's file is read when the photo is shown, and
        // its thumbnail when it scrolls into view, so that opening does not grow with the project.
        setStripFilter(0);
        // Read before the strip is filled again, which moves through its first photo
        const lastPlace = String(sessionSettings.value(placeKey(), ""));
        clearSelectionVisual();
        selectedImages = [];
        dataController.clearOpenedFilesAndPredictions();
        imageListView.model.clear();
        for (const path of list)
            imageListView.model.append({ "originalImage": path, "thumbnail": "" });
        const newest = list.length - 1;
        // Where the person stopped in this project, else the newest photo
        const left = list.indexOf(lastPlace);
        const place = left >= 0 ? left : newest;
        activeImageIndex = place;
        imageListView.currentIndex = place;
        cameraScreen.state = "PhotoAnnotate";
        mainImage.opacity = 1;
        // Restore shows what is stored (no boxes included) and never runs the detector
        restoreSkipDetect = true;
        updateAndProcessImage(list[place]);
        restoreSkipDetect = false;
        Qt.callLater(ensureThumbnailInView);
        logStartup("strip ready");
    }

    function showAllPhotos() {
        // A box left in edit mode is saved first, so that the list counts it
        endSelectionEdit()
        allPhotosPage.projectName = dataController.currentProjectName
        allPhotosPage.currentPath = stripPaths()[imageListView.currentIndex] || ""
        allPhotosPage.show(stripFilter)
    }

    // While a filter of All photos holds, the strip shows and steps through its photos only.
    // The model of the strip stays the whole project, which everything else works on
    property int stripFilter: 0
    property var filteredPaths: []
    property int stripCount: 0

    function setStripFilter(filter) {
        filteredPaths = filter > 0 ? dataController.photosOfFilter(filter) : []
        stripFilter = filteredPaths.length > 0 ? filter : 0
        stripCount = imageListView.model.count
    }

    function filteredStripName() {
        return [qsTr("All"), qsTr("No boxes"), qsTr("With boxes"), qsTr("Not sent")][stripFilter]
    }

    // A photo added ends the filter; a photo taken out leaves it, and its neighbour there opens
    function followStripFilter() {
        const count = imageListView.model.count
        const added = count > stripCount
        stripCount = count
        if (stripFilter === 0)
            return
        const there = {}
        for (const path of stripPaths())
            there[path] = true
        const place = Math.max(0, filteredPaths.indexOf(String(imageUrl)))
        const left = filteredPaths.filter(path => there[path])
        if (added || left.length === 0) {
            setStripFilter(0)
            return
        }
        filteredPaths = left
        const next = left[Math.min(place, left.length - 1)]
        Qt.callLater(() => {
            if (stripFilter !== 0 && filteredPaths.indexOf(String(imageUrl)) < 0)
                openListedPhoto(next)
        })
    }

    function stepInFilter(step) {
        const count = filteredPaths.length
        const at = filteredPaths.indexOf(String(imageUrl))
        openListedPhoto(filteredPaths[at < 0 ? 0 : (at + step + count) % count])
    }

    function openListedPhoto(path) {
        const index = stripPaths().indexOf(path)
        if (index < 0)
            return
        endSelectionEdit()
        imageListView.currentIndex = index
        activeImageIndex = index
        imageUrl = path
        updateAndProcessImage(path)
    }

    function ensureThumbnailInView() {
        if (!imageListView || imageListView.currentIndex < 0)
            return;
        if (typeof imageListView.positionViewAtIndex !== "function")
            return;
        imageListView.positionViewAtIndex(imageListView.currentIndex, ListView.Contain);
    }

    // A real first screen is up: the camera preview runs, a photo is shown, the
    // permission-denied popup is up (system permission dialog stays portrait), or there is no
    // usable camera (no device, busy, error), so nothing more will come.
    function startupScreenReady() {
        if (!cameraScreen)
            return false
        const previewReady = cameraScreen.previewRunning
        const photoReady = cameraScreen.state === "PhotoAnnotate"
                           && mainImage.status === Image.Ready
                           && mainImage.paintedWidth > 0
        const deniedShown = cameraScreen.permissionDeniedPopup
                            && cameraScreen.permissionDeniedPopup.visible
        const cameraMissing = cameraScreen.state === "PhotoCapture"
                              && cameraScreen.cameraUnavailable
        return previewReady || photoReady || deniedShown || cameraMissing
    }

    // Both startup covers re-check readiness together.
    function startupReadinessChanged() {
        releaseSystemSplashIfReady()
        hideQmlStartupSplashIfReady()
    }

    // Release the Android system splash on the first QML frame when the brand has the QML
    // splash (counter-rotated mole), which covers until the first screen is ready — the system
    // drawable cannot rotate with the device. Brands without the mascot keep the system splash
    // until that first screen is ready.
    function releaseSystemSplashIfReady() {
        if (startupSplashReleaseArmed)
            return
        if (!Theme.mascot && !startupScreenReady())
            return
        startupSplashReleaseArmed = true
        if (typeof startupSplash !== "undefined" && startupSplash)
            startupSplash.releaseAfterNextFrame(mainWindow)
        else
            onSystemSplashReleased()
    }

    function hideQmlStartupSplashIfReady() {
        if (!qmlStartupSplash.visible)
            return
        if (!startupScreenReady())
            return
        qmlStartupSplash.visible = false
    }

    function onSystemSplashReleased() {
        const photoReady = cameraScreen.state === "PhotoAnnotate"
                           && mainImage.status === Image.Ready
                           && mainImage.paintedWidth > 0
        if (!startupLoggedSplashReleased) {
            startupLoggedSplashReleased = true
            logStartup("system splash released")
        }
        if (!startupLoggedFirstFrame) {
            startupLoggedFirstFrame = true
            logStartup("first frame")
        }
        if (photoReady && !startupLoggedFirstPhoto) {
            startupLoggedFirstPhoto = true
            logStartup("first photo shown")
        }
    }

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state !== Qt.ApplicationActive) {
                // Keep an in-progress existing box before the process may be frozen/killed.
                endSelectionEdit()
                saveSession();
            }
        }
    }

    Connections {
        target: cameraScreen
        function onStateChanged() {
            if (cameraScreen.state === "PhotoCapture") {
                cameraScreen.photoRect = Qt.rect(
                            cameraScreen.mediaStageRect.x, cameraScreen.mediaStageRect.y,
                            cameraScreen.mediaStageRect.width, cameraScreen.mediaStageRect.height)
                // Tour only after the camera chrome (and its targets) are actually shown.
                Qt.callLater(function () { mascotTour.startIfNeeded() })
            }
            // System splash releases on first QML frame; QML splash hides once a real screen is up.
            if (cameraScreen.state === "PhotoCapture" || cameraScreen.state === "PhotoAnnotate") {
                Qt.callLater(releaseSystemSplashIfReady)
                Qt.callLater(hideQmlStartupSplashIfReady)
            }
            if (!sessionRestoreChecked && cameraScreen.state === "PhotoCapture") {
                sessionRestoreChecked = true;
                Qt.callLater(restoreSession);
            }
        }
    }

    // True when (x, y) in item lands on the painted photo, not on the letterbox around it
    function pointOnPhoto(item, x, y) {
        const p = item.mapToItem(mainImage, x, y)
        const left = (mainImage.width - mainImage.paintedWidth) / 2
        const top = (mainImage.height - mainImage.paintedHeight) / 2
        return p.x >= left && p.x <= left + mainImage.paintedWidth
            && p.y >= top && p.y <= top + mainImage.paintedHeight
    }

    // Clamp (x, y) in item space onto the painted photo (mainImage local coordinates).
    function clampPointOnPhoto(item, x, y) {
        const p = item.mapToItem(mainImage, x, y)
        const rect = Lasso.paintedRect(mainImage.width, mainImage.height,
                                       mainImage.paintedWidth, mainImage.paintedHeight)
        return Lasso.clampPoint(p.x, p.y, rect)
    }

    // Create / place the editable box and open the class picker — shared by rectangle drag and lasso.
    function openClassDialogForDrawnBox(boxX, boxY, boxW, boxH) {
        if (boxW <= 0 || boxH <= 0)
            return false

        // Replacing an existing-box edit: keep that box first. A drag overlay for this new box is reused.
        if (selectedRectangle && (editingAnnotationIndex >= 0 || selectedRectangle.classChosen))
            endSelectionEdit({ redraw: true })

        if (!selectedRectangle) {
            var component = Qt.createComponent("qml/photo/ResizableRectangle.qml");
            if (component.status !== Component.Ready) {
                console.log("ResizableRectangle is Not ready")
                return false
            }
            const packId = packManager ? packManager.activeId : ""
            const packInfo = (packId && packManager) ? packManager.packInfo(packId) : ({})
            selectedRectangle = component.createObject(mainImage, {
                classChosen: false,
                predictionClass: "0",
                names: names,
                pack: packInfo,
                showConfidence: mainWindow.showConfidence
            });
            selectedRectangle.mainImageScale = Qt.binding(function() { return mainImage.scale })
            selectedRectangle.mainImageWidth = Qt.binding(function() { return mainImage.width })
            selectedRectangle.mainImageHeight = Qt.binding(function() { return mainImage.height })
            selectedRectangle.mainImageX = Qt.binding(function() {
                return (mainImage.width - mainWindow.scaledImageWidth) / 2
            })
            selectedRectangle.scaledImageWidth = Qt.binding(function() { return mainWindow.scaledImageWidth })
            selectedRectangle.scaledImageHeight = Qt.binding(function() { return mainWindow.scaledImageHeight })
            selectedRectangle.widthScaleFactor = Qt.binding(function() { return mainWindow.widthScaleFactor })
            selectedRectangle.heightScaleFactor = Qt.binding(function() { return mainWindow.heightScaleFactor })
            wireResizableOverlay(selectedRectangle)
        }

        editingAnnotationIndex = -1
        editingOriginal = null
        selectedRectangle.classChosen = false
        selectedRectangle.predictionClass = "0"
        selectedRectangle.x = boxX;
        selectedRectangle.y = boxY;
        selectedRectangle.width = boxW;
        selectedRectangle.height = boxH;

        currentPrediction = {
            x: (selectedRectangle.x - (mainImage.width - scaledImageWidth) / 2 + selectedRectangle.width / 2) / widthScaleFactor,
            y: (selectedRectangle.y - (mainImage.height - scaledImageHeight) / 2 + selectedRectangle.height / 2) / heightScaleFactor,
            width: selectedRectangle.width / widthScaleFactor,
            height: selectedRectangle.height / heightScaleFactor,
            confidence: 1.0,
            class: "0"
        };

        clipItem.dismissDrawHint();
        dialog.open();
        return true;
    }

    function clearSelectionVisual() {
        if (selectedRectangle != null) {
            selectedRectangle.destroy()
            selectedRectangle = null
        }
        editingAnnotationIndex = -1
        editingOriginal = null
        currentPrediction = null
        clearLassoStroke()
    }

    // Slot of the box under edit in the current annotations list: -1 for a new box, or when the
    // original object is no longer in the list (then a kept box is appended).
    function resolvedEditingIndex() {
        if (editingAnnotationIndex < 0)
            return -1
        if (!editingOriginal)
            return editingAnnotationIndex
        const same = function(a) {
            return AnnotationEdit.sameBox(a, editingOriginal)
                    && Number(a.confidence) === Number(editingOriginal.confidence)
        }
        if (editingAnnotationIndex < annotations.length && same(annotations[editingAnnotationIndex]))
            return editingAnnotationIndex
        for (let i = 0; i < annotations.length; ++i) {
            if (same(annotations[i]))
                return i
        }
        return -1
    }

    // Persist the overlay into annotations / DB when it should be kept; otherwise drop a new
    // unconfirmed drawing. redraw:false skips drawRectangles (caller is about to clear/redraw).
    function endSelectionEdit(options) {
        if (!selectedRectangle)
            return false
        const redraw = !options || options.redraw !== false
        const classChosen = !!selectedRectangle.classChosen
        const index = resolvedEditingIndex()
        const previous = index >= 0 ? annotations[index] : null
        // Leaving without ✓ keeps an untouched box exactly as it was (detector confidence included).
        let prediction = selectedRectangle.createPredictionStruct()
        if (previous && AnnotationEdit.sameBox(previous, prediction))
            prediction = previous
        const result = AnnotationEdit.applyExit(annotations, prediction, index, classChosen)
        annotations = result.annotations
        if (result.persist
                && (!previous || !AnnotationEdit.predictionUnchanged(previous, prediction))) {
            dismissUndo(imageUrl)
            dataController.insertOrUpdatePrediction(imageUrl, annotations)
            setPredictionsChanged(true)
        }
        // Clear before dialog.close so an onClosed handler does not re-enter.
        clearSelectionVisual()
        if (dialog.visible)
            dialog.close()
        if (redraw)
            drawRectangles(annotations)
        return result.action === "commit"
    }

    // Checkmark path: existing / class-chosen box is written; a new box without a class opens the menu.
    function commitSelection(options) {
        if (!selectedRectangle)
            return false
        const redraw = !options || options.redraw !== false
        if (!selectedRectangle.classChosen) {
            dialog.open()
            return false
        }
        const prediction = selectedRectangle.createPredictionStruct()
        const index = resolvedEditingIndex()
        const previous = index >= 0 ? annotations[index] : null
        annotations = AnnotationEdit.commitInto(annotations, prediction, index)
        if (!previous || !AnnotationEdit.predictionUnchanged(previous, prediction)) {
            dismissUndo(imageUrl)
            dataController.insertOrUpdatePrediction(imageUrl, annotations)
            setPredictionsChanged(true)
        }
        clearSelectionVisual()
        if (dialog.visible)
            dialog.close()
        if (redraw)
            drawRectangles(annotations)
        return true
    }

    function clearLassoStroke() {
        if (!drawingArea)
            return
        drawingArea.pathPoints = []
        drawingArea.polyPath = []
    }

    // clear the model when opening files
    property bool cleanModel: false
    // The first photo shows at once; the rest join the strip one by one in the background and are
    // recognised one after another. The cap keeps one open to a batch a person can check.
    readonly property int maxPhotosPerOpen: 20

    // Strip selection: a long press on a thumbnail starts it; taps then tick photos, and one
    // action takes all ticked photos out of this set (the files stay on the device). A photo that
    // leaves the strip another way, such as Remove for the open photo, loses its tick.
    StripSelection {
        id: stripSelection
        model: imageListView.model
    }
    property alias stripSelecting: stripSelection.active
    readonly property var stripSelected: stripSelection.ticked
    readonly property int stripSelectedCount: stripSelection.count

    function startStripSelection(path) {
        stripSelection.start(path)
    }

    function toggleStripSelection(path) {
        stripSelection.toggle(path)
    }

    function selectWholeStrip() {
        stripSelection.selectAll()
    }

    function endStripSelection() {
        stripSelection.end()
    }

    // The other projects that have any of these photos: those they were put into, and those
    // whose strip shows them. Deleting a file takes the photo from them too
    function otherProjectsOf(paths) {
        const names = []
        const projects = dataController.projectsToKeepBoxes(dataController.currentProject)
        for (const project of projects) {
            const strip = String(sessionSettings.value(stripKey(project.projectId), "[]"))
            const uses = paths.some(path => strip.indexOf(JSON.stringify(path)) >= 0
                    || dataController.otherProjectsUsing(path).indexOf(project.name) >= 0)
            if (uses)
                names.push(project.name)
        }
        return names.join(", ")
    }

    // Takes the ticked photos out of this set of photos, like Remove for one photo. The open
    // photo stays open if it was not ticked; otherwise its nearest remaining neighbour opens.
    // With deleteFromDevice, their files are then deleted from the device as well.
    function removeSelectedPhotos(deleteFromDevice) {
        const ticked = Object.keys(stripSelected)
        endStripSelection()
        if (deleteFromDevice)
            deviceFileDeleter.deleteFiles(ticked)
        else
            removeFromStrip(ticked, true)
    }

    // Takes these photos off the strip and out of the project
    function removeFromStrip(paths, canBeUndone) {
        // An edit under way is written first: afterwards it would give a removed photo boxes
        endSelectionEdit()
        const removedPaths = []
        const openIndex = imageListView.currentIndex
        let removedBeforeOpen = 0
        let openRemoved = false
        for (let row = imageListView.model.count - 1; row >= 0; row--) {
            const path = String(imageListView.model.get(row).originalImage)
            if (paths.indexOf(path) < 0)
                continue
            if (row < openIndex)
                removedBeforeOpen++
            if (row === openIndex)
                openRemoved = true
            removedPaths.push(path)
            imageListView.model.remove(row)
        }
        if (removedPaths.length === 0)
            return
        takeOutOfProject(removedPaths, canBeUndone)
        if (imageListView.model.count === 0) {
            endSelectionEdit({ redraw: false })
            mainImage.removeRectangles()
            annotations = []
            clearCurrentOpenedImages()
            saveSession()
            clearCaptureHandoffFlags()
            cameraScreen.visible = true
            cameraScreen.state = "PhotoCapture"
            return
        }
        if (openRemoved || openIndex < 0) {
            endSelectionEdit({ redraw: false })
            mainImage.removeRectangles()
            annotations = []
            imageListView.currentIndex = Math.min(Math.max(0, openIndex - removedBeforeOpen),
                                                  imageListView.model.count - 1)
            updateAndProcessImage(imageListView.model.get(imageListView.currentIndex).originalImage)
        } else {
            imageListView.currentIndex = openIndex - removedBeforeOpen
            activeImageIndex = imageListView.currentIndex
        }
        saveSession()
    }

    // The photos of the last removal, while it can be undone
    property var removedPhotos: null

    function stripPaths() {
        const paths = []
        for (let row = 0; row < imageListView.model.count; row++)
            paths.push(String(imageListView.model.get(row).originalImage))
        return paths
    }

    // Takes photos already gone from the strip out of the project, with their boxes in it
    function takeOutOfProject(paths, canBeUndone) {
        removedPhotos = null
        clearedPhotos = null
        const boxesBefore = dataController.boxesInProject(paths)
        if (!dataController.removeFromProject(paths, stripPaths()))
            showMessageWithTimer(qsTr("Not every photo could be removed from the project"))
        else if (canBeUndone)
            removedPhotos = { "paths": paths,
                              "boxes": boxesBefore - dataController.boxesInProject(paths) }
    }

    function undoRemovePhotos() {
        if (!removedPhotos)
            return
        const paths = removedPhotos.paths
        removedPhotos = null
        endSelectionEdit()
        if (!dataController.undoRemoveFromProject()) {
            showMessageWithTimer(qsTr("The photos could not be brought back"))
            return
        }
        if (stripProject === 0)
            sessionSettings.setValue(stripKey(0), JSON.stringify(stripPaths().filter(path => !paths.includes(path)).concat(paths)))
        clearCurrentOpenedImages()
        cameraScreen.visible = false
        restoreSession()
    }

    property real zoomScale: 1.0
    property real minZoom: 0.1 // Adjust this value as needed

    // Define the enumeration
    //var Mode = Qt.createQmlObject('import QtQuick 2.0; QtObject { enum MoveMode { Selection, Move, Polygon } }', parent);

    // Define an enumeration type
    /*enum Mode { use states instead of current Mode
        Rectangle,
        Move,
        Trace,
        Tap,
        Draw,
        Polygon
    }
    // Set the initial mode to Selection
    property int currentMode: Main.Mode.Rectangle*/

    // The pack of the photo on screen: the one its annotation was made with, else the active one
    property string photoPackId: ""
    // The models whose notice may show: the ticked ones of an open project
    function modelIsOn(packId) {
        return !dataController.currentProject || (dataController.recognisingModels || []).indexOf(packId) >= 0
    }
    // What the model of the open photo says about itself; a model that is not on says nothing
    readonly property string photoPackNotice:
        dataController.projectHasModel && modelIsOn(photoPack.id) ? (photoPack.notice || "") : ""
    readonly property bool photoOfOtherPack: photoPackId !== "" && photoPackId !== packManager.activeId
    // (packManager.packs is read so that these follow a pack being added or deleted)
    readonly property var photoPack: withProjectLabels(photoOfOtherPack ? (packManager.packs, packManager.packInfo(photoPackId)) : packManager.active)

    // The pack's descriptions and links under the class numbers its project uses
    function withProjectLabels(pack) {
        const edits = classesEdits // asked again after classes are edited
        if (!pack || !pack.labels)
            return pack
        return Object.assign({}, pack, { labels: dataController.projectLabels(pack.id, pack.labels) })
    }
    property var activePackNames: ({})

    // Read again when the photo, the active pack or the photo's annotation changes
    function refreshPhotoPack() {
        photoPackId = imageUrl ? dataController.photoPackId(imageUrl) : ""
    }

    // Class id -> name, from the pack of the photo on screen
    property int classesEdits: 0
    property variant names: photoOfOtherPack ? (packManager.packs, classesEdits, dataController.classNamesForPhoto(imageUrl, photoPackId)) : activePackNames;

    property var loadingPopup: null

    Timer {
        id: messageOnImageTimer
        interval: 3000
        repeat: false
        running: true
        onTriggered: {
            message = "" // Clear the message
        }
    }

    InternetConnectionChecker {
        id: internetChecker
        onConnectionStatusChanged: (status) => {
                                       console.log("status ", status);
                                       let body = qsTr("other")
                                       switch (status) {
                                           case InternetConnectionChecker.NoConnection:
                                           body = qsTr("No Internet Connection")
                                           console.log("Not connected");
                                           break;
                                           case InternetConnectionChecker.MobileData:
                                           body = qsTr("Mobile")
                                           console.log("Connected to Mobile Internet");
                                           break;
                                           case InternetConnectionChecker.WiFi:
                                           body = qsTr("WiFi")
                                           console.log("Connected to WiFi");
                                           break;
                                           default:
                                           console.log("other");
                                       }
                                       showPopupMessage(qsTr("Internet"), body)
                                   }
    }

    // Centred result / status card (Theme scrim + ink)
    function showPopupMessage(title, text) {
        const component = Qt.createComponent("qml/sheets/PopupMessage.qml")
        if (component.status !== Component.Ready) {
            console.log("PopupMessage not ready:", component.errorString())
            return
        }
        const popup = component.createObject(frame, {
            "popupDialogTitle": title,
            "popupDialogText": text
        })
        if (!popup) {
            console.log("PopupMessage createObject failed")
            return
        }
        popup.closed.connect(function() { popup.destroy() })
        popup.open()
    }

    function openAboutSheet() {
        aboutSheet.open()
    }

    // Change the processing property according to different situations
    function startProcessing() {
        processing = true // Set the processing to true
    }

    function stopProcessing() {
        processing = false // Set the processing to false
    }

    function setPredictionsChanged(isChanged) {
        console.log("setPredictionsChanged to ", isChanged)
        predictionsChanged = isChanged;
    }

    // Change the message property according to different situations
    function showMessage(text, size = 24) {
        messageText.font.pixelSize = size
        message = text // Assign the text to the message property
    }

    // Change the message property according to different situations
    function showMessageWithTimer(text, size = 24) {
        showMessage(text, size)
        messageOnImageTimer.start();
    }

    // Handle clicking on an image in the list
    function handleImageClicked(index) {
        activeImageIndex = index;
        mainImage.source = selectedImages[index];
    }

    function addFileToSendingPopup(selectedImage) {
        var shortFileName = dataController.getFolderAndFileName(selectedImages[0])
        var status = "start"
        sendingFilesPopup.listViewModel.append({ fileName: shortFileName, filePath: selectedImages[0], hash: "nohash", status: status });
    }

    Timer {
        id: resizeTimer
        interval: 10 // Adjust the delay as needed
        onTriggered: {
            drawRectangles(annotations);
            resizing = false;
        }
    }

    onWidthChanged: {
        systemBarsInsets.refresh()
        logPhotoLayout("win")
        if (!resizing) {
            resizing = true;
            endSelectionEdit({ redraw: false })
            // Clear any existing rectangles
            mainImage.removeRectangles();
        }

        if (resizeTimer.running)
            resizeTimer.restart();
        else
            resizeTimer.start();
        Qt.callLater(ensureThumbnailInView);
    }

    onHeightChanged: {
        systemBarsInsets.refresh()
        logPhotoLayout("win")
        if (!resizing) {
            resizing = true;
            endSelectionEdit({ redraw: false })
            // Clear any existing rectangles
            mainImage.removeRectangles();
        }

        if (resizeTimer.running)
            resizeTimer.restart();
        else
            resizeTimer.start();
        Qt.callLater(ensureThumbnailInView);
    }

    function drawRectangles(predictions) {

        // Remove any previous rectangles
        mainImage.removeRectangles();
        if (predictions && predictions.length > 0)
            firstBoxesCelebration.maybeShow()
        // Loop through the predictions array
        for (var i = 0; i < predictions.length; i++) {
            // Overlay already shows the box under edit — skip its confirmed PredictionRectangle.
            if (selectedRectangle && i === editingAnnotationIndex)
                continue
            // Get the prediction object
            var prediction = predictions[i];
            // Create a new rectangle from the custom component
            var rectangleComponent = Qt.createComponent("qml/photo/PredictionRectangle.qml");
            if (rectangleComponent.status === Component.Ready) {
                console.log("PredictionRectangle is Ready");
                var rectangle = rectangleComponent.createObject(mainImage, {
                                                                    lastSelectedPrediction: prediction,
                                                                    indexInAnnotations: i,
                                                                    mainImage: mainImage
                                                                });
                // Bindings, not a snapshot: painted size changes after every rotation re-fit.
                rectangle.widthScaleFactor = Qt.binding(function() { return mainWindow.widthScaleFactor })
                rectangle.heightScaleFactor = Qt.binding(function() { return mainWindow.heightScaleFactor })
                // Bindings, not a snapshot: Edit pack / a new server name must update boxes on screen
                rectangle.names = Qt.binding(function() { return names })
                rectangle.pack = Qt.binding(function() { return photoPack })
                // Unselected boxes dim while one is being edited
                rectangle.dimmed = Qt.binding(function() { return selectedRectangle != null })
                rectangle.showConfidence = Qt.binding(function() { return mainWindow.showConfidence })
                // Connect the signal from the created object to a handler in main.qml
                rectangle.createResizableRectangle.connect(onCreateResizableRectangle);

            } else if (rectangleComponent.status === Component.Error) {
                console.log("Error loading component:", rectangleComponent.errorString());
            }
        }
    }

    function updateAndProcessImage(selectedImage) {
        // A photo of the strip is read when it is first shown
        dataController.ensurePhotoOpened(String(selectedImage))
        firstBoxesCelebration.dismissOnInteraction()
        endSelectionEdit({ redraw: false })
        mainImage.removeRectangles();
        showMessage(qsTr("Processing the image after click on the ListView, "));
        console.log("originalImage = ", selectedImage)
        startProcessing();

        imageUrl = selectedImage;
        frame.state = frame.lastState;
        controller.currentFileName = selectedImage;
        dataController.setOpenedImagesProperties(imageUrl, mainImage.sourceSize.width, mainImage.sourceSize.height);
        qmlSendCurrentImageToRecognize();
        setPredictionsChanged(false);
    }

    function deleteCurrentAnnotationInDialog() {
        // Explicit delete only — removes the box under edit from memory and the DB.
        if (selectedRectangle == null && currentPrediction === null)
            return
        const before = annotations
        const pack = photoPackId // forgotten with the last box
        const result = AnnotationEdit.applyDelete(annotations, resolvedEditingIndex())
        annotations = result.annotations
        // A box that was never saved leaves nothing to give back
        removedBox = annotations.length < before.length
                ? { image: String(imageUrl), pack: pack, before: before, after: annotations } : null
        dismissUndo(imageUrl)
        if (annotations.length > 0)
            dataController.insertOrUpdatePrediction(imageUrl, annotations)
        else
            dataController.deletePrediction(imageUrl)
        setPredictionsChanged(true)
        clearSelectionVisual()
        if (dialog.visible)
            dialog.close()
        drawRectangles(annotations)
    }

    // The boxes as they were before the last delete, while nothing else has changed them
    property var removedBox: null
    readonly property bool canUndoRemove: removedBox !== null && removedBox.image === String(imageUrl)
                                          && sameBoxes(removedBox.after, annotations)

    function sameBoxes(first, second) {
        return first.length === second.length
                && first.every((box, i) => sameGeometry(box, second[i]) && box.class === second[i].class)
    }

    function undoRemove() {
        if (!canUndoRemove)
            return
        if (removedBox.after.length === 0)
            dataController.keepPackOfNextSave(imageUrl, removedBox.pack)
        annotations = removedBox.before
        removedBox = null
        dismissUndo(imageUrl)
        dataController.insertOrUpdatePrediction(imageUrl, annotations)
        setPredictionsChanged(true)
        drawRectangles(annotations)
    }

    function deleteAllAnnotations() {
        if (annotations.length === 0)
            return
        annotations = []
        mainImage.removeRectangles()
        dataController.deletePrediction(imageUrl)
        setPredictionsChanged(true)
    }

    // The offer to undo a removal or a clearing stays until something else is done in the project
    // Editing one of the cleared photos ends it for that photo only
    function dismissUndo(editedPhoto) {
        removedPhotos = null
        if (clearedPhotos === null)
            return
        const rest = clearedPhotos.filter(path => path !== String(editedPhoto))
        clearedPhotos = rest.length < clearedPhotos.length && rest.length > 0 ? rest : null
    }

    // The photos whose boxes were cleared last, while that can be undone
    property var clearedPhotos: null

    function clearAnnotationsOf(paths) {
        // An edit under way is written first: afterwards it would give the photo its boxes back
        endSelectionEdit()
        clearedPhotos = null
        dataController.clearAnnotations(paths)
        const failed = dataController.photosNotCleared()
        if (failed > 0)
            showMessageWithTimer(qsTr("The boxes of %n photo(s) could not be removed", "", failed))
        // Also after a partial failure: what was cleared can be given back
        const cleared = dataController.clearedPaths()
        removedPhotos = null
        clearedPhotos = cleared.length > 0 ? cleared : null
        if (paths.indexOf(String(imageUrl)) >= 0) {
            annotations = []
            mainImage.removeRectangles()
            setPredictionsChanged(false)
        }
    }

    function undoClearAnnotations() {
        clearedPhotos = null
        endSelectionEdit({ redraw: false })
        if (!dataController.undoClearAnnotations())
            showMessageWithTimer(qsTr("The boxes could not be brought back"))
        updateAndProcessImage(imageUrl)
    }

    // The photos the actions are about: those ticked in the strip, else the open one
    function photoActionTargets() {
        if (stripSelecting && stripSelectedCount > 0)
            return Object.keys(stripSelected)
        const index = imageListView.currentIndex
        return index >= 0 && index < imageListView.model.count
                ? [String(imageListView.model.get(index).originalImage)] : []
    }

    function openProjectFromTitle(projectId) {
        if (dataController.projectLocked) {
            showMessageWithTimer(qsTr("Wait until the photos are sent"))
            return
        }
        dismissUndo()
        endSelectionEdit()
        if (!dataController.openProject(projectId))
            showMessageWithTimer(qsTr("The project was not opened"))
    }

    // An edit in progress is finished in the project it was started in
    function showProjects() {
        dismissUndo()
        if (dataController.projectLocked) {
            showMessageWithTimer(qsTr("Wait until the photos are sent"))
            return
        }
        endSelectionEdit()
        projectsSheet.show()
    }

    function openCamera() {
        dismissUndo()
        endSelectionEdit()
        clearCaptureHandoffFlags()
        cameraScreen.visible = true
        cameraScreen.state = "PhotoCapture"
    }

    function openGallery() {
        dismissUndo()
        // A shot still finding its boxes owns the screen: the picker would not open
        if (captureDetectPending)
            return
        endSelectionEdit({ redraw: false })
        cleanModel = true
        fileDialog.openFromPhotoCapture()
        mainImage.removeRectangles()
        showMessage(qsTr("Processing image(s)"))
        startProcessing()
    }

    // Names, and boxes moved or removed, after the classes of the project were edited
    function refreshClasses() {
        // An undo from before the edit would bring back a deleted class
        removedBox = null
        classesEdits += 1
        updateNamesMap()
        if (!imageUrl)
            return
        annotations = dataController.getImagesPredictionsByFileName(imageUrl)
        mainImage.removeRectangles()
        drawRectangles(annotations)
    }

    // In the dialog after typing a name no class has
    function createClassAndSave(name) {
        const classId = dataController.addClass(imageUrl, name)
        if (classId < 0) {
            showMessageWithTimer(qsTr("The class was not created"))
            return
        }
        classesEdits += 1
        updateNamesMap()
        saveAnnotationInDialog(classId)
    }

    // In dialog after selecting an annotation; newClassId is a class just created there
    function saveAnnotationInDialog(newClassId) {
        if (!selectedRectangle && (!currentPrediction || currentPrediction.width <= 0
                                   || currentPrediction.height <= 0))
            return
        console.log("classList.currentIndex = ", dialog.classListCurrentIndex);
        const selectedClass = newClassId !== undefined ? newClassId : dialog.classListModel.data(
                    dialog.classListModel.index(dialog.classListCurrentIndex, 0),
                    RoleNamesProvider.classRole)
        console.log("Selected class: ", selectedClass);
        if (selectedRectangle) {
            selectedRectangle.predictionClass = selectedClass
            selectedRectangle.classChosen = true
            currentPrediction = selectedRectangle.createPredictionStruct()
        } else if (currentPrediction) {
            currentPrediction.class = selectedClass
        }
        const index = resolvedEditingIndex()
        const previous = index >= 0 ? annotations[index] : null
        annotations = AnnotationEdit.commitInto(annotations, currentPrediction, index)
        if (!previous || !AnnotationEdit.predictionUnchanged(previous, currentPrediction)) {
            dismissUndo(imageUrl)
            dataController.insertOrUpdatePrediction(imageUrl, annotations)
            setPredictionsChanged(true)
        }
        clearSelectionVisual()
        drawRectangles(annotations)
        dialog.close()
    }

    function moveToTheLeftItemInListView() {
        if (stripFilter !== 0) {
            stepInFilter(-1)
            return
        }
        // Move to the previous item
        if (imageListView.currentIndex > 0) {
            imageListView.currentIndex -= 1;
        } else {
            // If it's the first item, move to the last
            imageListView.currentIndex = imageListView.model.count - 1;
        }

        // Update the main image
        imageUrl = imageListView.model.get(imageListView.currentIndex).originalImage;
        console.log("imageUrl = = ", imageUrl)
        updateAndProcessImage(imageUrl);
    }

    function moveToTheRightItemInListView() {
        if (stripFilter !== 0) {
            stepInFilter(1)
            return
        }
        // Move to the next item
        if (imageListView.currentIndex < imageListView.model.count - 1) {
            imageListView.currentIndex += 1;
        } else {
            // If it's the last item, move to the first
            imageListView.currentIndex = 0;
        }

        // Update the main image
        imageUrl = imageListView.model.get(imageListView.currentIndex).originalImage;
        console.log("imageUrl = = ", imageUrl)
        updateAndProcessImage(imageUrl);
    }

    function addFileToModel(filePath) {
        let fileName = filePath.substring(filePath.lastIndexOf("/") + 1);
        sendingFilesPopup.listViewModel.append({ fileName: fileName, filePath: filePath, status: "pending" });
    }

    function updateNamesMap() {
        dataController.getObjectsMap(); // This should update 'names' map
        // Since namesMap in ClassList is bound to 'names', it will automatically get updated
    }

    function onFetchObjectsFinished(success, message){
        console.log("Objects fetch from cloud finished with message:", message);
        showPopupMessage(success ? qsTr("Success") : qsTr("Error"), message)
    }

    function onSettingsSyncedFromMain(success, message, requestId) {
        // RegistrationDialog passes a non-zero request id; ignore those (dialog shows its own UI).
        if (requestId)
            return
        console.log("Settings fetch from cloud in main finished with message:", message);
        showPopupMessage(success ? qsTr("Success") : qsTr("Error"), message)
    }

    function clearCurrentOpenedImages()
    {
        setStripFilter(0);
        endStripSelection();
        clearSelectionVisual();
        imageListView.model.clear();
        imageListView.currentIndex = -1;
        activeImageIndex = 0;
        mainImage.removeRectangles();
        imageUrl = "images/start/placeholder.svg"
        // clear data on backend too
        dataController.clearOpenedFilesAndPredictions();
        stopProcessing();
        showMessage("");
    }

    // Takes the open photo out of this set of photos and opens its neighbour. The file stays on
    // the device unless deleteFromDevice is true. With no photos left, goes back to the camera.
    function removeCurrentPhoto(deleteFromDevice) {
        const index = imageListView.currentIndex
        if (index < 0 || index >= imageListView.model.count)
            return
        const path = String(imageListView.model.get(index).originalImage)
        if (deleteFromDevice)
            deviceFileDeleter.deleteFiles([path])
        else
            removeFromStrip([path], true)
    }

    Connections {
        target: deviceFileDeleter
        function onFinished(deleted, notDeletedCount, refusedByTrash) {
            // Nothing was deleted and nothing changes until the user agrees to delete for good
            if (deleted.length === 0 && refusedByTrash.length > 0) {
                noTrashSheet.ask(refusedByTrash.length)
                return
            }
            const staying = mainWindow.stripPaths().filter(path => deleted.indexOf(path) < 0)
            dataController.forgetPhotos(deleted, staying)
            mainWindow.removedPhotos = null
            mainWindow.clearedPhotos = null
            mainWindow.removeFromStrip(deleted, false)
            if (notDeletedCount === 0) {
                showMessageWithTimer(qsTr("Deleted %n photo(s) from this device", "", deleted.length))
                return
            }
            if (refusedByTrash.length > 0) {
                noTrashSheet.ask(refusedByTrash.length)
                return
            }
            showPopupMessage(qsTr("Some files were not deleted"),
                             qsTr("%n photo(s) could not be deleted and are still on this device.",
                                  "", notDeletedCount))
        }
    }

    function onDataCacheCleaningFinished(success, message/*, isFirstTime*/) {
        console.log("Cache cleaning finished with message:", message);
        showPopupMessage(success ? qsTr("Success") : qsTr("Error"), message)
    }

    Component.onCompleted: {
        systemBarsInsets.refresh()
        if (!startupLoggedQml) {
            startupLoggedQml = true
            logStartup("QML loaded")
        }
        console.log("App Windows onCompleted getting objects");
        stripProject = dataController.currentProject
        dataController.getObjectsMap();
        dataController.objectsSyncedSuccessfully.connect(updateNamesMap)
        dataController.fetchObjectsFinished.connect(onFetchObjectsFinished)
        dataController.fetchSettingsFromMainFinished.connect(onSettingsSyncedFromMain)
        dataController.dataCacheCleaningFinished.connect(onDataCacheCleaningFinished)
        console.log("Component.onCompleted ...");

        // Without the mode buttons, one finger always draws; a saved "Move" would leave no way to draw.
        // Touch uses the free-hand outline; desktop keeps the rectangle drag (overridable via lassoDrawing).
        frame.lastState = mainWindow.lassoDrawing ? "TracePath" : "Rectangle";
        frame.state = "Start"// the frame.lastState will be set after setting some imabge to MainImage
        // MascotTour starts once PhotoCapture chrome is up (see cameraScreen onStateChanged).
        // Drop the portrait system splash as soon as this first QML frame can paint.
        Qt.callLater(releaseSystemSplashIfReady)
    }

    // QML splash: cream field + mole upright to the holder (counter-rotates). Covers the gap
    // after SplashHold releases until the camera preview (or a restored photo) is ready.
    Rectangle {
        id: qmlStartupSplash
        parent: Overlay.overlay
        anchors.fill: parent
        z: 10000
        visible: Theme.mascot
        color: Theme.surface2
        // Longest the splash stays when the camera never reports ready
        readonly property int safetyTimeoutMs: 15000
        readonly property int liveRotation: {
            if (typeof deviceOrientation === "undefined" || !deviceOrientation)
                return 0
            return RotatedAnchor.liveRotation(deviceOrientation)
        }

        // Safety only when no permission request is pending (dialog can sit longer).
        Timer {
            interval: qmlStartupSplash.safetyTimeoutMs
            running: qmlStartupSplash.visible
                     && !(typeof permissionsManager !== "undefined" && permissionsManager
                          && permissionsManager.permissionRequestPending)
            onTriggered: qmlStartupSplash.visible = false
        }

        Item {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.42
            // Mole + caption under it; counter-rotates with the holder.
            height: width * 1.2 + Theme.space3 + Theme.fontCaption + Theme.space1
            rotation: -qmlStartupSplash.liveRotation
            transformOrigin: Item.Center

            Mascot {
                id: splashMascot
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                width: parent.width
                height: width * 1.2
                pose: "hello"
                asynchronous: false
            }
            Text {
                id: splashVersionLabel
                objectName: "splashVersionLabel"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: splashMascot.bottom
                anchors.topMargin: Theme.space3
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: Theme.ink2
                font.pixelSize: Theme.fontCaption
                text: {
                    const name = (typeof brandAppName !== "undefined" && brandAppName)
                                 ? brandAppName : "Klamsy"
                    const ver = Qt.application.version || ""
                    const id = (typeof appBuildId !== "undefined") ? appBuildId : ""
                    const head = ver ? (name + " " + ver) : name
                    return id ? (head + " · " + id) : head
                }
            }
        }
    }

    onLassoDrawingChanged: {
        if (frame.state === "Start")
            return
        frame.lastState = lassoDrawing ? "TracePath" : "Rectangle"
        frame.state = frame.lastState
        clearLassoStroke()
    }

    Connections {
        target: startupSplash
        function onReleased() {
            mainWindow.onSystemSplashReleased()
        }
    }

    MascotTour {
        id: mascotTour
        anchors.fill: parent
        host: frame
    }

    // First boxes celebration (Tour.dc.html / Preview toast with yay pose).
    // Sits in the free chrome band (above thumbs / beside the landscape rail), upright at
    // every device angle — never over the photo.
    Item {
        id: firstBoxesCelebration
        parent: frame
        z: 900
        visible: false
        x: 0
        y: 0
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0

        Settings {
            id: celebrationSettings
            category: "Tour"
            property bool firstBoxesSeen: false
        }

        property bool pending: false
        property real laidX: 0
        property real laidY: 0
        property real laidW: 0
        property real laidH: 0
        property real laidRotation: 0

        function layoutHint() {
            if (!visible)
                return
            const rot = mainWindow.deviceRotation
            const pad = Theme.space3
            const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
            const preferredW = Math.min(360, Math.max(200, frame.width - pad * 2))
            const panelH = Math.max(56, hintRow.implicitHeight + Theme.space2 * 2)
            const reading = RotatedAnchor.readingSize(frame.width, frame.height, rot, preferredW,
                                                      insets, pad)
            const panelW = reading.width
            // Holder-bottom: above the thumbnail strip (portrait) / beside the rail when turned.
            const placed = RotatedAnchor.layout(frame.width, frame.height, rot, panelW, panelH,
                                                insets, pad, "bottom", null)
            laidW = placed.panel.width
            laidH = placed.panel.height
            laidX = placed.box.x + placed.box.width * 0.5 - laidW * 0.5
            laidY = placed.box.y + placed.box.height * 0.5 - laidH * 0.5
            laidRotation = placed.rotation
            if (mainWindow.photoLandscape && rot === 0) {
                // Desktop/tablet landscape: sit in the free band right of the left chrome rail.
                laidX = Math.max(laidX, mainWindow.viewStart + pad)
                laidY = Math.min(laidY, frame.height - systemBarsInsets.bottom - laidH - pad - 72)
            } else if (rot === 0) {
                // Portrait: pin just above the thumbnail / icon stack, never over the photo.
                const aboveThumbs = mainWindow.photoFreeBottom - laidH - pad
                if (aboveThumbs >= mainWindow.viewStart)
                    laidY = aboveThumbs
            } else if ((rot === 90 || rot === 270) && mainWindow.photoAnnotateActive) {
                // Turned annotate: pin the visual AABB into the holder-bottom chrome strip.
                const strip = Math.max(mainWindow.photoChromeStrip, placed.box.width)
                if (rot === 90) {
                    const edge = frame.width - systemBarsInsets.right - strip
                    laidX = edge + strip * 0.5 - laidW * 0.5
                } else {
                    const edge = systemBarsInsets.left
                    laidX = edge + strip * 0.5 - laidW * 0.5
                }
            }
        }

        function maybeShow() {
            if (!Theme.mascot || celebrationSettings.firstBoxesSeen)
                return
            if (mascotTour.running) {
                pending = true
                return
            }
            pending = false
            visible = true
            Qt.callLater(layoutHint)
        }

        Connections {
            target: mascotTour
            function onRunningChanged() {
                if (!mascotTour.running && firstBoxesCelebration.pending)
                    firstBoxesCelebration.maybeShow()
            }
        }

        Connections {
            target: mainWindow
            function onDeviceRotationChanged() {
                if (firstBoxesCelebration.visible)
                    firstBoxesCelebration.layoutHint()
            }
            function onPhotoFreeBottomChanged() {
                if (firstBoxesCelebration.visible)
                    firstBoxesCelebration.layoutHint()
            }
            function onPhotoLandscapeChanged() {
                if (firstBoxesCelebration.visible)
                    firstBoxesCelebration.layoutHint()
            }
        }

        function dismiss() {
            visible = false
            pending = false
            celebrationSettings.firstBoxesSeen = true
        }

        function dismissOnInteraction() {
            if (visible || pending)
                dismiss()
        }

        Rectangle {
            id: celebrationCard
            x: firstBoxesCelebration.laidX
            y: firstBoxesCelebration.laidY
            width: firstBoxesCelebration.laidW > 0 ? firstBoxesCelebration.laidW
                                                   : Math.min(360, frame.width - Theme.space4 * 2)
            height: firstBoxesCelebration.laidH > 0 ? firstBoxesCelebration.laidH
                                                    : (hintRow.implicitHeight + Theme.space2 * 2)
            rotation: firstBoxesCelebration.laidRotation
            transformOrigin: Item.Center
            radius: Theme.radiusCard
            color: Theme.surface
            border.color: Theme.edge
            opacity: firstBoxesCelebration.visible ? 1 : 0
            Behavior on opacity {
                NumberAnimation { duration: Qt.styleHints.reduceAnimations ? 0 : 200 }
            }

            RowLayout {
                id: hintRow
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.space2
                spacing: Theme.space2
                Mascot {
                    pose: "yay"
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 48
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Your first boxes! Tap one to fix it.")
                    color: Theme.ink
                    font.pixelSize: Theme.fontLabel
                    font.weight: Font.Bold
                    wrapMode: Text.WordWrap
                }
                KButton {
                    variant: "icon"
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    text: "×"
                    onClicked: firstBoxesCelebration.dismiss()
                }
            }
        }
    }

    // True when the class id has a real pack / names label (not the "#N" placeholder).
    function classHasName(classId) {
        const id = String(classId)
        if (id === "")
            return false
        const packId = packManager ? packManager.activeId : ""
        const info = (packId && packManager) ? packManager.packInfo(packId) : ({})
        if (info && info.labels && info.labels[id] && info.labels[id].name)
            return true
        if (names && names[id] !== undefined && names[id] !== null && String(names[id]) !== "")
            return true
        return false
    }

    function onCreateResizableRectangle(rectangleX, rectangleY, rectangleW, rectangleH, classId,
                                        annotationIndex, openClassEditor) {
        console.log("createResizableRectangle ...", classId, annotationIndex, openClassEditor);
        // Another box was under edit: keep it, then redraw around the new overlay.
        if (selectedRectangle)
            endSelectionEdit({ redraw: false })
        var component = Qt.createComponent("qml/photo/ResizableRectangle.qml");
        if (component.status === Component.Ready) {
            const keptClass = (classId !== undefined && classId !== null && classId !== "")
                              ? String(classId) : "0"
            const index = (annotationIndex === undefined || annotationIndex === null)
                          ? -1 : Number(annotationIndex)
            editingAnnotationIndex = index
            // Value copy: annotations may come from C++, so element identity is not stable.
            editingOriginal = (index >= 0 && index < annotations.length)
                              ? JSON.parse(JSON.stringify(annotations[index])) : null
            const packId = packManager ? packManager.activeId : ""
            const packInfo = (packId && packManager) ? packManager.packInfo(packId) : ({})
            // Existing boxes with a real class may ✓ without the picker; "#0" still opens it.
            const chosen = index >= 0 && classHasName(keptClass)
            selectedRectangle = component.createObject(mainImage, {
                                                       x: rectangleX,
                                                       y: rectangleY,
                                                       width: rectangleW,
                                                       height: rectangleH,
                                                       predictionClass: keptClass,
                                                       classChosen: chosen,
                                                       names: names,
                                                       pack: packInfo,
                                                       showConfidence: mainWindow.showConfidence
                                                   });
            selectedRectangle.mainImageScale = Qt.binding(function() { return mainImage.scale })
            selectedRectangle.mainImageWidth = Qt.binding(function() { return mainImage.width })
            selectedRectangle.mainImageHeight = Qt.binding(function() { return mainImage.height })
            selectedRectangle.mainImageX = Qt.binding(function() {
                return (mainImage.width - mainWindow.scaledImageWidth) / 2
            })
            selectedRectangle.scaledImageWidth = Qt.binding(function() { return mainWindow.scaledImageWidth })
            selectedRectangle.scaledImageHeight = Qt.binding(function() { return mainWindow.scaledImageHeight })
            selectedRectangle.widthScaleFactor = Qt.binding(function() { return mainWindow.widthScaleFactor })
            selectedRectangle.heightScaleFactor = Qt.binding(function() { return mainWindow.heightScaleFactor })
            wireResizableOverlay(selectedRectangle)
            currentPrediction = selectedRectangle.createPredictionStruct();
            // Restore the other confirmed boxes; the overlay covers editingAnnotationIndex.
            drawRectangles(annotations)
            // Class menu when the purple label was tapped (edit-mode label also opens it).
            if (openClassEditor)
                dialog.open();
        } else {
            console.log("ResizableRectangle is Not ready")
            editingAnnotationIndex = -1
        }
    }

    // The checkmark in the box: keep the box with its class and leave editing. A new box has no
    // class yet, so the class menu opens instead.
    function onSelectionConfirmed() {
        commitSelection()
    }

    // Knob / move release: update geometry only. The class menu opens from the purple label
    // (or when a brand-new box is drawn); a classed box keeps its class with no picker.
    function onResizableRectangleCompleted(predictionData) {
        currentPrediction = predictionData;
        if (selectedRectangle)
            selectedRectangle.predictionClass = predictionData.class;
    }

    // Nested tap on the active box: use the finger point (image-local), never the box centre.
    function onActiveBoxTapped(imageX, imageY) {
        if (!selectedRectangle)
            return
        handleAnnotateTap(imageX, imageY, true)
    }

    function onActiveClassLabelTapped() {
        if (!dialog.visible)
            dialog.open()
    }

    // Last tap used for nested cycling (image-local).
    property real lastTapX: 0
    property real lastTapY: 0
    property bool hasLastAnnotateTap: false
    readonly property real annotateTapSlop: {
        const hints = Qt.styleHints
        const drag = hints && hints.startDragDistance > 0 ? hints.startDragDistance : BoxGesture.defaultTapSlopPx
        // Image-local units: divide by zoom so a short screen drag still counts as a drag.
        return drag / Math.max(0.001, mainImage.scale)
    }

    function handleAnnotateTap(imageX, imageY, fromActiveBox) {
        firstBoxesCelebration.dismissOnInteraction()
        // Labels first (including taps that started on the active box) so a smaller box's
        // class chip inside the active fill can open "What is it?".
        const labelDecision = BoxGesture.resolveAnnotateLabelTap(mainImage, imageX, imageY)
        if (labelDecision.action === "label") {
            const idx = labelDecision.index
            if (idx >= 0 && idx < annotations.length) {
                const stroke = annotationStrokeAt(idx)
                if (stroke) {
                    onCreateResizableRectangle(stroke.x, stroke.y, stroke.width, stroke.height,
                                               annotations[idx].class, idx, labelDecision.openEditor)
                    rememberTap(imageX, imageY)
                    return
                }
            }
        }

        const active = (selectedRectangle && editingAnnotationIndex >= 0)
                       ? editingAnnotationIndex : -1
        const overlayPrediction = (selectedRectangle && active >= 0)
                                  ? selectedRectangle.createPredictionStruct() : null
        const decision = BoxGesture.resolveAnnotateTap(
            annotations, imageX, imageY,
            mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainWindow.widthScaleFactor, mainWindow.heightScaleFactor,
            active, overlayPrediction,
            hasLastAnnotateTap, lastTapX, lastTapY, annotateTapSlop)

        if (decision.action === "empty") {
            if (selectedRectangle)
                endSelectionEdit()
            clearTapMemory()
            return
        }
        if (decision.action === "keep") {
            rememberTap(imageX, imageY)
            return
        }
        const next = decision.index
        if (next < 0 || next >= annotations.length) {
            clearTapMemory()
            return
        }
        const stroke = annotationStrokeAt(next)
        if (!stroke) {
            clearTapMemory()
            return
        }
        onCreateResizableRectangle(stroke.x, stroke.y, stroke.width, stroke.height,
                                   annotations[next].class, next, false)
        rememberTap(imageX, imageY)
    }

    function annotationStrokeAt(index) {
        if (index < 0 || index >= annotations.length)
            return null
        return BoxGesture.annotationScreenRect(
            annotations[index],
            mainImage.width, mainImage.height,
            mainImage.paintedWidth, mainImage.paintedHeight,
            mainWindow.widthScaleFactor, mainWindow.heightScaleFactor)
    }

    function wireResizableOverlay(overlay) {
        if (!overlay)
            return
        overlay.resizableRectangleCompleted.connect(onResizableRectangleCompleted)
        overlay.confirmed.connect(onSelectionConfirmed)
        overlay.removeRequested.connect(deleteCurrentAnnotationInDialog)
        if (overlay.boxTapped)
            overlay.boxTapped.connect(onActiveBoxTapped)
        if (overlay.classLabelTapped)
            overlay.classLabelTapped.connect(onActiveClassLabelTapped)
    }

    function rememberTap(x, y) {
        lastTapX = x
        lastTapY = y
        hasLastAnnotateTap = true
    }

    function clearTapMemory() {
        hasLastAnnotateTap = false
        lastTapX = 0
        lastTapY = 0
    }

    function pointOnSelectedOverlay(imageX, imageY) {
        if (!selectedRectangle)
            return false
        const touch = selectedRectangle.handleTouchLocal
        return BoxGesture.pointOnActiveBox(
            selectedRectangle.x, selectedRectangle.y,
            selectedRectangle.width, selectedRectangle.height,
            imageX, imageY, touch)
    }

    Connections {
        target: dataController

        // Another project has its own boxes: nothing that was to be undone or edited is left
        function onCurrentProjectChanged() {
            removedPhotos = null
            clearedPhotos = null
            showPhotosOfOpenProject()
            removedBox = null
            refreshPhotoPack()
            refreshClasses()
        }

        function onBoxesJoined(count) {
            mainWindow.showPopupMessage(qsTr("Boxes in both projects"),
                                        qsTr("%n box(es) were in both projects; one of each was kept.",
                                             "", count))
        }

        function onProjectMadeWithoutModel() {
            mainWindow.showPopupMessage(qsTr("Project made without its model"),
                                        qsTr("The model could not be added. It can be added on the project page."))
        }

        function onModelJoinedClasses(names) {
            showPopupMessage(qsTr("Classes of the same name"),
                             qsTr("The model also has %1. Your class is used for both.").arg(names.join(", ")))
        }

        function onObjectsMapReady(objectsMap) {
                               // Use the objectsMap directly or populate a model
                               console.log("Objects map received:", JSON.stringify(objectsMap));
                               // Example: Update a property or model
                               activePackNames = objectsMap;
                               // A model may have just added or moved a class: labels and counts follow
                               classesEdits += 1
                           }

        function onBoxClassSeen(request, classId, confidence) {
            // Only for the new box it was asked for, while its picker is open, and only for a
            // class that can be chosen. Another pack's photo numbers its classes differently
            const name = mainWindow.names[String(classId)]
            const sameNewBox = !!selectedRectangle && !selectedRectangle.classChosen
                    && editingAnnotationIndex < 0 && !!currentPrediction && !!snapDrawn
                    && sameGeometry(currentPrediction, snapDrawn)
            if (request === snapRequest && dialog.visible && sameNewBox && !photoOfOtherPack
                    && name !== undefined) {
                dialog.guessedClassId = classId
                dialog.guessText = qsTr("Looks like: %1, %2%").arg(name).arg(Math.round(confidence * 100))
            }
        }

        function onTightBoxFound(request, x, y, width, height) {
            applyTightBox(request, x, y, width, height)
        }

        function onOtherModelFailed(model) {
            showMessageWithTimer(qsTr("%1 did not work on this photo. The boxes of the other models stay.")
                                 .arg(model), 16)
        }

        function onRecognitionUnavailable(message) {
            showMessageWithTimer(qsTr("Recognition is off: %1").arg(message), 16)
            // No boxes will come for this capture: end it and unlock the controls.
            if (mainWindow.captureDetectPending && mainWindow.recognitionIsForCapture()) {
                mainWindow.finishCaptureDetection()
                stopProcessing()
                showMessage("")
                openFeatureButton.idle = true
                photoFeatureButton.enabled = true
            }
        }

        function onPhotoPackChanged(path) {
            if (path === imageUrl)
                refreshPhotoPack()
        }

    }

    Connections {
        target: packManager

        function onActiveChanged() {
            refreshPhotoPack()
            updateNamesMap()
        }

        // A cloud pack's server named classes the boxes on screen show; Edit pack too
        function onClassNamesChanged(id) {
            if (id === packManager.activeId)
                updateNamesMap()
            else if (id === photoPackId)
                refreshPhotoPack() // other-pack photo: re-read packInfo/labels for the bindings
        }
    }

    Frame {
        background: Rectangle {
            color: mainWindow.photoChromeShown ? Theme.photoChrome : Theme.background
        }

        id: frame
        anchors.fill: parent
        // Camera / photo chrome paint edge-to-edge (they apply systemBarsInsets themselves).
        // Other screens keep the safe-area margins.
        anchors.leftMargin: mainWindow.photoChromeShown ? 0 : systemBarsInsets.left
        anchors.topMargin: mainWindow.photoChromeShown ? 0 : systemBarsInsets.top
        anchors.rightMargin: mainWindow.photoChromeShown ? 0 : systemBarsInsets.right
        anchors.bottomMargin: mainWindow.photoChromeShown ? 0 : systemBarsInsets.bottom

        property string lastState: "TracePath"
        property alias cameraScreenVisible : cameraScreen.visible
        Settings {
            property alias lastState: frame.lastState // save last choosen state of the frame
        }

        states: [
            State {
                name: "Rectangle"
                StateChangeScript {
                    script: {
                        console.log("New frame state Rectangle,");
                        frame.lastState = "Rectangle"
                        buttonModeTrace.checked = false
                        // Set the mode to selection
                        //currentMode = Main.Mode.Rectangle
                    }
                }
            },
            State {
                name: "TracePath"
                StateChangeScript {
                    script: {
                        console.log("New frame state TracePath,");
                        frame.lastState = "TracePath"
                        buttonModeSelect.checked = false
                        // Set the mode to selection
                        //currentMode = Main.Mode.TracePath
                    }
                }
            },
            State {
                name: "Move"
                StateChangeScript {
                    script: {
                        console.log("New frame state Move");
                        frame.lastState = "Move"
                        buttonModeSelect.checked = false
                        buttonModeTrace.checked = false
                        // Set the mode to move
                        //currentMode = Main.Mode.Move
                    }
                }
            },
            State {
                name: "Tap"
                StateChangeScript {
                    script: {
                        console.log("New frame state Tap");
                    }
                }
            },
            State {
                name: "Draw"
                StateChangeScript {
                    script: {
                        console.log("New frame state Draw");
                    }
                }
            },
            State {
                name: "Polygon"
                StateChangeScript {
                    script: {
                        console.log("New frame state Polygon");
                    }
                }
            },
            State {
                name: "Start"
                StateChangeScript {
                    script: {
                        console.log("New frame state Start");
                    }
                }
            }
        ]

        CameraScreen {
            id: cameraScreen
            parent: frame
            // Keep the frozen viewfinder up through PhotoAnnotate until mainImage paints the capture.
            // captureCameraOverlayActive also drops a leftover handoff after inference finishes.
            visible: (cameraScreen.state !== "PhotoAnnotate") || mainWindow.captureCameraOverlayActive
            z: mainWindow.captureCameraOverlayActive ? 30 : 0
            //++!!Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
            //anchors.fill: parent
            camera.active: false
            // Start as Startup so the first transition into PhotoCapture is seen by
            // Connections (restoreSession). Permission finishes → PhotoCapture; no login UI.
            state: "Startup"
            onPreviewRunningChanged: {
                if (previewRunning) {
                    Qt.callLater(mainWindow.releaseSystemSplashIfReady)
                    Qt.callLater(mainWindow.hideQmlStartupSplashIfReady)
                }
            }
            //userLastLogin: SettingsManager.userLastLogin//Date.fromLocaleString(Qt.locale(), "2024.02.01", "yyyy.mm.dd")

            // Connect the signal from CameraScreen.qml to the handler in Main.qml
            /*onCaptureCompletedSignal: {
                captureCompletedHandler(photoPath);
            }*/
        }
        /*SwipeView {
            id: swipeView
            currentIndex: 0
            anchors.fill: parent
            clip: true

            Item {
                id: firstPage*/



        ColumnLayout {
            id: mainColumnLayout
            anchors.fill: parent

            RowLayout {
                id: toolbar
                Layout.fillWidth: true
                spacing: 10

                RoundButton {
                    id: buttonModeSelect
                    visible: false//(frame.state !== "Start") // TODO - move to settings
                    //text: "Select"
                    //icon.source: "qrc:/icons/material/square.svg"
                    checked: (frame.state === "Rectangle")
                    icon.source: checked ? "qrc:/icons/material/square_checked.svg" : "qrc:/icons/material/square.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    onClicked: {
                        checked = true;
                        frame.state="Rectangle"
                    }
                }

                RoundButton {
                    id: buttonModeMove
                    visible: false // one finger draws, two fingers move and zoom
                    //text: "Move"
                    //icon.source: "qrc:/icons/material/hand.svg"
                    checked: (frame.state === "Move")
                    icon.source: checked ? "qrc:/icons/material/hand_checked.svg" : "qrc:/icons/material/hand.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    onClicked: {
                        checked: true
                        frame.state="Move"
                    }
                }

                RoundButton {
                    id: buttonModeTrace
                    //text: "Trace"
                    visible: false // one finger draws, two fingers move and zoom
                    checked: (frame.state === "TracePath")
                    icon.source: checked ? "qrc:/icons/material/finger_checked.svg" : "qrc:/icons/material/finger.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    //icon.source: checked ? "qrc:/icons/handdrawn/44x44@2/trace_checked.png" : "qrc:/icons/handdrawn/44x44@2/trace.png"
                    onClicked: {
                        checked = true;
                        console.log("setting state TracePath")
                        frame.state="TracePath"
                    }
                }


                // Spacer item to push the imagesCount to the center
                Item {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 1 // This tricks the layout to treat this spacer as minimal, pushing the next item to center
                }

                // Count of images, centered
                Text {
                    id: imagesCount
                    visible: (frame.state !== "Start") && !mainWindow.photoChromeShown
                    text: (imageListView.currentIndex + 1) + qsTr(" of ") + imageListView.model.count
                    color: "grey" // Set the text color to white
                    font.pixelSize: 12 // Set the font size to 24 pixels
                    Layout.alignment: Qt.AlignCenter
                    //fontSizeMode: Text.Fit
                    //visible: message !== "" // Make the text visible only if the message is not empty
                }

                // Spacer item to ensure the imagesCount stays centered
                Item {
                    Layout.fillWidth: true
                    //Layout.maximumWidth: 1 // This matches the previous spacer's behavior
                }


                ActionsMenu {
                    id: actionsMenu
                    filteredPaths: mainWindow.stripFilter !== 0 ? mainWindow.filteredPaths : []
                    // context is set by the opener (photo ⋮ vs camera ⋮).
                    showPhotoHeader: {
                        if (context === "camera")
                            return mainWindow.deviceRotation !== 0 && !mainWindow.photoLandscape
                        return mainWindow.photoChromeRotated
                    }
                    onProjectsRequested: mainWindow.showProjects()
                    onDestinationMissing: code => noDestinationSheet.ask(code)
                    onSettingsClosed: {
                        if (projectsSheet.opened)
                            projectsSheet.showList()
                    }
                    onClassesRequested: {
                        // A box left in edit mode is saved first: afterwards its class may be gone
                        mainWindow.endSelectionEdit()
                        const packId = mainWindow.photoPackId || packManager.activeId
                        // A cloud model's classes are its server's: only their names and links.
                        // A project of one's own has its own classes whatever the model
                        if (packId && packManager.packInfo(packId).cloud
                                && dataController.isProjectOfPack(dataController.currentProject, packId))
                            annotatePackEdit.openFor(packId)
                        else
                            projectClassesSheet.show(packId)
                    }
                    onPhotoHeaderPackTapped: function(anchor) {
                        packPicker.openFrom(anchor)
                    }
                    onClearCacheRequested: function(anchor) {
                        clearCacheSheet.openFrom(anchor)
                    }
                    onSettingsOpenCountChanged: {
                        if (settingsOpenCount > 0)
                            endSelectionEdit()
                    }
                }
                FolderDialog {
                    id: folderDialog
                    title: qsTr("Select Folder for XML Annotations")
                    onAccepted: {
                        // Emit the signal with the selected folder path
                        qmlImportXmlAnnotations(folderDialog.fileUrl)
                    }
                }
            }

            RowLayout {
                id: textRowLayout
                //anchors.fill: parent.children
                anchors.margins: 4
                spacing: 5
                Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                // Landscape: free height for the photo; the file name is secondary. On the photo
                // screen only a message takes a row: the photo gets the height
                visible: frame.width <= frame.height && (!mainWindow.photoChromeShown || message !== "")


                Text {
                    id: imageName
                    text: dataController.getOriginalPathFromHashFilename(imageUrl)
                    color: "grey" // Set the text color to white
                    font.pixelSize: 12 // Set the font size to 24 pixels
                    //fontSizeMode: Text.Fit
                    //visible: message !== "" // Make the text visible only if the message is not empty
                }

                Text {
                    id: messageText
                    text: message // Bind the text to the message property
                    textFormat: Text.PlainText // messages may quote a server's answer
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: "purple" // Set the text color to white
                    font.pixelSize: 24 // Set the font size to 24 pixels
                    //fontSizeMode: Text.Fit
                    //visible: message !== "" // Make the text visible only if the message is not empty
                }
            }

            // Use Flickable to prevent going out of the rectangle area.
            // TODO - redo all this component, split it, move Dialogs etc to other files
            // Photo chrome strip: portrait top row / landscape left column.
            // Always parented to frame while annotating so rotation cannot leave Layout
            // geometry stuck from the column. Size matches camera viewStart.
            Item {
                id: photoTopChrome
                objectName: "photoTopChrome"
                visible: mainWindow.photoAnnotateActive
                parent: frame
                z: 20
                // Explicit geometry (no leftover anchors from the other orientation).
                x: 0
                y: 0
                width: mainWindow.photoLandscape ? mainWindow.viewStart : parent.width
                height: mainWindow.photoLandscape ? parent.height : mainWindow.viewStart

                Rectangle {
                    anchors.fill: parent
                    color: Theme.photoChrome
                    // Full-ratio photos sit under the chrome: same scrim as the camera strip.
                    opacity: {
                        const r = CameraFrame.ratioForImage(
                                      mainImage.sourceSize.width, mainImage.sourceSize.height,
                                      frame.width, frame.height)
                        return r === "full" ? 0.55 : 1.0
                    }
                }

                // Portrait: title · pack · more in the 64 dp band below the status inset.
                // When the phone is turned, title/pack fade out (they move into the ⋮ menu).
                RowLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.topMargin: systemBarsInsets.top
                    height: mainWindow.photoChromeStrip
                    anchors.leftMargin: Theme.space2
                    anchors.rightMargin: Theme.space2
                    visible: !mainWindow.photoLandscape
                    spacing: Theme.space2

                    Item {
                        Layout.preferredWidth: Theme.tapTarget
                        Layout.preferredHeight: Theme.tapTarget
                    }
                    Item { Layout.fillWidth: true }
                    Column {
                        id: photoTitlePackColumn
                        Layout.alignment: Qt.AlignVCenter
                        // As wide as the longer of the two lines: the title alone sets no width
                        // (it fills the column), so without this it elides to the pack line.
                        Layout.preferredWidth: Math.max(photoFoundTitle.implicitWidth, photoPackButton.implicitWidth)
                        Layout.maximumWidth: parent.width * 0.55
                        spacing: 2
                        opacity: mainWindow.photoChromeRotated ? 0 : 1
                        visible: opacity > 0.01
                        Behavior on opacity {
                            NumberAnimation { duration: 150 }
                        }
                        Text {
                            id: photoFoundTitle
                            objectName: "photoFoundTitle"
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: mainWindow.photoFoundTitleText
                            color: Theme.photoInk
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.ExtraBold
                        }
                        Row {
                            id: photoPackButton
                            objectName: "photoPackButton"
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 2
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: mainWindow.photoPackSubtitleText
                                color: Theme.photoInk2
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.Bold
                            }
                            IconImage {
                                anchors.verticalCenter: parent.verticalCenter
                                source: "qrc:/icons/material/expand_more.svg"
                                sourceSize.width: 16
                                sourceSize.height: 16
                                color: Theme.photoInk2
                                rotation: mainWindow.iconRotation
                                Behavior on rotation {
                                    RotationAnimation {
                                        duration: mainWindow.iconRotateMs
                                        direction: RotationAnimation.Shortest
                                    }
                                }
                            }
                            TapHandler {
                                onTapped: {
                                    firstBoxesCelebration.dismissOnInteraction()
                                    packPicker.openFrom(photoPackButton)
                                }
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    KButton {
                        id: photoMoreButton
                        objectName: "photoMoreButton"
                        Layout.preferredWidth: Theme.tapTarget
                        Layout.preferredHeight: Theme.tapTarget
                        Layout.alignment: Qt.AlignVCenter
                        variant: "icon"
                        overPhoto: true
                        iconSource: "qrc:/icons/material/more_vert.svg"
                        rotation: mainWindow.iconRotation
                        Behavior on rotation {
                            RotationAnimation {
                                duration: mainWindow.iconRotateMs
                                direction: RotationAnimation.Shortest
                            }
                        }
                        onClicked: {
                            firstBoxesCelebration.dismissOnInteraction()
                            actionsMenu.context = "photo"
                            actionsMenu.openFrom(photoMoreButton)
                        }
                    }
                }

                // Landscape: pack + more (and a compact title) in the left chrome column.
                ColumnLayout {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: systemBarsInsets.left
                    width: mainWindow.photoChromeStrip
                    // Clear the status bar across the top in landscape.
                    anchors.topMargin: systemBarsInsets.top + Theme.space2
                    anchors.bottomMargin: systemBarsInsets.bottom + Theme.space1
                    visible: mainWindow.photoLandscape
                    spacing: Theme.space2

                    Text {
                        objectName: "photoFoundTitle"
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignHCenter
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        text: mainWindow.photoFoundTitleText
                        color: Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.ExtraBold
                    }
                    Item {
                        id: photoPackButtonLandscape
                        objectName: "photoPackButton"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 40
                        Column {
                            anchors.centerIn: parent
                            width: parent.width
                            spacing: 2
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                text: mainWindow.workTitle
                                color: Theme.photoInk2
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.Bold
                            }
                            IconImage {
                                anchors.horizontalCenter: parent.horizontalCenter
                                source: "qrc:/icons/material/expand_more.svg"
                                sourceSize.width: 16
                                sourceSize.height: 16
                                color: Theme.photoInk2
                            }
                        }
                        TapHandler {
                            onTapped: {
                                firstBoxesCelebration.dismissOnInteraction()
                                packPicker.openFrom(photoPackButtonLandscape)
                            }
                        }
                    }
                    KButton {
                        id: photoMoreButtonLandscape
                        objectName: "photoMoreButton"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: Theme.tapTarget
                        Layout.preferredHeight: Theme.tapTarget
                        variant: "icon"
                        overPhoto: true
                        iconSource: "qrc:/icons/material/more_vert.svg"
                        onClicked: {
                            firstBoxesCelebration.dismissOnInteraction()
                            actionsMenu.context = "photo"
                            actionsMenu.openFrom(photoMoreButtonLandscape)
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }

            Rectangle {
                id: clipItem
                objectName: "photoMediaStage"
                // While annotating, fill the frame so the photo can sit where the viewfinder was
                // (chrome and the thumbnail/icon stack draw over it).
                color: cameraScreen.state === "PhotoAnnotate" ? Theme.photoChrome : mainWindow.color
                parent: mainWindow.photoAnnotateActive ? frame : mainColumnLayout
                anchors.fill: undefined
                Layout.fillWidth: !mainWindow.photoAnnotateActive
                Layout.fillHeight: !mainWindow.photoAnnotateActive
                z: mainWindow.photoAnnotateActive ? 1 : 0
                clip: true // Clip content that exceeds the Rectangle bounds

                // Explicit geometry while annotating (no anchors.fill) so rotation cannot leave
                // a stale fill from the ColumnLayout parent. restoreMode returns size to Layout.
                Binding on x {
                    when: mainWindow.photoAnnotateActive
                    value: 0
                    restoreMode: Binding.RestoreBinding
                }
                Binding on y {
                    when: mainWindow.photoAnnotateActive
                    value: 0
                    restoreMode: Binding.RestoreBinding
                }
                Binding on width {
                    when: mainWindow.photoAnnotateActive
                    value: frame.width
                    restoreMode: Binding.RestoreBinding
                }
                Binding on height {
                    when: mainWindow.photoAnnotateActive
                    value: frame.height
                    restoreMode: Binding.RestoreBinding
                }

                // Outline-draw tip: once until the first user-drawn box.
                property bool drawHintShown: {
                    const v = sessionSettings.value("drawHintShown", false);
                    return v === true || v === "true";
                }
                function dismissDrawHint() {
                    if (!drawHintShown) {
                        drawHintShown = true;
                        sessionSettings.setValue("drawHintShown", true);
                        sessionSettings.sync();
                    }
                }
                // Preview.dc.html annotate toolbar (brands with mascot on).
                AnnotateToolbar {
                    id: annotateToolbar
                    objectName: "annotateToolbar"
                    z: 12
                    readonly property bool isLandscape: mainWindow.photoLandscape
                                                        && mainWindow.photoAnnotateActive
                    readonly property int railWidth: 72
                    visible: mainWindow.annotateBarShown
                    landscape: isLandscape
                    // Keep the settled device angle while capture hands off to annotate so
                    // icons do not re-tween from 0 and freeze mid-way on a busy GUI thread.
                    iconRotation: mainWindow.iconRotation
                    iconRotateMs: mainWindow.iconRotateMs
                    // Portrait: fill the slot under the thumbnails. Landscape: fill clipItem
                    // with a left inset so the control is a right rail. Always anchors.fill —
                    // clearing left/width with undefined leaves the landscape size stuck.
                    parent: isLandscape ? clipItem : annotateToolbarSlot
                    anchors.fill: parent
                    anchors.leftMargin: isLandscape
                                        ? Math.max(0, parent.width - railWidth
                                                   - systemBarsInsets.right)
                                        : 0
                    anchors.rightMargin: isLandscape ? systemBarsInsets.right : 0
                    Rectangle {
                        visible: annotateToolbar.isLandscape
                        z: -1
                        anchors.fill: parent
                        // Reach the screen edge behind the system inset; icons stay inset.
                        anchors.rightMargin: -systemBarsInsets.right
                        color: Qt.alpha(Theme.photoChrome, Theme.photoUnderChromeScrimOpacity)
                    }
                    onCamera: {
                        firstBoxesCelebration.dismissOnInteraction()
                        mainWindow.openCamera()
                    }
                    onOpenPhoto: {
                        firstBoxesCelebration.dismissOnInteraction()
                        mainWindow.openGallery()
                    }
                    onInfo: function(anchor) {
                        firstBoxesCelebration.dismissOnInteraction()
                        // A photo filed under no installed model is not put down to the one in use
                        const pack = !dataController.projectHasModel ? ""
                                     : mainWindow.photoPack.name
                                       || (mainWindow.photoOfOtherPack ? "" : packManager.activeId || "")
                        photoInfoSheet.openFor(imageUrl, pack, mainWindow.photoBoxCount, anchor)
                    }
                    onActionsRequested: function(anchor) {
                        firstBoxesCelebration.dismissOnInteraction()
                        photoMenuSheet.show(anchor, mainWindow.photoActionTargets())
                    }
                }

                // Brand results panel (Loader): only when the brand ships qml/ResultsPanel.qml.
                Loader {
                    id: brandResultsPanel
                    objectName: "brandResultsPanel"
                    z: 12
                    active: brandResultsPanelUrl !== ""
                            && !Theme.mascot
                            && cameraScreen.state === "PhotoAnnotate"
                            && mainImage.visible
                            && annotations && annotations.length > 0
                    visible: status === Loader.Ready && active
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: Math.min(320, parent.height * 0.45)
                    source: active ? brandResultsPanelUrl : ""
                    onLoaded: {
                        if (!item)
                            return
                        item.notice = Qt.binding(function() {
                            if (!dataController.projectHasModel)
                                return ""
                            return (mainWindow.modelIsOn(packManager.activeId) ? packManager.active.notice : "")
                                   || mainWindow.photoPackNotice
                        })
                        item.predictions = Qt.binding(function() {
                            const out = []
                            const list = annotations || []
                            for (let i = 0; i < list.length; ++i) {
                                const p = list[i]
                                const classId = p.class !== undefined ? p.class : p.classId
                                const labelInfo = (photoPack.labels && photoPack.labels[classId]) || {}
                                const display = names[classId] || labelInfo.display || labelInfo.alias
                                                || labelInfo.original || ("#" + classId)
                                const infoUrl = labelInfo.infoUrl || photoPack.infoUrl
                                               || packManager.active.infoUrl || ""
                                out.push({
                                    classId: classId,
                                    display: display,
                                    confidence: p.confidence || 0,
                                    infoUrl: infoUrl
                                })
                            }
                            return out
                        })
                        item.openInfoUrl.connect(function (url) { Qt.openUrlExternally(url) })
                        item.fixBox.connect(function () { frame.state = "Move" })
                        item.send.connect(function () { actionsMenu.openSendSheet() })
                    }
                }

                ProjectsSheet {
                    id: projectsSheet
                    parent: Overlay.overlay
                    onTakePhotoRequested: {
                        actionsMenu.closeSettings()
                        mainWindow.openCamera()
                    }
                    onPickPhotosRequested: {
                        actionsMenu.closeSettings()
                        mainWindow.openGallery()
                    }
                    onEditRequested: projectId => actionsMenu.openSettings("project", projectId)
                }

                NoDestinationSheet {
                    id: noDestinationSheet
                    parent: Overlay.overlay
                    onSetUpRequested: actionsMenu.openDestination()
                }

                ProjectClassesSheet {
                    id: projectClassesSheet
                    parent: Overlay.overlay
                    onClassesEdited: mainWindow.refreshClasses()
                    onPackDetailsRequested: annotatePackEdit.openFor(packId)
                }

                PackEditDialog {
                    id: annotatePackEdit
                    parent: Overlay.overlay
                }

                // How to add a box by outlining. Hidden once a box is drawn.
                Rectangle {
                    id: drawHintPill
                    z: 10
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 12
                    readonly property bool showDrawHint: mainWindow.lassoDrawing
                                                        && !clipItem.drawHintShown
                                                        && frame.state !== "Start"
                                                        && cameraScreen.state === "PhotoAnnotate"
                                                        && mainImage.visible
                                                        && mainWindow.photoBoxCount === 0
                                                        && !mainWindow.photoChromeRotated
                    visible: showDrawHint
                    enabled: showDrawHint
                    width: drawHintText.implicitWidth + Theme.space4 * 2
                    height: drawHintText.implicitHeight + Theme.space2 * 2
                    radius: height / 2
                    color: Qt.alpha(Theme.photoChrome, 0.7)

                    Text {
                        id: drawHintText
                        anchors.centerIn: parent
                        text: qsTr("Draw around an object to add it")
                        color: Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                    }
                }

                // The box was pulled in to the object: one tap gives the person's own back
                Rectangle {
                    id: snapPill
                    objectName: "snapUndoPill"
                    z: 22
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    // Below the title bar, clear of the buttons and messages at the bottom
                    anchors.topMargin: (mainWindow.photoLandscape ? systemBarsInsets.top : mainWindow.viewStart)
                                       + Theme.space2
                    // Gone with its box: cancelled, deleted or since moved by hand
                    visible: mainWindow.snapTight !== null && !dialog.opened
                             && mainWindow.annotations.some(box => mainWindow.sameGeometry(box, mainWindow.snapTight))
                    width: snapRow.implicitWidth + Theme.space3 * 2
                    height: Theme.tapTarget
                    radius: height / 2
                    color: Qt.alpha(Theme.photoChrome, 0.85)
                    readonly property int shownMs: 8000

                    Row {
                        id: snapRow
                        anchors.centerIn: parent
                        spacing: Theme.space3
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Box tightened")
                            color: Theme.photoInk
                            font.pixelSize: Theme.fontCaption
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Undo")
                            color: Theme.bracket
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: mainWindow.undoSnap()
                    }
                    Timer {
                        interval: snapPill.shownMs
                        running: snapPill.visible
                        onTriggered: mainWindow.forgetSnap()
                    }
                }

                // The box under edit is too small for the checkmark and the cross
                Rectangle {
                    objectName: "smallBoxHint"
                    z: 22
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: (mainWindow.photoLandscape ? systemBarsInsets.top : mainWindow.viewStart)
                                       + Theme.space2
                    visible: !!selectedRectangle && selectedRectangle.buttonsHidden === true
                             && !dialog.visible && !removedPill.visible && !snapPill.visible
                             && !snapOffer.visible
                    width: Math.min(smallBoxText.implicitWidth, parent.width - Theme.space4 * 4)
                           + Theme.space4 * 2
                    height: smallBoxText.height + Theme.space2 * 2
                    radius: Theme.radiusSmall
                    color: Qt.alpha(Theme.photoChrome, 0.7)

                    Text {
                        id: smallBoxText
                        anchors.centerIn: parent
                        width: parent.width - Theme.space4 * 2
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTr("Tap an empty place to save. Tap the class name to delete.")
                        color: Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                    }
                }

                SnapOffer {
                    id: snapOffer
                    z: 23
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: (mainWindow.photoLandscape ? systemBarsInsets.top : mainWindow.viewStart)
                                       + Theme.space2
                    maximumWidth: parent.width - Theme.space4 * 2
                    visible: mainWindow.snapOfferDue && !dialog.visible && !removedPill.visible
                    onAccepted: mainWindow.answerSnapOffer(true)
                    onDeclined: mainWindow.answerSnapOffer(false)
                }

                // A box was deleted: one tap gives it back
                Rectangle {
                    id: removedPill
                    objectName: "removeUndoPill"
                    z: 22
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: (mainWindow.photoLandscape ? systemBarsInsets.top : mainWindow.viewStart)
                                       + Theme.space2
                    // Not over a box under edit: giving one back would drop that edit
                    visible: mainWindow.canUndoRemove && !dialog.opened && !selectedRectangle
                    width: removedRow.implicitWidth + Theme.space3 * 2
                    height: Theme.tapTarget
                    radius: height / 2
                    color: Qt.alpha(Theme.photoChrome, 0.85)

                    Row {
                        id: removedRow
                        anchors.centerIn: parent
                        spacing: Theme.space3
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Box deleted")
                            color: Theme.photoInk
                            font.pixelSize: Theme.fontCaption
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Undo")
                            color: Theme.bracket
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: mainWindow.undoRemove()
                    }
                    Timer {
                        interval: snapPill.shownMs
                        running: removedPill.visible
                        onTriggered: mainWindow.removedBox = null
                    }
                }

                // Pack notice: compact pill. Portrait: above the thumbnail/icon stack.
                // Landscape: bottom of the photo frame, centred on the frame (clear of the
                // status bar across the top).
                Rectangle {
                    id: packNoticeBanner
                    objectName: "packNoticeBanner"
                    z: 21
                    readonly property bool landscapePill: mainWindow.photoLandscape
                                                          && mainWindow.photoAnnotateActive
                    // Pack whose model notice is on the pill (dismiss hides that pack's note).
                    readonly property string noticePackId: {
                        if (mainWindow.photoPackNotice && !mainWindow.packNoticeDismissed(photoPack.id))
                            return photoPack.id || ""
                        if (dataController.projectHasModel && packManager.active.notice
                                && mainWindow.modelIsOn(packManager.activeId)
                                && packManager.active.notice !== photoPack.notice
                                && !mainWindow.packNoticeDismissed(packManager.activeId))
                            return packManager.activeId || ""
                        return ""
                    }
                    // Hidden while the phone is turned so nothing covers the photo.
                    visible: noticeText.text !== "" && mainImage.visible
                             && !brandResultsPanel.visible
                             && mainWindow.photoAnnotateActive
                             && !mainWindow.photoChromeRotated
                    enabled: visible
                    opacity: visible ? 1 : 0
                    Behavior on opacity {
                        NumberAnimation { duration: 150 }
                    }
                    width: Math.min(
                               noticeRow.implicitWidth + Theme.space3,
                               landscapePill
                                   ? Math.max(80, mainWindow.photoFrame.width - Theme.space3 * 2)
                                   : Math.max(80, parent.width - Theme.space4 * 2))
                    height: Math.max(Theme.tapTarget,
                                     noticeRow.implicitHeight + Theme.space1 * 2)
                    radius: height / 2
                    color: Qt.alpha(Theme.photoChrome, 0.8)
                    x: landscapePill
                       ? (mainWindow.photoFrame.x
                          + Math.max(0, (mainWindow.photoFrame.width - width) / 2))
                       : (parent.width - width) / 2
                    y: landscapePill
                       ? (parent.height - systemBarsInsets.bottom - Theme.space2 - height)
                       : (photoBottomStack.y - height - Theme.space2)

                    RowLayout {
                        id: noticeRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: Theme.space3
                        anchors.rightMargin: Theme.space1
                        spacing: Theme.space1

                        Text {
                            id: noticeText
                            objectName: "photoNoticeText"
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            text: {
                                const lines = [];
                                // Boxes drawn with no model ticked are filed under a name of the
                                // project's own, which is no model to speak of
                                if (photoOfOtherPack && !photoPackId.startsWith("project-")) {
                                    lines.push(photoPack.id
                                               ? qsTr("Annotated with the model \"%1\", not the one in use").arg(photoPack.name || photoPack.id)
                                               : qsTr("Annotated with the model \"%1\", which is not installed").arg(photoPackId));
                                }
                                if (mainWindow.photoPackNotice
                                        && !mainWindow.packNoticeDismissed(photoPack.id))
                                    lines.push(mainWindow.photoPackNotice);
                                if (dataController.projectHasModel && packManager.active.notice
                                        && mainWindow.modelIsOn(packManager.activeId)
                                        && packManager.active.notice !== photoPack.notice
                                        && !mainWindow.packNoticeDismissed(packManager.activeId))
                                    lines.push(packManager.active.notice);
                                return lines.join("\n");
                            }
                            textFormat: Text.PlainText
                            color: Theme.photoInk2
                            font.pixelSize: Theme.fontCaption
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        KButton {
                            objectName: "packNoticeDismissButton"
                            variant: "icon"
                            overPhoto: true
                            visible: packNoticeBanner.noticePackId !== ""
                            Layout.preferredWidth: Theme.tapTarget
                            Layout.preferredHeight: Theme.tapTarget
                            Layout.alignment: Qt.AlignVCenter
                            text: "×"
                            onClicked: mainWindow.dismissPackNotice(packNoticeBanner.noticePackId)
                        }
                    }
                }

                // Two-finger zoom and pan in every annotation mode. It takes the touch over from the
                // drawing/selection MouseAreas when a second finger lands; they cancel their stroke.
                // Target is the image inside photoTurnHost so pinch scale/pan never writes the
                // host's turned rotation or photoFrame x/y.
                PinchHandler {
                    id: imagePinch
                    target: mainImage
                    enabled: mainWindow.photoAnnotateActive
                    scaleAxis.minimum: 1.0
                    scaleAxis.maximum: zoomSlider.to
                    rotationAxis.enabled: false
                    onActiveChanged: {
                        if (!active) {
                            zoomSlider.value = mainImage.scale;
                        }
                    }
                }

                // Annotate: same frame as the camera viewfinder (cameraframe.js). Always
                // show the whole upright image (never crop / stretch). Start / non-annotate
                // keeps a gallery fit inside the stage. On a turned phone this host rotates
                // after the snap and is re-fitted into the free band (width/height swapped
                // at 90/270 so a landscape photo fills the long side). Zoom/pan live on the
                // child image so a pinch cannot drop the turned layout.
                Item {
                    id: photoTurnHost
                    objectName: "photoTurnHost"
                    readonly property bool showPhoto: frame.state !== "Start"
                    visible: showPhoto
                    readonly property bool placeLikeViewfinder: mainWindow.photoAnnotateActive
                                                                && mainWindow.photoFrame.width > 0
                                                                && mainWindow.photoFrame.height > 0
                    width: placeLikeViewfinder ? mainWindow.photoFrame.width : parent.width
                    height: placeLikeViewfinder ? mainWindow.photoFrame.height : parent.height
                    x: placeLikeViewfinder ? mainWindow.photoFrame.x : 0
                    y: placeLikeViewfinder ? mainWindow.photoFrame.y : 0
                    rotation: placeLikeViewfinder && mainWindow.photoChromeRotated
                              ? mainWindow.iconRotation : 0
                    transformOrigin: Item.Center
                    // Snap on annotate entry; animate only while already annotating (phone turn).
                    Behavior on rotation {
                        enabled: mainWindow.photoAnnotateActive && photoTurnHost.placeLikeViewfinder
                                 && photoTurnHost.rotationAnimArmed
                        RotationAnimation {
                            duration: mainWindow.iconRotateMs
                            direction: RotationAnimation.Shortest
                        }
                    }
                    property bool rotationAnimArmed: false
                    onPlaceLikeViewfinderChanged: {
                        if (placeLikeViewfinder)
                            Qt.callLater(function() { photoTurnHost.rotationAnimArmed = true })
                        else
                            rotationAnimArmed = false
                    }

                Image {
                    id: mainImage
                    objectName: "photoMainImage"
                    source: imageUrl
                    scale: zoomScale // Pinch/slider overwrite; resetPhotoZoomPan restores the binding
                    // Local flag matches the host so mainImage.visible reads stay correct.
                    visible: photoTurnHost.showPhoto
                    autoTransform: true
                    asynchronous: true
                    // Same flag as the host (call sites still read mainImage.placeLikeViewfinder).
                    readonly property bool placeLikeViewfinder: photoTurnHost.placeLikeViewfinder
                    width: parent.width
                    height: parent.height
                    x: 0
                    y: 0
                    transformOrigin: Item.Center
                    onStatusChanged: {
                        if (status === Image.Ready) {
                            Qt.callLater(releaseSystemSplashIfReady)
                            Qt.callLater(mainWindow.hideQmlStartupSplashIfReady)
                            Qt.callLater(mainWindow.endCaptureHandoffIfReady)
                            Qt.callLater(function() { mainWindow.logPhotoLayout("photoReady") })
                        } else if (status === Image.Error && mainWindow.captureHandoff
                                   && !mainWindow.captureDetectPending) {
                            // The capture will never paint; do not keep the freeze over it.
                            mainWindow.clearCaptureHandoffFlags()
                        }
                    }
                    onPaintedWidthChanged: {
                        if (status === Image.Ready && paintedWidth > 0) {
                            Qt.callLater(releaseSystemSplashIfReady)
                            Qt.callLater(mainWindow.hideQmlStartupSplashIfReady)
                            Qt.callLater(mainWindow.endCaptureHandoffIfReady)
                        }
                    }

                    fillMode: Image.PreserveAspectFit

                    // Indicator for waiting operations / capture detection
                    Column {
                        anchors.centerIn: mainImage
                        spacing: Theme.space2
                        visible: processing
                        BusyIndicator {
                            id: busyIndicator
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 56
                            height: 56
                            running: processing
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: mainWindow.captureT0 > 0 && processing
                            text: mainWindow.findingMessage
                            color: Theme.photoInk
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                        }
                    }

                    // If there was annotation uploaded already, we can rewrite it with Force flag
                    KSheet {
                        id: sendAnnotationAgainDialog
                        objectName: "sendAnnotationAgainDialog"
                        parent: Overlay.overlay
                        title: qsTr("Replace old annotations")

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("The annotations were already uploaded, replace old annotations?")
                            color: Theme.ink
                            font.pixelSize: Theme.fontBody
                            wrapMode: Text.WordWrap
                        }

                        footer: RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.space3
                            KButton {
                                Layout.fillWidth: true
                                variant: "outline"
                                text: qsTr("Cancel")
                                onClicked: {
                                    sendAnnotationAgainDialog.close()
                                    openFeatureButton.idle = true
                                    photoFeatureButton.enabled = true
                                }
                            }
                            KButton {
                                Layout.fillWidth: true
                                variant: "primary"
                                text: qsTr("Replace")
                                onClicked: {
                                    qmlForceSendAnnotationToSave()
                                    console.log("emited qmlForceSendAnnotationToSave")
                                    sendAnnotationAgainDialog.close()
                                }
                            }
                        }
                    }
                    AnnotationEditorDialog {
                        id: dialog
                        names: mainWindow.names
                        allowNewClass: !(mainWindow.photoPack && mainWindow.photoPack.cloud)
                        onCreateRequested: (name) => createClassAndSave(name)
                        onGuessChosen: (classId) => saveAnnotationInDialog(classId)
                        onDeleteRequested: deleteCurrentAnnotationInDialog()
                        onSaveRequested: saveAnnotationInDialog()
                        onSaveAndPreviousRequested: {
                            saveAnnotationInDialog()
                            moveToTheLeftItemInListView()
                        }
                        onSaveAndNextRequested: {
                            saveAnnotationInDialog()
                            moveToTheRightItemInListView()
                        }
                        // Cancel / outside / Escape: keep an existing box, drop a new unconfirmed one.
                        onClosed: {
                            if (selectedRectangle != null)
                                endSelectionEdit()
                        }
                    }


                    // Free-hand outline (touch / lassoDrawing): dashed stroke follows the finger;
                    // on release the bounding box becomes the usual editable rectangle + class picker.
                    Shape {
                        id: lassoShape
                        anchors.fill: parent
                        visible: mainWindow.lassoDrawing && drawingArea.polyPath.length > 0
                        preferredRendererType: Shape.CurveRenderer

                        ShapePath {
                            strokeColor: Theme.bracket
                            strokeWidth: 3
                            strokeStyle: ShapePath.DashLine
                            dashPattern: [4, 2]
                            capStyle: ShapePath.RoundCap
                            joinStyle: ShapePath.RoundJoin
                            fillColor: Qt.alpha(Theme.bracket, 0.12)

                            PathPolyline {
                                path: drawingArea.polyPath
                            }
                        }
                    }

                    MouseArea {
                        id: drawingArea
                        objectName: "photoDrawingArea"
                        anchors.fill: parent
                        // Below the active edit overlay (z 60); above inactive prediction strokes.
                        z: 50
                        acceptedButtons: Qt.LeftButton
                        enabled: mainWindow.lassoDrawing && cameraScreen.state === "PhotoAnnotate"
                        property var pathPoints: []
                        // PathPolyline wants a list of points in mainImage coordinates.
                        property var polyPath: []
                        property real pressX: 0
                        property real pressY: 0
                        property bool decided: false
                        property bool drawing: false

                        function appendClamped(mx, my) {
                            const c = mainWindow.clampPointOnPhoto(drawingArea, mx, my)
                            const next = pathPoints.slice()
                            next.push({ x: c.x, y: c.y })
                            pathPoints = next
                            const pts = []
                            for (var i = 0; i < pathPoints.length; ++i)
                                pts.push(Qt.point(pathPoints[i].x, pathPoints[i].y))
                            polyPath = pts
                        }

                        function beginStrokeFromPress() {
                            firstBoxesCelebration.dismissOnInteraction()
                            pathPoints = []
                            polyPath = []
                            appendClamped(pressX, pressY)
                            drawing = true
                        }

                        onPressed: (mouse) => {
                            if (!mainWindow.pointOnPhoto(drawingArea, mouse.x, mouse.y)) {
                                mouse.accepted = false
                                return
                            }
                            const press = mainWindow.clampPointOnPhoto(drawingArea, mouse.x, mouse.y)
                            // Active overlay sits above this area; if a press still lands here on
                            // the active box chrome, let the overlay handle it.
                            if (mainWindow.pointOnSelectedOverlay(press.x, press.y)) {
                                mouse.accepted = false
                                return
                            }
                            firstBoxesCelebration.dismissOnInteraction()
                            pressX = press.x
                            pressY = press.y
                            decided = false
                            drawing = false
                            pathPoints = []
                            polyPath = []
                        }

                        onCanceled: {
                            decided = false
                            drawing = false
                            mainWindow.clearLassoStroke()
                        }

                        onPositionChanged: (mouse) => {
                            const cur = mainWindow.clampPointOnPhoto(drawingArea, mouse.x, mouse.y)
                            if (!decided) {
                                if (!BoxGesture.pastTapSlop(pressX, pressY, cur.x, cur.y,
                                                            mainWindow.annotateTapSlop))
                                    return
                                decided = true
                                // Drag starts from the original press (no lost first segment).
                                beginStrokeFromPress()
                            }
                            if (drawing)
                                appendClamped(cur.x, cur.y)
                        }

                        onReleased: {
                            if (!decided) {
                                mainWindow.handleAnnotateTap(pressX, pressY, false)
                                pathPoints = []
                                polyPath = []
                                drawing = false
                                return
                            }
                            const box = Lasso.boundingRectFromPoints(pathPoints, mainImage.scale)
                            mainWindow.clearLassoStroke()
                            drawing = false
                            decided = false
                            if (!box)
                                return
                            mainWindow.clearTapMemory()
                            if (mainWindow.openClassDialogForDrawnBox(box.x, box.y, box.width, box.height)) {
                                mainWindow.offerSnapOnce()
                                mainWindow.requestTightBox()
                            }
                        }
                    }

                    MouseArea {
                        id: selectedArea
                        objectName: "photoSelectedArea"
                        anchors.fill: parent
                        z: 50
                        acceptedButtons: Qt.LeftButton

                        enabled: !mainWindow.lassoDrawing
                                 && frame.lastState === "Rectangle"
                                 && cameraScreen.state === "PhotoAnnotate"

                        property int initialX: 0
                        property int initialY: 0
                        property real pressX: 0
                        property real pressY: 0
                        property bool decided: false
                        property bool drawing: false

                        function ensureDrawOverlay(atX, atY) {
                            if (selectedRectangle != null
                                    && (editingAnnotationIndex >= 0 || selectedRectangle.classChosen))
                                endSelectionEdit({ redraw: true })
                            if (!selectedRectangle) {
                                var component = Qt.createComponent("qml/photo/ResizableRectangle.qml");
                                selectedRectangle = component.createObject(mainImage, {
                                    x: atX,
                                    y: atY,
                                    width: 0,
                                    height: 0,
                                    classChosen: false
                                });
                                selectedRectangle.mainImageScale = Qt.binding(function() { return mainImage.scale })
                                selectedRectangle.mainImageWidth = Qt.binding(function() { return mainImage.width })
                                selectedRectangle.mainImageHeight = Qt.binding(function() { return mainImage.height })
                                selectedRectangle.mainImageX = Qt.binding(function() {
                                    return (mainImage.width - mainWindow.scaledImageWidth) / 2
                                })
                                selectedRectangle.scaledImageWidth = Qt.binding(function() { return mainWindow.scaledImageWidth })
                                selectedRectangle.scaledImageHeight = Qt.binding(function() { return mainWindow.scaledImageHeight })
                                selectedRectangle.widthScaleFactor = Qt.binding(function() { return mainWindow.widthScaleFactor })
                                selectedRectangle.heightScaleFactor = Qt.binding(function() { return mainWindow.heightScaleFactor })
                                wireResizableOverlay(selectedRectangle)
                            }
                            editingAnnotationIndex = -1
                            editingOriginal = null
                            selectedRectangle.classChosen = false
                            selectedRectangle.predictionClass = "0"
                            selectedRectangle.x = atX
                            selectedRectangle.y = atY
                            selectedRectangle.width = 0
                            selectedRectangle.height = 0
                            initialX = atX
                            initialY = atY
                            drawing = true
                        }

                        onPressed: (mouse)=> {
                            if (!mainWindow.pointOnPhoto(selectedArea, mouse.x, mouse.y)) {
                                mouse.accepted = false
                                return
                            }
                            const press = mainWindow.clampPointOnPhoto(selectedArea, mouse.x, mouse.y)
                            if (mainWindow.pointOnSelectedOverlay(press.x, press.y)) {
                                mouse.accepted = false
                                return
                            }
                            firstBoxesCelebration.dismissOnInteraction()
                            pressX = press.x
                            pressY = press.y
                            decided = false
                            drawing = false
                        }

                        onCanceled: {
                            decided = false
                            if (!drawing)
                                return
                            drawing = false
                            if (selectedRectangle == null)
                                return
                            if (editingAnnotationIndex >= 0)
                                endSelectionEdit()
                            else
                                clearSelectionVisual()
                        }

                        onPositionChanged: (mouse) => {
                            const cur = mainWindow.clampPointOnPhoto(selectedArea, mouse.x, mouse.y)
                            if (!decided) {
                                if (!BoxGesture.pastTapSlop(pressX, pressY, cur.x, cur.y,
                                                            mainWindow.annotateTapSlop))
                                    return
                                decided = true
                                ensureDrawOverlay(pressX, pressY)
                            }
                            if (!drawing || !selectedRectangle)
                                return
                            var minX = Math.min(cur.x, initialX);
                            var minY = Math.min(cur.y, initialY);
                            var maxX = Math.max(cur.x, initialX);
                            var maxY = Math.max(cur.y, initialY);
                            selectedRectangle.x = minX;
                            selectedRectangle.y = minY;
                            selectedRectangle.width = maxX - minX;
                            selectedRectangle.height = maxY - minY;
                        }

                        onReleased: {
                            if (!decided) {
                                mainWindow.handleAnnotateTap(pressX, pressY, false)
                                drawing = false
                                return
                            }
                            drawing = false
                            decided = false
                            if (selectedRectangle && selectedRectangle.width > 0 && selectedRectangle.height > 0) {
                                mainWindow.clearTapMemory()
                                mainWindow.openClassDialogForDrawnBox(
                                            selectedRectangle.x, selectedRectangle.y,
                                            selectedRectangle.width, selectedRectangle.height)
                            } else if (selectedRectangle) {
                                clearSelectionVisual()
                            }
                        }

                        onWheel: {
                            if (wheel.angleDelta.y > 0) {
                                mainImage.scale *= 1.1; // Zoom in
                            } else {
                                mainImage.scale *= 0.9; // Zoom out
                            }
                        }
                    }

                    // Function to create a rectangle as a child of the mainImage
                    function createRectangle() {
                        var rectangle = Qt.createQmlObject("import QtQuick 2.15; Rectangle {}", mainImage);
                        rectangle.parent = mainImage;
                        return rectangle;
                    }

                    // Function to remove all rectangles from the mainImage
                    function removeRectangles() {
                        console.log("removeing rectangles")
                        mainWindow.clearLassoStroke()
                        // Remove previously created rectangles
                        // A PredictionRectangle's root is a layout that stays a child of the photo
                        // after its box and label are reparented: it goes too, or it is counted.
                        // Keep the active resizable overlay (also a Rectangle) so an in-progress
                        // edit is not destroyed by a redraw of the other boxes.
                        for (var i = 0; i < mainImage.children.length; i++) {
                            const child = mainImage.children[i]
                            if (child === selectedRectangle)
                                continue
                            if (child instanceof Rectangle
                                    || child.lastSelectedPrediction !== undefined) {
                                // destroy() is deferred; hide now so the box isn't drawn over the next photo
                                child.visible = false;
                                child.destroy();
                            }
                        }
                    }
                }
                } // photoTurnHost

                PinchArea {
                    id: pinchAreaSelection
                    enabled: false//(frame.lastState === "Move")////currentMode === Main.Mode.Rectangle
                    anchors.fill: parent
                    pinch.target: mainImage
                    pinch.minimumScale: 1.0
                    pinch.maximumScale: 4.0

                    property real initialScale: mainImage.scale

                    onPinchStarted: {
                        console.log("onPinchStarted")
                        // Store the initial scale factor when the pinch gesture starts
                        initialScale = mainImage.scale
                        selectedArea.enabled = false // Disable selection drawing during pinch
                    }

                    onPinchUpdated: {
                        console.log("onPinchUpdated")
                        // Calculate the new scale factor based on the initial scale and pinch scale
                        mainImage.scale = initialScale * pinch.scale
                    }

                    onPinchFinished: {
                        console.log("onPinchFinished")
                        selectedArea.enabled = true // Re-enable selection drawing after pinch
                    }
                }

                MouseArea {
                    id: panningArea
                    anchors.fill: parent
                    drag.target: mainImage
                    // Set the cursor shape dynamically based on the current mode
                    cursorShape: /*currentMode === Main.Mode.Move*/(frame.lastState === "Move") ? Qt.OpenHandCursor : Qt.PointingHandCursor

                    // Disable the MouseArea in Selection mode
                    enabled: (frame.lastState === "Move")//currentMode === Main.Mode.Move
                    // enabled: currentMode === Main.Mode.Move && !pinchAreaMove.pinchActive


                    onPressed: {
                        if (/*currentMode === Main.Mode.Move*/(frame.lastState === "Move")) {
                            console.log("Main.Mode.Move")
                        }
                        if (/*currentMode === Main.Mode.Rectangle*/(frame.lastState === "Rectangle")) {
                            console.log("Main.Mode.Rectangle")
                        }

                    }

                    onReleased: {

                        // Capture the current position of the image
                        var currentX = mainImage.x
                        var currentY = mainImage.y

                        // Calculate the offset of the mouse release event
                        var offsetX = drag.mouseX - drag.startX
                        var offsetY = drag.mouseY - drag.startY

                        // Update the position of the image by applying the offset
                        mainImage.x = currentX + offsetX
                        mainImage.y = currentY + offsetY

                    }
                }
            }
            RowLayout {
                id: zoomButtonsLayout
                visible: false
                width: parent.width
                height: 40
                Layout.alignment: Qt.AlignTop | Qt.AlignHCenter


                RoundButton {
                    //text: "+"
                    icon.source: "qrc:/icons/material/add.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    onClicked: {
                        mainImage.scale *= 1.2; // Increase the scale to zoom in
                    }
                }

                Text {
                    visible: (frame.state !== "Start")
                    text: qsTr("Zoom: ") + mainImage.scale.toFixed(2) // Display the current scale
                    color: "white"
                    Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                }

                RoundButton {
                    //text: "-"
                    icon.source: "qrc:/icons/material/remove.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    onClicked: {
                        mainImage.scale /= 1.2; // Decrease the scale to zoom out
                    }
                }


            }
            // While annotating, the thumbnail + icon stack sits on the photo (scrim where it
            // overlaps). Portrait: bottom band. Landscape: vertical strip directly left of the
            // icon column. Explicit x/y/w/h while over the photo so rotation cannot leave
            // landscape anchors stuck in portrait.
            Item {
                id: photoBottomStack
                objectName: "photoBottomStack"
                readonly property bool overPhoto: mainWindow.photoAnnotateActive
                readonly property bool landscapeRail: overPhoto && mainWindow.photoLandscape
                readonly property int thumbStripWidth: 50
                parent: overPhoto ? clipItem : mainColumnLayout
                z: 19
                implicitHeight: stackColumn.implicitHeight
                Layout.alignment: Qt.AlignTop | Qt.AlignHCenter
                Layout.fillWidth: !overPhoto
                Layout.preferredHeight: overPhoto ? -1 : implicitHeight

                Binding on x {
                    when: photoBottomStack.overPhoto
                    value: photoBottomStack.landscapeRail
                           ? Math.max(0, clipItem.width - systemBarsInsets.right
                                      - annotateToolbar.railWidth
                                      - photoBottomStack.thumbStripWidth)
                           : 0
                    restoreMode: Binding.RestoreBinding
                }
                Binding on y {
                    when: photoBottomStack.overPhoto
                    value: photoBottomStack.landscapeRail
                           ? 0
                           : Math.max(0, clipItem.height - systemBarsInsets.bottom
                                      - stackColumn.implicitHeight)
                    restoreMode: Binding.RestoreBinding
                }
                Binding on width {
                    when: photoBottomStack.overPhoto
                    value: photoBottomStack.landscapeRail ? photoBottomStack.thumbStripWidth
                                                         : clipItem.width
                    restoreMode: Binding.RestoreBinding
                }
                Binding on height {
                    when: photoBottomStack.overPhoto
                    // Portrait: stack sits above the nav inset; band fills down to the
                    // window edge (behind the system bar). Landscape rail is full height.
                    value: photoBottomStack.landscapeRail
                           ? clipItem.height
                           : (stackColumn.implicitHeight + systemBarsInsets.bottom)
                    restoreMode: Binding.RestoreBinding
                }

                Rectangle {
                    anchors.fill: parent
                    visible: photoBottomStack.overPhoto
                    z: 0
                    color: Qt.alpha(Theme.photoChrome, Theme.photoUnderChromeScrimOpacity)
                }

                ColumnLayout {
                    id: stackColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    // Landscape: thumbnails clear the status bar; scrim above still fills to the
                    // top edge of photoBottomStack. Height is set both ways — pinning bottom then
                    // clearing it with undefined leaves the landscape height stuck, so the icon
                    // slot lays out below the window after a portrait restore.
                    anchors.topMargin: photoBottomStack.landscapeRail
                                       ? (systemBarsInsets.top + Theme.space2) : 0
                    height: photoBottomStack.landscapeRail
                            ? (parent.height - anchors.topMargin)
                            : implicitHeight
                    spacing: 0
                    z: 1

                // The handle of the screen of all photos
                AbstractButton {
                    id: allPhotosHandle
                    objectName: "allPhotosHandle"
                    visible: dataController.currentProject > 0 && imageListView.count > 0
                             && !mainWindow.stripSelecting
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    Accessible.name: qsTr("All photos")
                    onClicked: mainWindow.showAllPhotos()

                    KButton {
                        objectName: "stripFilterOff"
                        visible: mainWindow.stripFilter !== 0
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "icon"
                        overPhoto: photoBottomStack.overPhoto
                        iconSource: "qrc:/icons/material/close.svg"
                        Accessible.name: qsTr("Show all photos")
                        onClicked: mainWindow.setStripFilter(0)
                    }
                    contentItem: Column {
                        topPadding: Theme.space2
                        spacing: Theme.space1
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 44
                            height: 4
                            radius: 2
                            color: photoBottomStack.overPhoto ? Theme.photoInk2 : Theme.outline
                        }
                        Label {
                            visible: !photoBottomStack.landscapeRail
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: mainWindow.stripFilter === 0
                                  ? qsTr("photo %1 of %2").arg(imageListView.currentIndex + 1).arg(imageListView.count)
                                  : qsTr("%1: photo %2 of %3").arg(mainWindow.filteredStripName())
                                        .arg(mainWindow.filteredPaths.indexOf(String(imageUrl)) + 1)
                                        .arg(mainWindow.filteredPaths.length)
                            color: photoBottomStack.overPhoto ? Theme.photoInk : Theme.ink
                            font.pixelSize: Theme.fontLabel
                            font.weight: Font.Bold
                        }
                    }
                }

                // Strip selection actions: Cancel, Select all, Remove the ticked photos
                GridLayout {
                    id: stripSelectionBar
                    objectName: "stripSelectionBar"
                    visible: mainWindow.stripSelecting
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.space2
                    Layout.rightMargin: Theme.space2
                    columns: photoBottomStack.landscapeRail ? 1 : 3
                    columnSpacing: Theme.space2
                    rowSpacing: 0
                    KButton {
                        objectName: "stripSelectionCancel"
                        Layout.fillWidth: true
                        variant: "tonal"
                        overPhoto: photoBottomStack.overPhoto
                        text: qsTr("Cancel")
                        onClicked: mainWindow.endStripSelection()
                    }
                    KButton {
                        objectName: "stripSelectAll"
                        Layout.fillWidth: true
                        variant: "tonal"
                        overPhoto: photoBottomStack.overPhoto
                        text: qsTr("Select all")
                        onClicked: mainWindow.selectWholeStrip()
                    }
                    KButton {
                        id: stripRemoveButton
                        objectName: "stripRemoveSelected"
                        Layout.fillWidth: true
                        variant: "primary"
                        danger: true
                        enabled: mainWindow.stripSelectedCount > 0
                        text: qsTr("Remove (%1)").arg(mainWindow.stripSelectedCount)
                        onClicked: removePhotosSheet.openFrom(stripRemoveButton)
                    }
                }

                RowLayout {
                    id: imagesViewLayout
                    objectName: "photoThumbnailRail"
                    Layout.fillWidth: true
                    Layout.fillHeight: photoBottomStack.landscapeRail
                    Layout.preferredHeight: photoBottomStack.landscapeRail ? -1 : 50
                    Layout.minimumHeight: photoBottomStack.landscapeRail ? 0 : 50
                    Layout.maximumHeight: photoBottomStack.landscapeRail ? Number.POSITIVE_INFINITY : 50

                    RoundButton {
                        icon.source: "qrc:/icons/material/left.svg"
                        icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                        icon.width: 28
                        icon.height: 28
                        visible: false;//imageListView.model.count
                        onClicked: {
                            moveToTheLeftItemInListView();
                        }
                    }

                    ListView {
                        id: imageListView
                        Layout.fillWidth: true
                        Layout.fillHeight: photoBottomStack.landscapeRail
                        Layout.preferredHeight: photoBottomStack.landscapeRail ? -1 : 50
                        Layout.minimumHeight: photoBottomStack.landscapeRail ? 0 : 50
                        Layout.maximumHeight: photoBottomStack.landscapeRail ? Number.POSITIVE_INFINITY : 50
                        orientation: photoBottomStack.landscapeRail ? ListView.Vertical
                                                                    : ListView.Horizontal
                        clip: true
                        onWidthChanged: Qt.callLater(ensureThumbnailInView)
                        onHeightChanged: Qt.callLater(ensureThumbnailInView)
                        onOrientationChanged: Qt.callLater(ensureThumbnailInView)
                        onCountChanged: {
                            mainWindow.followStripFilter()
                            Qt.callLater(ensureThumbnailInView)
                        }
                        visible: mainWindow.stripFilter === 0
                        onCurrentIndexChanged: {
                            mainWindow.rememberPlace()
                            Qt.callLater(ensureThumbnailInView)
                        }

                        model: ListModel { }

                        delegate: Item {
                            width: 50
                            height: 50
                            property bool contextMenuVisible: false
                            property int delegateIndex: index
                            rotation: mainWindow.iconRotation
                            Behavior on rotation {
                                RotationAnimation {
                                    duration: mainWindow.iconRotateMs
                                    direction: RotationAnimation.Shortest
                                }
                            }

                            Rectangle {
                                width: parent.width
                                height: parent.height
                                // The open photo has the bracket-yellow outline
                                border.color: (index === imageListView.currentIndex) ? Theme.bracket : "transparent"
                                color: "transparent"
                                border.width: 2
                                radius: Theme.radiusSmall

                                Image {
                                    anchors.centerIn: parent
                                    width: parent.width - 6
                                    height: parent.height - 6;
                                    //source: model.image
                                    source: model.thumbnail || dataController.thumbnailIfMade(model.originalImage)
                                            || model.originalImage
                                    fillMode: Image.PreserveAspectCrop
                                    clip: true
                                    autoTransform: true
                                    asynchronous: true
                                    sourceSize.width: 96
                                    sourceSize.height: 96

                                    opacity: (mainWindow.stripSelecting
                                              && !mainWindow.stripSelected[model.originalImage])
                                             ? 0.5 : 1

                                    MouseArea {
                                        anchors.fill: parent
                                        onPressAndHold: {
                                            if (mainWindow.stripSelecting)
                                                mainWindow.toggleStripSelection(model.originalImage)
                                            else
                                                mainWindow.startStripSelection(model.originalImage)
                                        }
                                        onClicked: {
                                            if (mainWindow.stripSelecting) {
                                                mainWindow.toggleStripSelection(model.originalImage)
                                                return
                                            }
                                            if (!contextMenuVisible) {
                                                if (imageUrl !== model.originalImage) {

                                                    imageListView.currentIndex = delegateIndex;
                                                    console.log("imageListView.currentIndex = ", imageListView.currentIndex);

                                                    mainWindow.dismissUndo()
                                                    //updateAndProcessImage(model.image);
                                                    updateAndProcessImage(model.originalImage);

                                                    console.log("Clicked on image:", model.originalImage);

                                                    console.log("Keys in dataController.imagesPredictions:", Object.keys(dataController.imagesPredictions));
                                                }
                                            } else {
                                                contextMenuVisible = false; // Hide context menu
                                            }
                                        }
                                        onPressed: (mouse) => {
                                                       console.log("ListView onPressed");
                                                       if (mouse.button === Qt.RightButton) {
                                                           console.log("mouse.button === Qt.RightButton");
                                                           contextMenuVisible = true; // Show context menu
                                                       }
                                                   }
                                        /*onContextMenu: {
                                                    // Handle context menu actions (e.g., delete image)
                                                    // ...
                                                    contextMenuVisible = false; // Hide context menu
                                                }*/
                                        Rectangle {
                                            id: contextMenu
                                            width: parent.width
                                            height: parent.height
                                            visible: contextMenuVisible
                                            color: "white"
                                            border.color: "gray"
                                            border.width: 1
                                            radius: 5

                                            Text {
                                                anchors.centerIn: parent
                                                text: qsTr("Delete")
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                onClicked: {
                                                    console.log("contextMenuVisible = false in MouseArea");
                                                    // Handle context menu action (e.g., delete image)
                                                    contextMenuVisible = false; // Hide context menu after action
                                                }
                                            }

                                            TapHandler {
                                                acceptedButtons: Qt.AllButtons
                                                onLongPressed: {
                                                    console.log("TapHandler = false in MouseArea");
                                                }
                                                //onTapped: if (tapCount === 3) tripleTap()
                                            }
                                        }
                                    }
                                }

                                // Selection tick, top right; a ring while not ticked
                                Rectangle {
                                    readonly property bool ticked:
                                        !!mainWindow.stripSelected[model.originalImage]
                                    readonly property int tickSize: 18
                                    visible: mainWindow.stripSelecting
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 2
                                    width: tickSize
                                    height: tickSize
                                    radius: tickSize / 2
                                    color: ticked ? Theme.bracket : Qt.alpha(Theme.photoChrome, 0.6)
                                    border.color: Theme.photoInk
                                    border.width: 1
                                    MarkIcon {
                                        anchors.fill: parent
                                        visible: parent.ticked
                                        color: Theme.detectionLabelInk
                                    }
                                }
                            }
                        }
                    }

                    // The photos of the filter in force, in place of the whole strip
                    ListView {
                        id: filteredStrip
                        objectName: "filteredStrip"
                        visible: mainWindow.stripFilter !== 0
                        Layout.fillWidth: true
                        Layout.fillHeight: photoBottomStack.landscapeRail
                        Layout.preferredHeight: photoBottomStack.landscapeRail ? -1 : 50
                        Layout.minimumHeight: photoBottomStack.landscapeRail ? 0 : 50
                        Layout.maximumHeight: photoBottomStack.landscapeRail ? Number.POSITIVE_INFINITY : 50
                        orientation: imageListView.orientation
                        clip: true
                        model: mainWindow.filteredPaths
                        currentIndex: mainWindow.filteredPaths.indexOf(String(imageUrl))
                        highlightMoveDuration: 0
                        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                        delegate: AbstractButton {
                            required property string modelData
                            required property int index
                            width: 50
                            height: 50
                            padding: 3
                            rotation: mainWindow.iconRotation
                            Accessible.name: modelData.substring(modelData.lastIndexOf("/") + 1)
                            onClicked: mainWindow.openListedPhoto(modelData)
                            contentItem: Image {
                                source: dataController.thumbnailIfMade(modelData) || modelData
                                fillMode: Image.PreserveAspectCrop
                                autoTransform: true
                                asynchronous: true
                                sourceSize.width: 96
                                sourceSize.height: 96
                                clip: true
                            }
                            background: Rectangle {
                                color: "transparent"
                                border.width: 2
                                border.color: index === filteredStrip.currentIndex ? Theme.bracket : "transparent"
                                radius: Theme.radiusSmall
                            }
                        }
                    }

                    RoundButton {
                        icon.source: "qrc:/icons/material/right.svg"
                        icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                        icon.width: 28
                        icon.height: 28
                        visible: false;//imageListView.model.count
                        onClicked: {
                            moveToTheRightItemInListView();
                        }
                    }
                }
                // Portrait: under the thumbnails (photo → thumbnails → icon row).
                Item {
                    id: annotateToolbarSlot
                    objectName: "annotateToolbarSlot"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    Layout.minimumHeight: 64
                    Layout.maximumHeight: 64
                    // Portrait only (slot is hidden in landscape): 6 px closer to the nav bar.
                    Layout.bottomMargin: photoBottomStack.overPhoto ? 0 : -6
                    visible: mainWindow.annotateBarShown && !photoBottomStack.landscapeRail
                }
                } // stackColumn
            } // photoBottomStack

            RowLayout {
                id: image2RowLayout
                // On a landscape screen the open and photo buttons float over the empty sides of the
                // photo area instead of taking a row of their own, so the photo gets that height
                readonly property bool overPhoto: frame.width > frame.height
                // Annotate chrome owns the bottom/side rail; keep Start-screen open/camera only.
                visible: cameraScreen.state !== "PhotoAnnotate"
                // While the camera covers this row no finger, key or screen reader may work it
                enabled: !(cameraScreen.visible && cameraScreen.state === "PhotoCapture")
                parent: overPhoto ? clipItem : mainColumnLayout
                z: 20
                anchors.left: overPhoto ? parent.left : undefined
                anchors.right: overPhoto ? parent.right : undefined
                anchors.bottom: overPhoto ? parent.bottom : undefined
                anchors.margins: overPhoto ? 6 : 12
                spacing: 5

                ColumnLayout {
                    Layout.alignment: Qt.AlignLeft
                    RowLayout {
                        OpenFileButton{
                            id: openFeatureButton
                        }
                        Item {
                            Layout.fillWidth: true
                        }
                    }
                }


                // Spacer item
                Item {
                    Layout.fillWidth: true
                }

                RowLayout {
                    id: zoomLayout
                    visible: false // two-finger pinch zooms the photo; the slider only keeps zoomSlider.to
                    width: parent.width
                    height: 40
                    Layout.alignment: Qt.AlignTop | Qt.AlignHCenter

                    Slider {
                        id: zoomSlider
                        Layout.fillWidth: true
                        from: 1
                        to: 7.777
                        //minimumValue: 0.5 // Minimum zoom level
                        //maximumValue: 3.0 // Maximum zoom level
                        value: 1.0 // Default zoom level
                        stepSize: 0.1 // Incremental step for the slider

                        onMoved: {
                            mainImage.scale = value; // pdate the scale of the mainImage based on the slider's value
                            //zoomText.text = "Zoom: " + value.toFixed(2);
                        }
                    }

                    /*Text {
                                id: zoomText
                                text: "Zoom: 1.00" // Initial zoom text
                                color: "white"
                                Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
                            }*/
                }

                Item {
                    Layout.fillWidth: true
                }

                RoundButton {
                    id: addFeatureButton
                    visible: false
                    //text: qsTr("Add")
                    icon.name: "add"
                    icon.source: "qrc:/icons/material/add.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    //Layout.fillWidth: true


                    onClicked: {
                        openFeatureButton.idle = false;
                        //sendFeatureButton.enabled = false;
                        photoFeatureButton.enabled = false;
                        cleanModel = false ; // just add to the model new files
                        fileDialog.open();
                        // Clear any existing rectangles
                        //mainImage.source = ""
                        mainImage.removeRectangles();
                        showMessage(qsTr("Processing the image"))
                        startProcessing();
                    }
                }

                RoundButton {
                    id: removeOneFeatureButton
                    visible: false
                    //text: qsTr("Remove")
                    icon.name: "remove"
                    icon.source: "qrc:/icons/material/remove.svg"
                    icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                    icon.width: 28
                    icon.height: 28
                    //Layout.fillWidth: true


                    onClicked: {
                        // Get the selected index from the ListView
                        var selectedIndex = imageListView.currentIndex;

                        // Check if a valid index is selected
                        if (selectedIndex >= 0) {
                            // Remove the image at the selected index from the model
                            dataController.removeOpenedFileName(imageUrl);
                            mainImage.removeRectangles();
                            imageListView.model.remove(selectedIndex);

                            console.log("deleting current index", selectedIndex)
                            if (imageListView.model.count === 0) { // the last image
                                imageUrl = "";
                            } else {
                                startProcessing();


                                imageListView.currentIndex = selectedIndex > 0 ? selectedIndex - 1 : 0;
                                console.log("new index  index", imageListView.currentIndex)

                                var selectedImageIndex = imageListView.currentIndex;
                                var selectedImage = imageListView.model.get(selectedImageIndex).originalImage; // Assuming your ListModel item has an "image" property

                                imageUrl = selectedImage;
                                console.log("imageListView.model.image AFTER:" <<  selectedImage);
                                controller.currentFileName = selectedImage;
                                dataController.setOpenedImagesProperties(imageUrl, mainImage.sourceSize.width, mainImage.sourceSize.height);
                                qmlSendCurrentImageToRecognize(); // TODO add feature - recognize on click, or add by a button, or in offline mode to not send image
                                setPredictionsChanged(false);
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignRight
                    RowLayout {
                        Item {
                            Layout.fillWidth: true
                        }
                        RoundButton {
                            id: photoFeatureButton
                            icon.name: "photo"
                            icon.source: "qrc:/icons/material/photo.svg"
                            icon.color: Theme.ink // monochrome SVG, tinted for contrast on the light grey buttons
                            icon.width: 28
                            icon.height: 28
                            Layout.preferredHeight: openFeatureButton.height
                            Layout.preferredWidth: openFeatureButton.height
                            Layout.alignment: Qt.AlignRight
                            Layout.rightMargin: 5
                            onClicked: {
                                endSelectionEdit()
                                mainWindow.clearCaptureHandoffFlags()
                                cameraScreen.visible = true;
                                cameraScreen.state = "PhotoCapture"
                            }
                        }
                    }
                }


            }
        }

        SendingPopup {
            id: sendingFilesPopup
            visible: false
            // Over the whole window: the photo's screen moves up to the frame while it is shown,
            // and would cover a list that stayed here
            parent: frame
            z: 100
            topInset: mainWindow.photoChromeShown ? systemBarsInsets.top : 0
            bottomInset: mainWindow.photoChromeShown ? systemBarsInsets.bottom : 0
            leftInset: mainWindow.photoChromeShown ? systemBarsInsets.left : 0
            rightInset: mainWindow.photoChromeShown ? systemBarsInsets.right : 0
        }

        FileDialog {
            id: fileDialog
            visible: false;
            title: qsTr("Please choose image(s)")
            fileMode: FileDialog.OpenFiles
            nameFilters: [ "Image files (*.jpg *.png *.jpeg)"/*, "All files (*)"*/ ]

            onAccepted: {
                selectedImages = [];
                // Photos already in the strip are not opened or recognised again.
                const stripIndexOf = {};
                if (!cleanModel) {
                    for (let row = 0; row < imageListView.model.count; row++)
                        stripIndexOf[String(imageListView.model.get(row).originalImage)] = row;
                }
                const newFiles = [];
                let firstAlreadyOpen = -1;
                for (let f = 0; f < fileDialog.currentFiles.length; f++) {
                    const chosen = fileDialog.currentFiles[f];
                    const stripIndex = stripIndexOf[String(chosen)];
                    if (stripIndex === undefined)
                        newFiles.push(chosen);
                    else if (firstAlreadyOpen < 0)
                        firstAlreadyOpen = stripIndex;
                }
                if (newFiles.length === 0) {
                    openFeatureButton.idle = true;
                    photoFeatureButton.enabled = true;
                    if (firstAlreadyOpen >= 0) {
                        showMessageWithTimer(qsTr("These photos are open already"));
                        imageListView.currentIndex = firstAlreadyOpen;
                        updateAndProcessImage(imageListView.model.get(firstAlreadyOpen).originalImage);
                    }
                    return;
                }
                const chosenCount = newFiles.length;
                const openCount = Math.min(chosenCount, maxPhotosPerOpen);
                for (var i = 0; i < openCount; i++) {
                    selectedImages.push(newFiles[i]);
                }
                if (chosenCount > openCount) {
                    showPopupMessage(qsTr("Too many photos"),
                                     qsTr("Opened the first %1 of %2 photos. Open up to %1 at a time.")
                                     .arg(openCount).arg(chosenCount));
                }

                console.log("imageListView.model.count = ", imageListView.model.count);
                // Update the ListView's model - this will be used after the first image will be sent to backend to resize
                if (cleanModel) {
                    imageListView.model.clear();
                    imageListView.currentIndex = -1;
                    activeImageIndex = 0;
                    dataController.clearOpenedFilesAndPredictions(); // clear data on backend too
                } else if (imageListView.model.count){
                    activeImageIndex = imageListView.model.count; // the last index will be length-1, but we need 1 item from the new files became active
                }

                console.log("qmlProcessFirstImage ",selectedImages[0]);

                //sendingFilesPopup.openWithState("openFiles"); // TODO rename sending Popup because here it is not sending
                //addFileToSendingPopup(selectedImages[0]);

                qmlProcessFirstImage(selectedImages[0], true);
                if (dataController.projectHasModel)
                    startProcessing();
            }
            onRejected: {
                console.log("Canceled")
                drawRectangles(annotations);
                stopProcessing();
                showMessage("");
                openFeatureButton.idle = true;
                photoFeatureButton.enabled = true;
            }

            property var photosPermissionHandler: null

            function openFromPhotoCapture()
            {
                // Ignore gallery/import while a shutter capture is still finding boxes.
                if (mainWindow.captureDetectPending)
                    return
                // Gallery needs media permission separately from camera.
                if (photosPermissionHandler)
                    permissionsManager.photosPermissionFinished.disconnect(photosPermissionHandler)
                photosPermissionHandler = function(success) {
                    permissionsManager.photosPermissionFinished.disconnect(photosPermissionHandler)
                    photosPermissionHandler = null
                    if (!success) {
                        cameraScreen.showPermissionDenied("photos")
                        openFeatureButton.idle = true
                        photoFeatureButton.enabled = true
                        stopProcessing()
                        showMessage("")
                        return
                    }
                    fileDialog.open()
                    if (cameraScreen.state === "PhotoCapture")
                        cameraScreen.state = "PhotoAnnotate"
                }
                permissionsManager.photosPermissionFinished.connect(photosPermissionHandler)
                permissionsManager.checkAndRequestPhotosPermission()
            }
        }

        Connections {
            target: dataController
            function onTheFirstFileSaved(newPath, thumbnailPath) {
                console.log("onTheFirstFileSaved: ", thumbnailPath);

                if (newPath === "") {
                    mainWindow.clearCaptureHandoffFlags()
                    stopProcessing();
                    showMessage("");
                    showMessageWithTimer(qsTr("No message added"));
                    openFeatureButton.idle  = true; // TODO - think maybe it is better to send signal and make these enabled on it
                    photoFeatureButton.enabled = true;
                    return;
                }

                // Keep "Finding things…" while capture detection is still running.
                if (!mainWindow.captureDetectPending) {
                    stopProcessing();
                    showMessage("");
                } else {
                    startProcessing();
                    showMessage(mainWindow.findingMessage);
                }

                // Set the mainImage's source once — do not reload the same gallery path.
                if (String(imageUrl) !== String(newPath))
                    imageUrl = newPath;
                frame.state = frame.lastState;
                imageListView.currentIndex = activeImageIndex;
                console.log("activeImageIndex = ", activeImageIndex);
                console.log("newPath = ", newPath);

                // and now send all images including the first one
                // to the backend for resizing and processing
                console.log("append first image:", newPath, " with index = ", activeImageIndex)
                //imageListView.model.append({ "image": newPath });
                imageListView.model.append({ "originalImage": newPath, "thumbnail": thumbnailPath });
                imageListView.currentIndex = activeImageIndex;

                controller.currentFileName = imageUrl;

                // Capture already started recognizeInBackground; qmlSendCurrentImageToRecognize
                // would emit predictionsNotAskedReady and paint empty boxes first.
                if (!mainWindow.captureDetectPending) {
                    const existing = dataController.getImagesPredictionsByFileName(newPath)
                    if (existing && existing.length > 0) {
                        annotations = existing
                        drawRectangles(annotations)
                    } else {
                        qmlSendCurrentImageToRecognize();
                    }
                }
                //imageUrl = mainImage.source
                // we loaded a new file, set predictions changed to false - as it is from the server,
                // we change it only if we add new annotations in the client
                setPredictionsChanged(false);
                openFeatureButton.idle  = true;
                photoFeatureButton.enabled = true;

                // Only the remaining paths in this open batch — never re-hash photos already
                // in the strip (a capture clears selectedImages to the new photo alone).
                if (selectedImages && selectedImages.length > 1)
                    qmlSendImagesForProcessing(selectedImages, !mainWindow.restoreSkipDetect);
            }
            function onNewImageFileSaved(newPath, thumbnailPath) {
                imageListView.model.append({ "originalImage": newPath, "thumbnail": thumbnailPath });
                addFileToSendingPopup(newPath);
                console.log("newPath:", newPath );
                console.log("thumbnailPath:", newPath );
            }
        }
        Connections {
            target: controller // The context property name of your AiModelController object
            //function onPredictionsReady(predictions) {
            function onPredictionsReady() {
                // Final detector result (including an empty list) — the only paint for a capture.
                // A result for the photo open before the shutter must not end this capture.
                if (!mainWindow.recognitionIsForCapture()) {
                    console.log("Capture: ignoring a result for an earlier photo")
                    return
                }
                // Photos of an open batch are recognised in the background; a result for a
                // photo that is not on screen must not repaint (or end an edit of) this one.
                if (!mainWindow.captureDetectPending
                        && !dataController.lastRecognitionWasFor(controller.currentFileName)) {
                    console.log("Open: result for a photo that is not on screen")
                    return
                }
                if (mainWindow.captureT0 > 0)
                    mainWindow.logCapture("boxes shown")
                mainWindow.captureT0 = 0
                mainWindow.finishCaptureDetection()
                stopProcessing();
                showMessage("");

                var currentFileNameStr = controller.currentFileName;
                console.log("The predictions variable is updated, currentFileNameStr=", currentFileNameStr);
                annotations = dataController.getImagesPredictionsByFileName(currentFileNameStr);
                console.log(annotations.length);
                drawRectangles(annotations);

                openFeatureButton.idle  = true;
                //sendFeatureButton.enabled  = true;
                photoFeatureButton.enabled = true;
            }

            function onPredictionsNotAskedReady() {
                // Capture detection still runs in the background; ignore this empty signal so
                // "Finding things…" and the freeze stay until predictionsComputed.
                if (mainWindow.captureDetectPending || mainWindow.captureHandoff)
                    return
                if (mainWindow.captureT0 > 0)
                    mainWindow.logCapture("boxes shown (none)")
                mainWindow.captureT0 = 0
                mainWindow.finishCaptureDetection()
                stopProcessing();
                showMessage("");

                var currentFileNameStr = controller.currentFileName;
                console.log("The predictions variable is clean, currentFileNameStr=", currentFileNameStr);
                annotations = dataController.getImagesPredictionsByFileName(currentFileNameStr);
                console.log(annotations.length);
                drawRectangles(annotations);

                openFeatureButton.idle  = true;
                //sendFeatureButton.enabled  = true;
                photoFeatureButton.enabled = true;
            }

            // TODO move all these functions inside sending popup, remove Sending popup component here from the code  and create it dinamically
            function fileHashExists(hash) {
                for (let i = 0; i < sendingFilesPopup.listViewModel.count; i++) {
                    if (sendingFilesPopup.listViewModel.get(i).hash === hash) {
                        console.log("File with hash", hash, "already exists.");
                        return true; // The file hash already exists in the model
                    }
                }
                return false; // The file hash does not exist in the model
            }

            function onSendImageToSave(file, hash) {
                console.log("file:", file, ", hash = ", hash);
                if (!fileHashExists(hash)) { // Check if the hash exists before appending
                    startProcessing();
                    var shortFileName = dataController.getFolderAndFileName(file)
                    var status = "start"
                    sendingFilesPopup.listViewModel.append({ fileName: shortFileName, filePath: file, hash: hash, status: status });
                } else {
                    console.log("Skipping file with hash", hash, "as it already exists in the list.");
                }
            }

            function onSendImageToSaveAnswerReady (map, hash, success) {
                stopProcessing();
                showMessageWithTimer(qsTr("Ready"));

                updateFileStatusByHash(hash, true /*photoAnswer*/, success);

                const err = map && map.message ? map.message : ""
                if (success)
                    showMessageWithTimer(qsTr("Image successfully uploaded"))
                else
                    showMessageWithTimer(err.length ? err : qsTr("Image upload failed"))
            }


            function updateFileStatusByHash(hash, photoAnswer, success) {
                for (var i = 0; i < sendingFilesPopup.listViewModel.count; ++i) {
                    var item = sendingFilesPopup.listViewModel.get(i);
                    if (item.hash === hash) {
                        const next = uploadManager
                            ? uploadManager.nextSendRowStatus(item.status, photoAnswer, success)
                            : (success ? (photoAnswer ? "success" : "successAnnotation") : "fail")
                        sendingFilesPopup.listViewModel.setProperty(i, "status", next);
                        break;
                    }
                }
            }

            function onSendAnnotationToSaveAnswerReady(map, hash, success) {
                stopProcessing();
                showMessageWithTimer(qsTr("Ready"));

                openFeatureButton.idle = true;
                photoFeatureButton.enabled = true;

                updateFileStatusByHash(hash, false /*photoAnswer*/, success);
                if (success && map && map.alreadyThere) {
                    const rows = sendingFilesPopup.listViewModel
                    for (let i = 0; i < rows.count; ++i) {
                        if (rows.get(i).hash === hash)
                            rows.setProperty(i, "fileName",
                                             qsTr("%1: already there").arg(rows.get(i).fileName))
                    }
                    showMessageWithTimer(qsTr("Already there: Roboflow kept its boxes"))
                } else if (success) {
                    showMessageWithTimer(qsTr("Successfully uploaded"))
                } else {
                    const err = map && map.message ? map.message : ""
                    showMessageWithTimer(err.length ? err : qsTr("Annotation upload failed"))
                }
            }

            function onSendRunFatalStopped(message) {
                // SendingPopup shows the fatal banner; keep a short status toast only.
                stopProcessing();
                showMessageWithTimer(message)
            }


            function onSaveCapturedPictureReady(path) {
                console.log("delete me ->>> onSaveCapturedPictureReady")
                imageUrl = path;
                frame.state = frame.lastState;
                cameraScreen.visible = false;
            }

            function onStartOfImagesSendingProcessing(messageToUser, hash) {
                // Create the popup if it doesn't exist
                var loadingPopupComponent = Qt.createComponent("qml/sheets/SendingProgressPopup.qml");
                if (loadingPopupComponent.status === Component.Ready) {
                    loadingPopup = loadingPopupComponent.createObject(mainImage, { "parent": mainImage });
                    if (loadingPopup) {
                        loadingPopup.open();
                        loadingPopup.loadingText = messageToUser; // Set the text using the loadingText property
                    }
                }
                console.log(messageToUser);
                showMessageWithTimer(messageToUser);
            }

            function onProgressInImagesSendingProcessing(messageToUser, hash) {
                // Update the loading message if the popup exists
                if (loadingPopup) {
                    loadingPopup.loadingText = messageToUser;
                }
                console.log(messageToUser);
                showMessageWithTimer(messageToUser);
            }

            function onEndOfImagesSendingProcessing(messageToUser, hash) {
                // Close and destroy the popup if it exists
                if (loadingPopup) {
                    loadingPopup.loadingText = messageToUser;
                    showMessageWithTimer(messageToUser);
                    //loadingPopup.close();
                    // loadingPopup.destroy();
                    //loadingPopup = null;
                }
                console.log(messageToUser);
            }

        }

        Timer {
            id: storeCapturedPhotoTimer
            property string path
            interval: 50
            onTriggered: cameraScreenConnections.storeCapturedPhoto(path)
        }

        Connections {
            id: cameraScreenConnections
            target: cameraScreen

            function contentUriToFileUri(contentUri) {
                return dataController.contentUriToFileUri(contentUri);
                // QUrl::fromLocalFile(
                // Replace 'primary%3A' with 'storage/emulated/0/' and decode URI components
                //return decodeURIComponent(contentUri.replace("content://com.android.externalstorage.documents/document/primary%3A", "file:///storage/emulated/0/"));
            }

            function fileUriToContentUri(fileUri) {
                //isLocalFile
                return dataController.fileUriToContentUri(fileUri);
                // urlToLocalFileOrQrc
                // Replace 'storage/emulated/0/' with 'primary%3A' and encode URI components
                //return encodeURIComponent(fileUri.replace("file:///storage/emulated/0/", "content://com.android.externalstorage.documents/document/primary%3A"));
            }

            function onQmlCapturedImageSavedSignal(path) {
                // One new photo only — do not keep the previous open/restore batch.
                firstBoxesCelebration.dismissOnInteraction()
                selectedImages = []
                console.log("onQmlCapturedImageSavedSignal path",path)
                if (path === "") {
                    console.log("onQmlCapturedImageSavedSignal path is empty")
                    mainWindow.captureT0 = 0
                    mainWindow.clearCaptureHandoffFlags()
                    mainWindow.restorePhotoBeforeCapture()
                    return
                }

                mainWindow.logCapture("annotate handoff")
                mainWindow.captureHandoff = true
                mainWindow.captureDetectPending = dataController.projectHasModel
                // Keep the frozen viewfinder until the gallery copy is Ready+painted.
                // Do not point imageUrl at the temp crop (that ended the freeze too early).
                mainWindow.captureHandoffPath = ""
                mainImage.removeRectangles();
                frame.state = frame.lastState;
                if (dataController.projectHasModel) {
                    startProcessing();
                    showMessage(mainWindow.findingMessage);
                }
                storeCapturedPhotoTimer.path = path;
                storeCapturedPhotoTimer.start();
            }

            function storeCapturedPhoto(path) {
                console.log("qml save Captured Image path",path)
                mainWindow.logCapture("gallery copy start")
                var uriPath = fileUriToContentUri(path);
                console.log("qml save Captured Image uriPath",uriPath)
                console.log("imageListView.model.count before saveCopyOfImageFromQml = ", imageListView.model.count);
                var newImage = dataController.saveCopyOfImageFromQml(path);
                mainWindow.logCapture("gallery copy done")
                mainWindow.forgetPhotoBeforeCapture()
                mainWindow.captureHandoff = true
                mainWindow.captureHandoffPath = newImage
                // Single load of the persisted capture — freeze stays until this paints.
                imageUrl = newImage;
                frame.state = frame.lastState;

                console.log("Before removing the image ", uriPath);
                qmlRemoveImage(uriPath)
                console.log("After removing the image ", uriPath);
                console.log("imageListView.model.count = ", imageListView.model.count);
                activeImageIndex = imageListView.model.count;

                console.log("qmlProcessFirstImage ", newImage)
                mainWindow.logCapture("process start")
                mainWindow.captureDetectPending = dataController.projectHasModel
                selectedImages = [newImage]
                qmlProcessFirstImage(newImage, true);
                if (dataController.projectHasModel) {
                    startProcessing();
                    showMessage(mainWindow.findingMessage);
                }
                Qt.callLater(mainWindow.endCaptureHandoffIfReady)
            }
        }


        //}

        /*         Item {
                id: secondPage

                //anchors.fill: parent
                anchors.margins: 16

                visible: true
                width: 640
                height: 480


                //Frame {

                    Rectangle
                    {
                        id: bgRect
                        color: "white"
                        anchors.fill: videoOutput
                    }

                    CaptureSession {
                        imageCapture : ImageCapture {
                            id: imageCapture
                            onImageCaptured: {
                                photoPreview.visible = true
                            }
                        }
                        camera: Camera {
                            id: camera
                            active: true
                        }

                        videoOutput: videoOutput
                    }
                    VideoOutput {
                        id: videoOutput
                        anchors.fill: parent

                        MouseArea {
                            anchors.fill: parent;
                            onClicked: imageCapture.capture();
                        }
                    }

                    Image {
                        id: photoPreview
                        source: imageCapture.preview // always shows the last captured image
                    }

                    Canvas {
                        id: canvas
                        anchors.fill: parent
                        visible: false
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.drawImage(photoPreview, 0, 0, width, height);
                            var dataUrl = canvas.toDataURL("image/jpeg");
                            console.log(dataUrl);
                        }
                    }

                    Button {
                        id: getBase64
                        text: "Encode Base64"
                        onClicked: {
                            canvas.requestPaint()
                            photoPreview.visible = false
                        }
                    }

                    RoundButton {
                        id: capture
                        height: 45
                        width: height
                        // The shutter
                        contentItem: Rectangle {
                            radius: width / 2
                            color: "transparent"
                            border.color: "black"
                            border.width: 3
                        }
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: parent.height * 0.05
                        anchors.horizontalCenter: parent.horizontalCenter
                        palette.button: "white"
                        onClicked: imageCapture.capture()
                    }

               // }


            }*/
        /* } // SwipeView

            PageIndicator {
            id: indicator
            count: swipeView.count
            currentIndex: swipeView.currentIndex

            anchors.bottom: swipeView.bottom
            anchors.horizontalCenter: parent.horizontalCenter

        }*/
    }

    CopyPhotoSheet {
        id: copyPhotoSheet
        parent: Overlay.overlay
        onChosen: (projectId, name) => mainWindow.copyPhotos(photoMenuSheet.paths, projectId, name)
    }

    ProjectModelSheet {
        id: projectModelSheet
        parent: Overlay.overlay
    }

    // A model a person adds joins no project by itself
    Connections {
        target: packManager

        function onPackAdded(id) {
            // Later: the wizard that added it is still open, and closes itself first
            Qt.callLater(() => {
                if (dataController.currentProject > 0 && !dataController.isModelOfProject(id))
                    projectModelSheet.ask(id, packManager.packInfo(id).name || id)
            })
        }
    }

    PackPickerSheet {
        id: packPicker
        onProjectChosen: projectId => mainWindow.openProjectFromTitle(projectId)
        onProjectsRequested: mainWindow.showProjects()
        onModelsRequested: actionsMenu.activateEntry("models")
        parent: Overlay.overlay
        // A box left in edit mode is saved into the project it was drawn in
        onOpenedChanged: {
            if (opened)
                mainWindow.endSelectionEdit()
        }
        onRefusedWhileSending: mainWindow.showMessageWithTimer(qsTr("Wait until the photos are sent"))
        onModelTappedInProject: (packId, name) => projectModelSheet.ask(packId, name)
    }

    AllPhotosPage {
        id: allPhotosPage
        parent: Overlay.overlay
        onPhotoChosen: (path, filter) => {
            close()
            mainWindow.setStripFilter(filter)
            mainWindow.openListedPhoto(path)
        }
        // The same sheets and functions as the menu of one photo, with their questions and Undo
        onCopyRequested: paths => {
            photoMenuSheet.paths = paths
            copyPhotoSheet.show()
        }
        onSendRequested: paths => actionsMenu.openSendSheet(paths)
        onRemoveRequested: paths => mainWindow.removeFromStrip(paths, true)
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: Overlay.overlay
        anchorMode: "corner"
    }

    AboutSheet {
        id: aboutSheet
        parent: Overlay.overlay
        onLicensesRequested: {
            aboutSheet.close()
            licensesSheet.open()
        }
    }

    LicensesSheet {
        id: licensesSheet
        // Opened from About, so Back returns there
        onBackedOut: aboutSheet.open()
        parent: Overlay.overlay
    }

    PhotoMenuSheet {
        id: photoMenuSheet
        parent: Overlay.overlay
        onCopyRequested: copyPhotoSheet.show()
        onClearRequested: mainWindow.clearAnnotationsOf(paths)
        onRemoveRequested: {
            if (mainWindow.stripSelecting && mainWindow.stripSelectedCount > 0)
                mainWindow.removeSelectedPhotos(false)
            else
                mainWindow.removeCurrentPhoto(false)
        }
        onDeviceRemoveRequested: anchor => {
            if (mainWindow.stripSelecting && mainWindow.stripSelectedCount > 0)
                removePhotosSheet.openFrom(anchor)
            else
                removePhotoSheet.openFrom(anchor)
        }
    }

    KSheet {
        id: clearCacheSheet
        objectName: "clearCacheSheet"
        parent: Overlay.overlay
        title: qsTr("Clear the cache?")
        anchorMode: "corner"

        Text {
            Layout.fillWidth: true
            text: qsTr("Removes only the thumbnails %1 made. Your photos, boxes and the gallery stay. Thumbnails are made again when photos open.").arg(brandAppName)
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "clearCacheCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: clearCacheSheet.close()
            }
            KButton {
                objectName: "clearCacheConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: qsTr("Clear")
                onClicked: {
                    clearCacheSheet.close()
                    dataController.clearCache()
                }
            }
        }
    }

    KSheet {
        id: removePhotosSheet
        objectName: "removePhotosSheet"
        parent: Overlay.overlay
        title: qsTr("Remove %n photo(s) from the device?", "", mainWindow.stripSelectedCount)
        anchorMode: "corner"
        property int boxes: 0
        property string others: ""
        property bool toTrash: false
        onAboutToShow: {
            toTrash = deviceFileDeleter.goesToTrash(Object.keys(mainWindow.stripSelected))
            boxes = dataController.boxesInAllProjects(Object.keys(mainWindow.stripSelected))
            others = mainWindow.otherProjectsOf(Object.keys(mainWindow.stripSelected))
        }

        Text {
            Layout.fillWidth: true
            text: (removePhotosSheet.toTrash
                   ? qsTr("The files go to the trash of the device, and the photos leave every project. Brought back from the trash, they come without their boxes.")
                   : qsTr("The files are deleted from this device for good, and the photos leave every project."))
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "removePhotosOthers"
            Layout.fillWidth: true
            visible: removePhotosSheet.others !== ""
            text: qsTr("These projects lose photos and their boxes too: %1").arg(removePhotosSheet.others)
            color: Theme.dangerText
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "removePhotosBoxes"
            Layout.fillWidth: true
            visible: removePhotosSheet.boxes > 0
            text: qsTr("Boxes deleted with it, in all projects: %1").arg(removePhotosSheet.boxes)
            color: Theme.dangerText
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "removePhotosCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: removePhotosSheet.close()
            }
            KButton {
                objectName: "removePhotosConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: removePhotosSheet.toTrash ? qsTr("Move to trash") : qsTr("Delete")
                onClicked: {
                    removePhotosSheet.close()
                    removeSelectedPhotos(true)
                }
            }
        }
    }

    KSheet {
        id: removePhotoSheet
        objectName: "removePhotoSheet"
        parent: Overlay.overlay
        title: qsTr("Remove this photo from the device?")
        anchorMode: "corner"
        property string others: ""
        property int boxes: 0
        property bool toTrash: false
        onAboutToShow: {
            const index = imageListView.currentIndex
            toTrash = index >= 0 && index < imageListView.model.count
                    && deviceFileDeleter.goesToTrash([String(imageListView.model.get(index).originalImage)])
            boxes = index >= 0 && index < imageListView.model.count
                    ? dataController.boxesInAllProjects([String(imageListView.model.get(index).originalImage)])
                    : 0
            others = index >= 0 && index < imageListView.model.count
                    ? mainWindow.otherProjectsOf([String(imageListView.model.get(index).originalImage)])
                    : ""
        }

        Text {
            Layout.fillWidth: true
            text: (removePhotoSheet.toTrash
                   ? qsTr("The file goes to the trash of the device, and the photo leaves every project. Brought back from the trash, it comes without its boxes.")
                   : qsTr("The file is deleted from this device for good, and the photo leaves every project."))
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "removePhotoOthers"
            Layout.fillWidth: true
            visible: removePhotoSheet.others !== ""
            text: qsTr("These projects lose the photo and its boxes too: %1").arg(removePhotoSheet.others)
            color: Theme.dangerText
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        Text {
            objectName: "removePhotoBoxes"
            Layout.fillWidth: true
            visible: removePhotoSheet.boxes > 0
            text: qsTr("Boxes deleted with it, in all projects: %1").arg(removePhotoSheet.boxes)
            color: Theme.dangerText
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "removePhotoCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: removePhotoSheet.close()
            }
            KButton {
                objectName: "removePhotoConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: removePhotoSheet.toTrash ? qsTr("Move to trash") : qsTr("Delete")
                onClicked: {
                    removePhotoSheet.close()
                    removeCurrentPhoto(true)
                }
            }
        }
    }

    // A disk without a trash: deleting there is for good, so it is asked separately
    KSheet {
        id: noTrashSheet
        objectName: "noTrashSheet"
        parent: Overlay.overlay
        title: qsTr("Could not move to the trash")
        anchorMode: "corner"
        property int files: 0

        function ask(count) {
            files = count
            open()
        }

        Text {
            Layout.fillWidth: true
            text: qsTr("%n file(s) are still on this device: their disk may have no trash. Deleted for good, they cannot be brought back, and the photos leave every project.", "", noTrashSheet.files)
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "noTrashCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: noTrashSheet.close()
            }
            KButton {
                objectName: "noTrashConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: qsTr("Delete for good")
                onClicked: {
                    noTrashSheet.close()
                    deviceFileDeleter.deleteRefusedForGood()
                }
            }
        }
    }

    // Photos were removed, or their boxes: one tap gives them back
    Rectangle {
        objectName: "removePhotosUndoPill"
        parent: Overlay.overlay
        visible: mainWindow.removedPhotos !== null || mainWindow.clearedPhotos !== null
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        anchors.top: parent ? parent.top : undefined
        anchors.topMargin: (mainWindow.photoLandscape ? systemBarsInsets.top : mainWindow.viewStart)
                           + Theme.space2
        width: removedPhotosRow.implicitWidth + Theme.space3 * 2
        height: Theme.tapTarget
        radius: height / 2
        color: Qt.alpha(Theme.photoChrome, 0.85)

        Row {
            id: removedPhotosRow
            anchors.centerIn: parent
            spacing: Theme.space3
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: mainWindow.removedPhotos
                      ? (mainWindow.removedPhotos.boxes > 0
                         ? qsTr("Removed with %n box(es)", "", mainWindow.removedPhotos.boxes)
                         : qsTr("Removed %n photo(s) from this project", "", mainWindow.removedPhotos.paths.length))
                      : qsTr("Cleared the boxes of %n photo(s)", "",
                             mainWindow.clearedPhotos ? mainWindow.clearedPhotos.length : 0)
                color: Theme.photoInk
                font.pixelSize: Theme.fontCaption
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Undo")
                color: Theme.bracket
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
            }
        }
        MouseArea {
            anchors.fill: parent
            onClicked: mainWindow.removedPhotos ? mainWindow.undoRemovePhotos()
                                               : mainWindow.undoClearAnnotations()
        }
    }

    // Registration opens over any screen; Cancel / Back dismisses it and changes nothing else.
    RegistrationDialog {
        id: registrationDialog
        parent: Overlay.overlay
    }

    onClosing: {
        // Android back: navigate camera states. Desktop window close / Cmd+Q must quit.
        if (Qt.platform.os !== "android")
            return

        console.log("Back button captured - !!!!!, cameraScreen.state = ", cameraScreen.state)

        if (registrationDialog.visible) {
            close.accepted = false
            registrationDialog.abandon()
            return
        }
        // The list of a send covers the screen: Back does what OK does, and nothing while photos go
        if (sendingFilesPopup.visible) {
            close.accepted = false
            sendingFilesPopup.dismiss()
            return
        }
        if (photoInfoSheet.opened) {
            close.accepted = false
            photoInfoSheet.close()
            return
        }
        if (aboutSheet.opened) {
            close.accepted = false
            aboutSheet.goBack()
            return
        }
        if (licensesSheet.opened) {
            close.accepted = false
            licensesSheet.goBack()
            return
        }
        if (allPhotosPage.opened) {
            close.accepted = false
            allPhotosPage.goBack()
            return
        }
        // Over the list of projects when opened from a project's page, so asked first
        if (projectClassesSheet.opened) {
            close.accepted = false
            projectClassesSheet.goBack()
            return
        }
        if (projectsSheet.opened) {
            close.accepted = false
            projectsSheet.goBack()
            return
        }
        for (const sheet of [noDestinationSheet, photoMenuSheet, copyPhotoSheet, projectModelSheet, clearCacheSheet, noTrashSheet, sendAnnotationAgainDialog]) {
            if (sheet.opened) {
                close.accepted = false
                sheet.close()
                return
            }
        }
        if (removePhotoSheet.opened) {
            close.accepted = false
            removePhotoSheet.close()
            return
        }
        if (removePhotosSheet.opened) {
            close.accepted = false
            removePhotosSheet.close()
            return
        }
        // Back leaves strip selection and keeps every photo.
        if (stripSelecting) {
            close.accepted = false
            endStripSelection()
            return
        }
        if (typeof dialog !== "undefined" && dialog && dialog.opened) {
            close.accepted = false
            dialog.close()
            return
        }
        if (packPicker.opened || packPicker.overlayOpen) {
            close.accepted = false
            packPicker.close()
            return
        }
        // Selected annotation box (handles shown): first back keeps the box and leaves edit mode.
        if (cameraScreen.state === "PhotoAnnotate" && selectedRectangle != null) {
            close.accepted = false
            endSelectionEdit()
            return
        }
        // Back on the capture preview drops the shot, like Retake.
        if (cameraScreen.state === "PhotoPreview") {
            close.accepted = false
            cameraScreen.dropCurrentCapture()
            cameraScreen.state = "PhotoCapture"
            return
        }
        // Shutter to boxes: the capture owns the screen; Back waits until it ends.
        if (cameraScreen.captureInFlight()) {
            close.accepted = false
            return
        }
        if (frame.cameraScreenVisible === true) {
            close.accepted = false
            cameraScreen.state = "PhotoAnnotate"
        } else {
            close.accepted = false
            cameraScreen.state = "PhotoCapture"
        }
    }
}
