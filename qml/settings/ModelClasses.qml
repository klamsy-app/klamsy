import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// The classes of one model, found by name when there are many; one opens its properties
ColumnLayout {
    id: root
    objectName: "modelClasses"

    property string modelId
    property var classes: []
    readonly property int manyClasses: 8
    readonly property var matching: {
        const typed = search.text.trim().toLowerCase()
        return typed ? classes.filter(c => c.display.toLowerCase().indexOf(typed) >= 0) : classes
    }

    signal classChosen(var cls)

    function refresh() {
        classes = modelId && packManager ? packManager.classList(modelId) : []
    }

    spacing: 0
    onModelIdChanged: {
        search.text = ""
        refresh()
    }

    KTextField {
        id: search
        objectName: "modelClassSearch"
        Layout.fillWidth: true
        visible: root.classes.length > root.manyClasses
        placeholderText: qsTr("Find a class")
    }
    Label {
        Layout.fillWidth: true
        visible: root.classes.length === 0
        wrapMode: Text.WordWrap
        text: qsTr("No classes yet")
        color: Theme.ink2
    }
    Repeater {
        model: root.visible ? root.matching : []
        KListRow {
            required property var modelData
            objectName: "modelClassRow"
            Layout.fillWidth: true
            text: modelData.display
            note: "›"
            onClicked: root.classChosen(modelData)
        }
    }
}
