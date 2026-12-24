import "../.."
import ".."
import QtQuick

// Asked once, with the first drawn box: may boxes be pulled in to objects and a class
// suggested? Does not block the photo.
Rectangle {
    id: root
    objectName: "snapOffer"
    signal accepted()
    signal declined()
    property real maximumWidth: 360

    width: Math.min(maximumWidth, 360)
    height: offerColumn.height + Theme.space3 * 2
    radius: Theme.radiusSmall
    color: Qt.alpha(Theme.photoChrome, 0.85)

    Column {
        id: offerColumn
        anchors.centerIn: parent
        width: parent.width - Theme.space3 * 2
        spacing: Theme.space2

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: qsTr("Pull boxes in to the object and suggest its class automatically?")
            color: Theme.photoInk
            font.pixelSize: Theme.fontBody
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.space5

            Repeater {
                model: [
                    { name: "snapOfferAccept", label: qsTr("Turn on"), yes: true },
                    { name: "snapOfferDecline", label: qsTr("Not now"), yes: false }
                ]
                delegate: Item {
                    id: choice
                    required property var modelData
                    objectName: modelData.name
                    width: Math.max(Theme.tapTarget, choiceText.implicitWidth + Theme.space3 * 2)
                    height: Theme.tapTarget
                    function choose() {
                        if (modelData.yes)
                            root.accepted()
                        else
                            root.declined()
                    }

                    Text {
                        id: choiceText
                        anchors.centerIn: parent
                        text: choice.modelData.label
                        color: choice.modelData.yes ? Theme.bracket : Theme.photoInk
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: choice.choose()
                    }
                }
            }
        }
    }
}
