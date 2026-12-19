import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// Label row + 8 dp track (Main.dc.html)
ColumnLayout {
    id: root

    property string label: ""
    property string valueLabel: ""
    property real value: 0 // 0..1
    property real from: 0
    property real to: 1

    spacing: Theme.space2
    Layout.fillWidth: true

    RowLayout {
        Layout.fillWidth: true
        visible: root.label !== "" || root.valueLabel !== ""
        Text {
            text: root.label
            color: Theme.ink
            font.pixelSize: 13
            font.weight: Font.Bold
            Layout.fillWidth: true
        }
        Text {
            text: root.valueLabel
            color: Theme.ink
            font.pixelSize: 13
            font.weight: Font.Bold
        }
    }

    Rectangle {
        Layout.fillWidth: true
        height: 8
        radius: 4
        color: Theme.surface2

        Rectangle {
            width: Math.max(0, Math.min(1, (root.value - root.from) / Math.max(0.0001, root.to - root.from))) * parent.width
            height: parent.height
            radius: 4
            color: Theme.primary
        }
    }
}
