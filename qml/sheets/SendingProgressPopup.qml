import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Popup {
    id: sendingProgressPopup
    // Keep clear of the status and navigation bars (edge-to-edge)
    topMargin: systemBarsInsets.top
    bottomMargin: systemBarsInsets.bottom
    leftMargin: systemBarsInsets.left
    rightMargin: systemBarsInsets.right
    width: parent.width * 0.8
    height: parent.height * 0.2
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? (parent.height - height) / 2 : 0
    modal: true
    dim: true
    visible: false // Initially hidden

    property string loadingText: "Loading..." // Add this property

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    Rectangle {
        width: parent.width
        height: parent.height
        color: Theme.surface

        ColumnLayout {
            anchors.centerIn: parent

            spacing: 10

            Label {
                id: loadingMessage
                text: loadingText
                font.bold: true
                wrapMode: Text.WordWrap // Wrap text within the label
                Layout.fillWidth: true

                // Adjust the label's width to fit the popup
                width: sendingProgressPopup.width * 0.8
                horizontalAlignment: Qt.AlignHCenter

                // Ensure the label's height doesn't exceed the popup's height
                //maximumHeight: sendingProgressPopup.height * 0.6
            }

            KProgress {
                id: progressBar
                Layout.fillWidth: true
                value: 0
                from: 0
                to: 100
                visible: false // Initially hidden
            }

            KButton {
                text: qsTr("OK")
                variant: "primary"
                onClicked: {
                    // Close and destroy the popup when OK is clicked
                    sendingProgressPopup.close();
                    sendingProgressPopup.destroy();
                }
            }
        }
    }
}
