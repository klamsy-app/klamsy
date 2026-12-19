import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// Shows one of the eight mascot poses by name (hello, camera, drawing, oops,
// backpack, parcel, searching, yay). Hidden when the brand theme has mascot: false.
Item {
    id: root
    property string pose: "hello"
    property bool show: Theme.mascot
    // Set false to load the SVG on the GUI thread (e.g. tour chrome that must paint with its frame).
    property bool asynchronous: true
    readonly property alias status: poseImage.status

    visible: show && poseSource !== ""
    implicitWidth: 120
    implicitHeight: 144

    readonly property var poseNames: [
        "hello", "camera", "drawing", "oops",
        "backpack", "parcel", "searching", "yay"
    ]

    readonly property url poseSource: {
        if (poseNames.indexOf(pose) < 0)
            return ""
        return Qt.resolvedUrl(pose + ".svg")
    }

    Image {
        id: poseImage
        anchors.fill: parent
        source: root.poseSource
        fillMode: Image.PreserveAspectFit
        asynchronous: root.asynchronous
        cache: true
        sourceSize.width: 200
        sourceSize.height: 240
    }
}
