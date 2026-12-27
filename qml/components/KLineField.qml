import "../.."
import ".."
import QtQuick
import QtQuick.Controls

// A one-line field whose outline can be seen: the Material one is under 3:1 against the surfaces
TextField {
    id: field

    placeholderTextColor: Theme.ink2

    // A key is copied from elsewhere, and a long press on a phone does not always offer to paste
    property bool pasteButton: echoMode === TextInput.Password
    rightPadding: pasteButton ? pasteKey.width + Theme.space2 : Theme.space3

    KButton {
        id: pasteKey
        objectName: "pasteButton"
        visible: field.pasteButton
        enabled: !field.readOnly
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        variant: "outline"
        focusPolicy: Qt.NoFocus
        text: qsTr("Paste")
        onClicked: {
            // An empty clipboard must not wipe the key that is there
            if (!field.canPaste)
                return
            field.selectAll()
            field.paste()
            field.editingFinished()
        }
    }

    Binding {
        target: field.background
        property: "outlineColor"
        value: Theme.edge
        when: !!field.background && "outlineColor" in field.background && !field.hovered
    }
}
