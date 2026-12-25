import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// The page of one installed model, in use or not: everything that is set per model
ColumnLayout {
    id: root
    objectName: "modelDetails"

    property string modelId
    readonly property var pack: (packManager && packManager.packs.find(p => p.id === modelId)) || ({})
    // Asked again whenever the installed packs change
    readonly property int classCount: modelId && packManager && packManager.packs
                                      ? packManager.classList(modelId).length : 0
    readonly property bool editable: AppFeatures.packEditing && !pack.bundled

    signal sectionRequested(string section)
    signal editRequested()
    signal deleteRequested()

    // Counts the changes of the project's models, for the page to ask again
    property int projectModels: 0
    readonly property bool inProject: projectModels >= 0 && !!dataController && modelId !== ""
                                      && dataController.isModelOfProject(modelId)

    spacing: Theme.space3

    Connections {
        target: dataController
        ignoreUnknownSignals: true
        function onProjectModelChanged() { root.projectModels += 1 }
        function onCurrentProjectChanged() { root.projectModels += 1 }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("A model only finds things. Classes, sending and photos are set in the project.")
        font.weight: Font.Bold
        color: Theme.ink2
    }
    KCardRow {
        objectName: "modelAdd"
        Layout.fillWidth: true
        visible: !root.inProject && !!dataController && dataController.currentProject > 0
        enabled: !!packManager && !packManager.importing
        arrow: false
        text: qsTr("Add to the project")
        note: dataController ? dataController.currentProjectName : ""
        onClicked: dataController.addModelToProject(root.modelId)
    }
    KCardRow {
        objectName: "modelClassesRow"
        Layout.fillWidth: true
        text: qsTr("Classes of the model")
        note: root.classCount
        onClicked: root.sectionRequested("modelClasses")
    }
    KCardRow {
        objectName: "packEditButton"
        Layout.fillWidth: true
        visible: !!root.pack.id
        arrow: root.editable
        enabled: !!packManager && !packManager.importing
        text: qsTr("About the model")
        note: {
            const notes = root.pack.bundled ? [qsTr("Built in")] : []
            if (root.pack.version)
                notes.push(qsTr("version %1").arg(root.pack.version))
            return notes.join(" · ")
        }
        // There is nothing to edit in the built-in model
        onClicked: {
            if (root.editable)
                root.editRequested()
        }
    }
    KCardRow {
        objectName: "packDeleteButton"
        Layout.fillWidth: true
        visible: AppFeatures.packEditing
        enabled: root.editable && !!packManager && !packManager.importing
        arrow: false
        text: qsTr("Delete the model")
        note: root.pack.bundled ? qsTr("The built-in model cannot be deleted") : ""
        onClicked: root.deleteRequested()
    }
}
