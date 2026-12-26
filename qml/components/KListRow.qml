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
    property color textColor: Theme.ink

    focusPolicy: Qt.StrongFocus
    implicitHeight: Math.max(52, contentItem.implicitHeight + Theme.space2)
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
            color: control.textColor
            font.pixelSize: Theme.fontBody
            font.weight: Font.Bold
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }

        Text {
            visible: control.note !== ""
            text: control.note
            color: Theme.ink2
            font.pixelSize: 13
        }

        MarkIcon {
            visible: control.marked
            color: Theme.primary
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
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
