import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Class / settings list row with optional colour swatch and trailing note (Edit.dc.html)
AbstractButton {
    id: control

    property color swatchColor: "transparent"
    property bool showSwatch: false
    property string note: ""
    property bool marked: false

    focusPolicy: Qt.StrongFocus
    implicitHeight: 52
    implicitWidth: 280
    opacity: enabled ? 1 : 0.4
    padding: 0
    leftPadding: Theme.space1
    rightPadding: Theme.space1

    contentItem: RowLayout {
        spacing: Theme.space3
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            visible: control.showSwatch
            width: 14
            height: 14
            radius: 7
            color: control.swatchColor
            border.width: 1
            border.color: Theme.detectionHalo
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            Layout.fillWidth: true
            text: control.text
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            font.weight: Font.Bold
            elide: Text.ElideRight
        }

        Text {
            visible: control.note !== ""
            text: control.note
            color: Theme.ink2
            font.pixelSize: 13
        }

        Text {
            visible: control.marked
            text: "✓"
            color: Theme.primary
            font.pixelSize: 18
            font.weight: Font.Bold
        }
    }

    background: Rectangle {
        color: control.pressed ? Theme.surface2 : "transparent"
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.outline
            opacity: 0.5
        }
        Rectangle {
            anchors.fill: parent
            color: Theme.ink
            opacity: control.visualFocus ? 0.06 : 0
        }
    }
}
