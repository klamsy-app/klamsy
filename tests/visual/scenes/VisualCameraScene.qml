import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Camera chrome: real PhotoCaptureControls over a fixture viewfinder (no live camera).
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "default"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property string targetObjectName: {
        if (variant === "quick-strip")
            return "cameraQuickStrip"
        if (variant === "ratio-pill")
            return "cameraRatioPill"
        if (variant === "menu" || (deviceOrientation && deviceOrientation.rotation !== 0
                                   && variant === "default"))
            return variant === "menu" ? "actionsMenuRotatedPanel" : "cameraMoreButton"
        return "cameraPackChip"
    }

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    readonly property int deviceRotation: deviceOrientation ? deviceOrientation.rotation : 0
    readonly property int chromeStrip: 64
    readonly property int viewStart: {
        const top = (typeof systemBarsInsets !== "undefined" && systemBarsInsets)
                    ? systemBarsInsets.top : 0
        return top + chromeStrip
    }
    readonly property var viewfinderFrame: CameraFrame.frameRect(
        capture.aspect || "4:3", width, height, viewStart, width > height)

    // Stand-in for Main.qml's image list so lastPhotoThumbnail has count > 0.
    QtObject {
        id: imageListView
        property int currentIndex: 0
        property ListModel model: ListModel {
            Component.onCompleted: {
                append({
                    "thumbnail": fixturePhotoUrl,
                    "originalImage": fixturePhotoUrl
                })
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
        z: 0
    }

    Image {
        id: viewfinder
        objectName: "cameraMediaStage"
        x: frame.viewfinderFrame.x
        y: frame.viewfinderFrame.y
        width: frame.viewfinderFrame.width
        height: frame.viewfinderFrame.height
        source: fixtureViewfinderUrl
        fillMode: Image.PreserveAspectCrop
        asynchronous: false
        cache: true
        z: 0
    }

    PhotoCaptureControls {
        id: capture
        anchors.fill: parent
        z: 2
        captureSession: null
        viewfinderRect: Qt.rect(viewfinder.x, viewfinder.y, viewfinder.width, viewfinder.height)
        // Two dummy entries: SwitchCameraButton shows without MediaDevices / Camera.
        switchCameraChoicesOverride: [{}, {}]
    }

    // Ids must be actionsMenu / packPicker so PhotoCaptureControls free-name
    // lookups resolve (same as Main.qml). Settings opens via createComponent.
    ActionsMenu {
        id: actionsMenu
        parent: frame
        context: "camera"
        preferRotatedOverlay: true
        showPhotoHeader: frame.deviceRotation !== 0
        photoHeaderSubtitle: capture.packChipLabel
        openSettingsUi: true
        function confirmClearAnnotations() {}
        function openSendSheet() {}
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
        onEditClassesRequested: {
            const component = Qt.createComponent(Qt.resolvedUrl("VisualCameraPackEdit.qml"))
            if (component.status === Component.Ready) {
                const dlg = component.createObject(frame)
                if (dlg)
                    dlg.openFor(packManager.activeId || "robo")
            } else {
                console.warn("pack edit create failed:", component.errorString())
            }
        }
        onAddPackRequested: actionsMenu.openSettings("models")
    }

    function findNamed(root, name) {
        if (!root)
            return null
        if (root.objectName === name)
            return root
        if (root.contentItem) {
            const inContent = findNamed(root.contentItem, name)
            if (inContent)
                return inContent
        }
        const kids = root.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const found = findNamed(kids[i], name)
                if (found)
                    return found
            }
        }
        return null
    }

    function openQuickStrip() {
        const host = findNamed(capture, "cameraQuickStrip")
        if (host && host.parent && typeof host.parent.openStrip === "function")
            host.parent.openStrip()
    }

    Timer {
        interval: 60
        running: true
        repeat: false
        onTriggered: {
            if (variant === "long-pack-name" && packManager && packManager.activate)
                packManager.activate("builtin")
            if (variant === "quick-strip")
                frame.openQuickStrip()
            if (variant === "ratio-pill")
                capture.ratioPillOpen = true
            if (variant === "menu") {
                const more = frame.findNamed(capture, "cameraMoreButton")
                actionsMenu.context = "camera"
                actionsMenu.showPhotoHeader = frame.deviceRotation !== 0
                actionsMenu.photoHeaderSubtitle = capture.packChipLabel
                actionsMenu.forceOpenFrom(more)
                menuReady.ticks = 0
                menuReady.start()
                return
            }
            Qt.callLater(function() { frame.ready = true })
        }
    }

    Timer {
        id: menuReady
        interval: 80
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            if (actionsMenu.overlayOpen || ticks > 12) {
                stop()
                frame.ready = true
            }
        }
    }
}
