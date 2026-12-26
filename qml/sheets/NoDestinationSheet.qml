import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// In place of the Send window when the project's photos have nowhere to go yet
KSheet {
    id: root
    objectName: "noDestinationSheet"

    // "NoConsent": there is a destination and it was not allowed yet
    property string code: "NotSetUp"
    signal setUpRequested()

    title: qsTr("Where should photos go?")

    function ask(why) {
        code = why
        open()
    }

    Text {
        objectName: "noDestinationText"
        Layout.fillWidth: true
        text: root.code === "NoConsent"
              ? qsTr("Sending to this destination is not allowed yet. Allow it, then send.")
              : qsTr("This project has no place to send photos to yet. Set it up, then send.")
        wrapMode: Text.WordWrap
        color: Theme.ink
        font.pixelSize: Theme.fontBody
    }

    footer: [
        KButton {
            objectName: "noDestinationSetUp"
            Layout.fillWidth: true
            text: qsTr("Set up")
            onClicked: {
                root.close()
                root.setUpRequested()
            }
        },
        KButton {
            objectName: "noDestinationCancel"
            Layout.fillWidth: true
            variant: "outline"
            text: qsTr("Cancel")
            onClicked: root.close()
        }
    ]
}
