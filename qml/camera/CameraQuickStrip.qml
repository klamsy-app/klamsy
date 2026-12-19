import "../.."
import ".."
import QtQuick
import QtCore
import QtQuick.Controls
import QtQuick.Controls.impl
import "cameraframe.js" as CameraFrame

// Sliding camera quick-settings strip (portrait horizontal / landscape vertical).
// Persists grid, timer, aspect and quality under Settings category "Camera".
Item {
    id: stripRoot

    property bool landscape: false
    property bool open: false
    // FlashControl instance: next() / mode / iconSource / flashSupported / activeMode
    property var flashControl: null
    signal captureQualityChanged(string quality)
    signal requestRatioPill()
    signal closed()

    property alias gridEnabled: cameraSettings.gridEnabled
    property alias timerSeconds: cameraSettings.timerSeconds
    property alias aspect: cameraSettings.aspect
    property alias quality: cameraSettings.quality

    readonly property var timerSteps: [0, 3, 10]
    readonly property var qualitySteps: ["High", "Medium", "Low"]
    readonly property int stripThickness: 56
    readonly property int itemSize: Theme.tapTarget
    readonly property int animMs: 150
    readonly property real stripChromeOpacity: 0.8

    Settings {
        id: cameraSettings
        category: "Camera"
        property bool gridEnabled: false
        property int timerSeconds: 0
        property string aspect: "4:3"
        property string quality: "High"
    }

    function cycleTimer() {
        const steps = stripRoot.timerSteps
        const idx = steps.indexOf(cameraSettings.timerSeconds)
        const next = (idx < 0 || idx >= steps.length - 1) ? 0 : idx + 1
        cameraSettings.timerSeconds = steps[next]
    }

    function timerLabel() {
        const seconds = cameraSettings.timerSeconds
        if (seconds === 3)
            return qsTr("Timer: 3 s")
        if (seconds === 10)
            return qsTr("Timer: 10 s")
        return qsTr("Timer: Off")
    }

    function timerIcon() {
        const seconds = cameraSettings.timerSeconds
        if (seconds === 3)
            return "qrc:/icons/material/timer_3_alt_1.svg"
        if (seconds === 10)
            return "qrc:/icons/material/timer_10_alt_1.svg"
        return "qrc:/icons/material/timer_off.svg"
    }

    function aspectLabel(ratio) {
        return CameraFrame.displayLabel(ratio || "4:3")
    }

    function qualityLabel() {
        const q = (cameraSettings.quality || "High").toString()
        if (q === "Medium" || q === "Low" || q === "High")
            return q
        return "High"
    }

    function cycleQuality() {
        const steps = stripRoot.qualitySteps
        const current = qualityLabel()
        const idx = steps.indexOf(current)
        const next = (idx < 0 || idx >= steps.length - 1) ? 0 : idx + 1
        cameraSettings.quality = steps[next]
        stripRoot.captureQualityChanged(cameraSettings.quality)
    }

    function cycleGrid() {
        cameraSettings.gridEnabled = !cameraSettings.gridEnabled
    }

    function openStrip() { open = true }
    function closeStrip() {
        open = false
        closed()
    }
    function toggle() {
        if (open)
            closeStrip()
        else
            openStrip()
    }

    readonly property int iconRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return -deviceOrientation.rotation
    }
    readonly property int iconRotateMs: 250
    readonly property real flashUnavailableOpacity: 0.4

    component StripItem: Item {
        id: itemRoot
        property string objectNameValue: ""
        property url iconSource: ""
        property string label: ""
        property bool active: false
        property bool showCloseBacking: false
        property bool itemVisible: true
        property bool interactive: true
        property real contentOpacity: 1.0
        signal tapped()

        width: itemVisible ? stripRoot.itemSize : 0
        height: itemVisible ? stripRoot.itemSize : 0
        visible: itemVisible
        objectName: objectNameValue
        clip: true
        rotation: stripRoot.iconRotation
        Behavior on rotation {
            RotationAnimation {
                duration: stripRoot.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }

        Rectangle {
            anchors.centerIn: parent
            width: Theme.space5
            height: Theme.space5
            radius: width / 2
            color: Qt.alpha(Theme.photoInk, 0.2)
            visible: itemRoot.showCloseBacking
        }

        Column {
            anchors.centerIn: parent
            spacing: 0
            opacity: itemRoot.contentOpacity
            IconImage {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: itemRoot.iconSource.toString() !== ""
                source: itemRoot.iconSource
                sourceSize.width: 24
                sourceSize.height: 24
                color: itemRoot.active ? Theme.bracket : Theme.photoInk
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: itemRoot.label !== ""
                text: itemRoot.label
                color: itemRoot.active ? Theme.bracket : Theme.photoInk
                font.pixelSize: Theme.fontCaption
                font.weight: Font.ExtraBold
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: itemRoot.interactive
            onClicked: itemRoot.tapped()
        }
    }

    Item {
        id: stripHost
        objectName: "cameraQuickStrip"
        anchors.fill: parent
        clip: true
        opacity: stripRoot.open ? 1 : 0
        enabled: stripRoot.open
        z: 8

        Behavior on opacity {
            NumberAnimation { duration: stripRoot.animMs }
        }

        Rectangle {
            id: stripBody
            color: Qt.alpha(Theme.photoChrome, stripRoot.stripChromeOpacity)
            radius: stripRoot.landscape ? width / 2 : height / 2

            width: stripRoot.landscape ? stripRoot.stripThickness
                                       : Math.max(0, stripHost.width)
            height: stripRoot.landscape ? Math.max(0, stripHost.height)
                                        : stripRoot.stripThickness

            x: stripRoot.landscape ? 0 : (stripRoot.open ? 0 : stripHost.width)
            y: stripRoot.landscape
               ? (stripRoot.open ? 0 : stripHost.height)
               : Math.max(0, (stripHost.height - height) / 2)

            Behavior on x {
                enabled: !stripRoot.landscape
                NumberAnimation { duration: stripRoot.animMs }
            }
            Behavior on y {
                enabled: stripRoot.landscape
                NumberAnimation { duration: stripRoot.animMs }
            }

            Flickable {
                id: flick
                anchors.fill: parent
                anchors.margins: Theme.space1
                contentWidth: stripRoot.landscape ? width : itemsGrid.implicitWidth
                contentHeight: stripRoot.landscape ? itemsGrid.implicitHeight : height
                flickableDirection: stripRoot.landscape ? Flickable.VerticalFlick
                                                        : Flickable.HorizontalFlick
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Grid {
                    id: itemsGrid
                    columns: stripRoot.landscape ? 1 : 6
                    rows: stripRoot.landscape ? 6 : 1
                    flow: stripRoot.landscape ? Grid.TopToBottom : Grid.LeftToRight
                    // Centred along the strip when the items fit; scrolls from the start otherwise.
                    x: Math.max(0, (flick.width - implicitWidth) / 2)
                    y: Math.max(0, (flick.height - implicitHeight) / 2)

                    StripItem {
                        objectNameValue: "quickFlash"
                        // Always present; dimmed and inert when the camera has no flash/torch.
                        readonly property bool flashReady: !!(stripRoot.flashControl
                                                              && stripRoot.flashControl.flashSupported)
                        iconSource: stripRoot.flashControl
                                    ? stripRoot.flashControl.iconSource
                                    : "qrc:/icons/material/flash_off.svg"
                        active: flashReady && stripRoot.flashControl
                                && stripRoot.flashControl.activeMode
                        interactive: flashReady
                        contentOpacity: flashReady ? 1.0 : stripRoot.flashUnavailableOpacity
                        onTapped: {
                            if (flashReady && stripRoot.flashControl)
                                stripRoot.flashControl.next()
                        }
                    }
                    StripItem {
                        objectNameValue: "quickTimer"
                        iconSource: stripRoot.timerIcon()
                        active: stripRoot.timerSeconds > 0
                        onTapped: stripRoot.cycleTimer()
                    }
                    StripItem {
                        objectNameValue: "quickRatio"
                        label: stripRoot.aspectLabel(stripRoot.aspect)
                        onTapped: stripRoot.requestRatioPill()
                    }
                    StripItem {
                        objectNameValue: "quickQuality"
                        label: stripRoot.qualityLabel()
                        active: stripRoot.qualityLabel() !== "High"
                        onTapped: stripRoot.cycleQuality()
                    }
                    StripItem {
                        objectNameValue: "quickGrid"
                        iconSource: stripRoot.gridEnabled
                                    ? "qrc:/icons/material/grid_on.svg"
                                    : "qrc:/icons/material/grid_off.svg"
                        active: stripRoot.gridEnabled
                        onTapped: stripRoot.cycleGrid()
                    }
                    StripItem {
                        objectNameValue: "quickClose"
                        iconSource: "qrc:/icons/material/close.svg"
                        showCloseBacking: true
                        onTapped: stripRoot.closeStrip()
                    }
                }
            }
        }
    }
}
