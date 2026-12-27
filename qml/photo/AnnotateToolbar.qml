import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// PhotoV2.dc.html bottom row, under the thumbnails, like a phone gallery: Camera, Open a
// photo, Photo info, and the photo's own actions at the far edge. Icons only. In landscape the same
// actions stand in a column on the photo's right side.
Item {
    id: root
    property bool landscape: false
    property int iconRotation: 0
    property int iconRotateMs: 250

    signal camera()
    signal openPhoto()
    signal info(var anchor)
    signal actionsRequested(var anchor)

    // Left to right in portrait, top to bottom in landscape
    readonly property var actions: [
        { name: "photoCameraButton", icon: "photo_camera.svg", label: qsTr("Camera") },
        { name: "photoOpenButton", icon: "photo_library.svg", label: qsTr("Open a photo") },
        { name: "photoInfoButton", icon: "info.svg", label: qsTr("Photo info") },
        { name: "photoActionsButton", icon: "more_horiz.svg", label: qsTr("Photo actions") }
    ]

    function trigger(index, anchor) {
        if (index === 0)
            root.camera()
        else if (index === 1)
            root.openPhoto()
        else if (index === 2)
            root.info(anchor)
        else
            root.actionsRequested(anchor)
    }

    GridLayout {
        anchors.fill: parent
        anchors.leftMargin: root.landscape ? 0 : Theme.space2
        anchors.rightMargin: root.landscape ? 0 : Theme.space2
        // Landscape: first icon clears the status bar across the top.
        anchors.topMargin: root.landscape
                           ? ((typeof systemBarsInsets !== "undefined" ? systemBarsInsets.top : 0)
                              + Theme.space2)
                           : 0
        anchors.bottomMargin: root.landscape
                              ? ((typeof systemBarsInsets !== "undefined" ? systemBarsInsets.bottom : 0)
                                 + Theme.space2)
                              : 0
        flow: root.landscape ? GridLayout.TopToBottom : GridLayout.LeftToRight
        rows: root.landscape ? root.actions.length : 1
        columns: root.landscape ? 1 : root.actions.length
        rowSpacing: 0
        columnSpacing: 0

        Repeater {
            model: root.actions
            Item {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.fillHeight: true
                KButton {
                    objectName: modelData.name
                    anchors.centerIn: parent
                    width: 64
                    height: 48
                    variant: "icon"
                    overPhoto: true
                    iconSource: "qrc:/icons/material/" + modelData.icon
                    Accessible.name: modelData.label
                    rotation: root.iconRotation
                    // Lock Open a photo while a shutter capture is still finding boxes.
                    readonly property bool importLocked: modelData.name === "photoOpenButton"
                            && typeof mainWindow !== "undefined" && mainWindow
                            && mainWindow.captureDetectPending
                    enabled: !importLocked
                    // Snap while hidden so capture→annotate does not tween from 0; animate
                    // only once the bar is on screen (phone turn).
                    Behavior on rotation {
                        enabled: root.visible
                        RotationAnimation {
                            duration: root.iconRotateMs
                            direction: RotationAnimation.Shortest
                        }
                    }
                    onClicked: {
                        if (importLocked)
                            return
                        root.trigger(index, this)
                    }
                }
            }
        }
    }
}
