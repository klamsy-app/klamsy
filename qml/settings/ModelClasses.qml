import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// The classes of one model, found by name when there are many. They are the model's: what a
// project calls them is changed in the project
ColumnLayout {
    id: root
    objectName: "modelClasses"

    property string modelId
    property var classes: []
    readonly property var pack: (packManager && packManager.packs.find(p => p.id === modelId)) || ({})
    // A tap edits the class of a model that can be edited, and unfolds what a built-in one says
    readonly property bool editable: AppFeatures.packEditing && !pack.bundled
    property int unfolded: -1
    readonly property int manyClasses: 8
    readonly property var matching: {
        const typed = search.text.trim().toLowerCase()
        return typed ? classes.filter(c => c.display.toLowerCase().indexOf(typed) >= 0) : classes
    }

    function refresh() {
        classes = modelId && packManager ? packManager.classList(modelId) : []
    }

    spacing: 0
    onModelIdChanged: {
        search.text = ""
        unfolded = -1
        refresh()
    }

    Connections {
        target: packManager
        ignoreUnknownSignals: true
        function onClassNamesChanged() { root.refresh() }
    }

    ClassPropertiesDialog {
        id: classPage
        parent: Overlay.overlay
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
        ColumnLayout {
            id: classItem
            required property var modelData
            readonly property string link: modelData.infoUrl
                                           || (root.modelId && packManager
                                               ? packManager.packInfo(root.modelId).infoUrl || "" : "")
            readonly property bool open: root.unfolded === modelData.classId
            Layout.fillWidth: true
            spacing: Theme.space2
            KListRow {
                objectName: "modelClassRow"
                Layout.fillWidth: true
                text: classItem.modelData.display
                onClicked: {
                    if (root.editable)
                        classPage.openFor(root.modelId, classItem.modelData)
                    else
                        root.unfolded = classItem.open ? -1 : classItem.modelData.classId
                }
            }
            Label {
                objectName: "modelClassAbout"
                Layout.fillWidth: true
                visible: classItem.open
                text: classItem.modelData.description || (classItem.link ? "" : qsTr("No description or link"))
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Theme.ink2
            }
            KButton {
                objectName: "modelClassLink"
                Layout.fillWidth: true
                visible: classItem.open && classItem.link !== ""
                variant: "outline"
                text: qsTr("Open the link")
                onClicked: Qt.openUrlExternally(classItem.link)
            }
        }
    }
}
