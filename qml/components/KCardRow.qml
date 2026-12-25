import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A row of a full-screen settings page: a card with a title, what is behind it, and an arrow
AbstractButton {
    id: control

    property string note: ""
    property bool arrow: true

    focusPolicy: Qt.StrongFocus
    opacity: enabled ? 1 : 0.5
    leftPadding: Theme.space4
    rightPadding: Theme.space4
    topPadding: Theme.space3
    bottomPadding: Theme.space3
    implicitHeight: Math.max(68, contentItem.implicitHeight + topPadding + bottomPadding)
    implicitWidth: 280
    Layout.minimumWidth: 0

    contentItem: RowLayout {
        spacing: Theme.space3

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: control.text
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: Theme.ink
                font.pixelSize: Theme.fontBody
                font.weight: Font.Bold
            }
            Text {
                Layout.fillWidth: true
                visible: control.note !== ""
                text: control.note
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Theme.ink2
                font.pixelSize: Theme.fontCaption
            }
        }
        Text {
            visible: control.arrow
            text: "›"
            color: Theme.ink2
            font.pixelSize: Theme.fontTitle
        }
    }

    background: Rectangle {
        radius: Theme.radiusCard
        color: control.pressed ? Theme.surface2 : Theme.surface
        border.width: control.visualFocus ? 2 : 0
        border.color: Theme.primary
    }
}
