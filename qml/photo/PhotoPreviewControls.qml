// Still-capture confirmation on photoChrome (between shutter and annotate).
import "../.."
import ".."
import "../components"
import QtQuick
import QtMultimedia
import QtQuick.Layouts
import QtQuick.Controls

Item {
    property CaptureSession captureSession
    property PhotoPreview photoPreview

    signal captureSelected
    signal annotateSelected(var path)

    id: previewControlsRectangle
    anchors.fill: parent

    // Top: back to camera
    KButton {
        objectName: "previewRetakeButton"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Theme.space2
        width: Theme.tapTarget
        height: Theme.tapTarget
        variant: "icon"
        overPhoto: true
        iconSource: "qrc:/icons/material/arrow_back.svg"
        onClicked: captureSelected()
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Theme.space5
        text: qsTr("Keep this photo?")
        color: Theme.photoInk
        font.pixelSize: Theme.fontTitle
        font.weight: Font.ExtraBold
    }

    // Bottom: confirm → annotate
    KButton {
        id: sendCapture
        objectName: "previewKeepButton"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space6
        width: 84
        height: 84
        variant: "icon"
        overPhoto: true
        Accessible.name: qsTr("Keep this photo?")
        contentItem: Item {
            // The same tick as everywhere else, large enough for the button
            MarkIcon {
                anchors.centerIn: parent
                width: 40
                height: 40
                color: Theme.detectionLabelInk
            }
        }
        onClicked: {
            cameraUI.state = "PhotoAnnotate"
        }
        background: Rectangle {
            radius: width / 2
            color: Theme.bracket
        }
    }

    KButton {
        objectName: "previewRetakeTextButton"
        anchors.left: parent.left
        anchors.verticalCenter: sendCapture.verticalCenter
        anchors.margins: Theme.space4
        variant: "tonal"
        iconSource: "qrc:/icons/material/retake.svg"
        text: qsTr("Retake")
        onClicked: captureSelected()
    }
}
