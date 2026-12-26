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
    // The mark as a box at the left, for rows of which several can be ticked
    property bool boxed: false
    readonly property int boxSize: 24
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
            visible: control.boxed
            Layout.preferredWidth: control.boxSize
            Layout.preferredHeight: control.boxSize
            radius: 7
            color: control.marked ? Theme.primary : "transparent"
            border.width: 2
            border.color: Theme.primary

            MarkIcon {
                visible: control.marked
                anchors.centerIn: parent
                width: 16
                height: 16
                color: Theme.background
            }
        }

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
            visible: control.marked && !control.boxed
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
