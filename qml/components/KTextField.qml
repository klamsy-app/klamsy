import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Label above a 48 dp field (Main.dc.html)
ColumnLayout {
    id: root

    property alias label: labelText.text
    property alias text: field.text
    property alias placeholderText: field.placeholderText
    property alias echoMode: field.echoMode
    property alias inputMethodHints: field.inputMethodHints
    property alias readOnly: field.readOnly
    property alias validator: field.validator
    property alias field: field
    property alias enabled: field.enabled

    signal editingFinished()
    signal accepted()

    spacing: Theme.space2
    Layout.fillWidth: true

    Text {
        id: labelText
        visible: text !== ""
        color: Theme.ink2
        font.pixelSize: 13
        font.weight: Font.Bold
        Layout.fillWidth: true
    }

    TextField {
        id: field
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.tapTarget
        color: Theme.ink
        placeholderTextColor: Theme.ink2
        font.pixelSize: 15
        leftPadding: 14
        rightPadding: 14
        opacity: enabled ? 1 : 0.4
        onEditingFinished: root.editingFinished()
        onAccepted: {
            Qt.inputMethod.hide()
            root.accepted()
        }

        background: Rectangle {
            radius: Theme.radiusControl
            color: Theme.background
            border.width: field.activeFocus ? 2 : 1.5
            border.color: field.activeFocus ? Theme.primary : Theme.edge
        }
    }
}
