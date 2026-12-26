import "../.."
import ".."
import QtQuick
import QtQuick.Controls

// Selected (filled ink) or outline chip — 36 dp tall (Main.dc.html)
AbstractButton {
    id: control

    property bool selected: false

    focusPolicy: Qt.StrongFocus
    padding: 0
    leftPadding: 14
    rightPadding: 14
    implicitHeight: 36
    implicitWidth: Math.max(36, contentItem.implicitWidth + leftPadding + rightPadding)
    opacity: enabled ? 1 : 0.4
    checkable: true
    checked: selected
    // Only a press writes back: writing on every change would break a binding of `selected`
    onToggled: selected = checked

    contentItem: Text {
        text: control.text
        color: control.selected ? Theme.surface2 : Theme.ink
        font.pixelSize: Theme.fontLabel
        font.weight: Font.Bold
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        anchors.verticalCenter: parent.verticalCenter
    }

    background: Rectangle {
        radius: height / 2
        color: control.selected ? Theme.ink : "transparent"
        border.width: control.selected ? 0 : 1.5
        border.color: Theme.outline
        opacity: control.pressed ? 0.9 : 1
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.ink
            opacity: control.visualFocus ? 0.08 : 0
        }
    }
}
