import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Two-or-more segment control on surface2 (Main.dc.html Simple | Full)
Item {
    id: root

    property var model: [] // list of label strings
    property int currentIndex: 0
    property int segmentCount: model.length

    implicitHeight: Theme.tapTarget
    implicitWidth: 200
    opacity: enabled ? 1 : 0.4

    signal activated(int index)

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusControl
        color: Theme.surface2

        RowLayout {
            anchors.fill: parent
            anchors.margins: Theme.space1
            spacing: 0

            Repeater {
                model: root.model
                delegate: AbstractButton {
                    id: seg
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    focusPolicy: Qt.StrongFocus
                    checked: root.currentIndex === index
                    onClicked: {
                        root.currentIndex = index
                        root.activated(index)
                    }

                    contentItem: Text {
                        text: seg.modelData
                        color: seg.checked ? Theme.ink : Theme.ink2
                        font.pixelSize: Theme.fontLabel
                        font.weight: seg.checked ? Font.ExtraBold : Font.Bold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        // A label wider than its segment takes a second line, a word wider than
                        // it gets smaller
                        wrapMode: Text.WordWrap
                        fontSizeMode: Text.Fit
                        minimumPixelSize: 10
                    }

                    background: Rectangle {
                        radius: 10
                        color: seg.checked ? Theme.surface : "transparent"
                        opacity: seg.pressed ? 0.9 : 1
                        border.width: seg.visualFocus ? 1 : 0
                        border.color: Theme.primary
                    }
                }
            }
        }
    }
}
