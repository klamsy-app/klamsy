import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Label + switch row, min height 48 dp (Main.dc.html)
Item {
    id: root

    property alias text: label.text
    property alias checked: control.checked
    property alias enabled: control.enabled

    signal toggled(bool checked)

    implicitHeight: Theme.tapTarget
    implicitWidth: 280
    opacity: enabled ? 1 : 0.4

    RowLayout {
        anchors.fill: parent
        spacing: Theme.space3

        Text {
            id: label
            Layout.fillWidth: true
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WordWrap
        }

        Switch {
            id: control
            Layout.alignment: Qt.AlignVCenter
            onToggled: root.toggled(checked)

            indicator: Rectangle {
                implicitWidth: 52
                implicitHeight: 32
                x: control.leftPadding
                y: parent.height / 2 - height / 2
                radius: 16
                color: control.checked ? Theme.primary : Theme.outline
                border.width: control.visualFocus ? 2 : 0
                border.color: Theme.bracket

                Rectangle {
                    width: 24
                    height: 24
                    radius: 12
                    x: control.checked ? parent.width - width - 4 : 4
                    y: 4
                    color: Theme.background
                    Behavior on x { NumberAnimation { duration: 120 } }
                }
            }

            background: Item {}
        }
    }
}
