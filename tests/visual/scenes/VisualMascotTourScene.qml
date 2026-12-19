import QtQuick
import QtQuick.Controls
import "../../../qml"

// MascotTour at the hello step with camera chrome targets present.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "hello"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property string targetObjectName: "mascotTourNext"
    readonly property int insetTop: 24
    readonly property int insetBottom: 48

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Rectangle {
        objectName: "cameraShutter"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: frame.insetBottom + Theme.space2
        width: 84
        height: 84
        radius: width / 2
        color: Theme.primary
        border.color: Theme.photoInk
        border.width: 2
    }
    Item {
        objectName: "cameraMediaStage"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: frame.insetTop + 48
        height: 480
    }
    Item {
        objectName: "cameraPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: frame.insetTop
        width: 160
        height: 40
    }
    Item {
        objectName: "cameraMoreButton"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: Theme.space4
        anchors.bottomMargin: frame.insetBottom + Theme.space2
        width: 40
        height: 40
    }

    MascotTour {
        id: tour
        anchors.fill: parent
        host: frame
    }

    Timer {
        interval: 60
        running: true
        repeat: false
        onTriggered: {
            tour.mascotTourSeen = false
            tour.startIfNeeded()
            if (!tour.running)
                tour.replay()
            // Stay on hello (step 0) for the golden.
            tour.stepIndex = 0
            // Mascot SVG loads asynchronously; wait until every Image is Ready.
            waitImages.restart()
        }
    }

    Timer {
        id: waitImages
        interval: 40
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            if (allImagesReady(frame) || ticks > 50) {
                stop()
                frame.ready = true
            }
        }
    }

    function allImagesReady(item) {
        if (!item)
            return true
        if (item.source !== undefined && item.status !== undefined) {
            // Image.Ready === 1; Loading === 2
            if (item.status === 2)
                return false
        }
        const kids = item.children
        if (!kids)
            return true
        for (let i = 0; i < kids.length; ++i) {
            if (!allImagesReady(kids[i]))
                return false
        }
        if (item.contentItem && !allImagesReady(item.contentItem))
            return false
        return true
    }
}
