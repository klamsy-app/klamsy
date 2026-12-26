import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The classes of the project: add, rename, delete. Deleting a class that has boxes asks what
// becomes of them.
KSheet {
    id: root
    objectName: "projectClassesSheet"
    page: true

    property string packId: ""
    property var classes: []
    // The class being renamed or deleted; none while the list is shown
    property var chosen: null
    property string step: "list" // list | rename | delete | unused
    property string message: ""
    // Classes a model added that no person used, with the boxes only the model made for them
    property var unused: ({ classes: 0, boxes: 0 })
    readonly property var otherClasses: chosen ? classes.filter(c => c.classId !== chosen.classId) : []
    readonly property real listShare: 0.5
    // The other packs that can recognise in this project
    property var models: []
    readonly property int modelsUsed: models.filter(m => m.used).length

    // The totals of the open project, counted as under its info button
    property string totals: ""
    // What the model says of the class being renamed
    property var about: ({ description: "", infoUrl: "" })

    function totalsOfProject() {
        const found = dataController.ownProjects().find(p => p.projectId === dataController.currentProject)
        if (!found || !found.classes)
            return ""
        const parts = [qsTr("yours: %1").arg(found.yours)]
        if (found.fromModels)
            parts.push(found.modelName ? qsTr("from %1: %2").arg(found.modelName).arg(found.fromModels)
                                       : qsTr("from models: %1").arg(found.fromModels))
        if (found.kept)
            parts.push(qsTr("kept because they have boxes: %1").arg(found.kept))
        return qsTr("Classes: %1").arg(found.classes) + " (" + parts.join(", ") + ")"
    }

    // The description and link the models of the project give for a class
    function aboutClass(cls) {
        const none = { description: "", infoUrl: "" }
        if (typeof packManager === "undefined" || !packManager)
            return none
        const used = models.filter(m => m.used).map(m => m.packId)
        // Only a project made from the model numbers its classes as the model does
        const numberedAsModel = !dataController.currentProject
                || dataController.isProjectOfPack(dataController.currentProject, packId)
        for (const id of [packId].concat(used)) {
            const found = packManager.classList(id).find(
                            entry => numberedAsModel && id === packId
                                     ? entry.classId === cls.classId
                                     : entry.display.toLowerCase() === cls.name.toLowerCase())
            const pack = packManager.packInfo(id)
            if (found && (found.description || found.infoUrl || pack.infoUrl))
                return { description: found.description, infoUrl: found.infoUrl || pack.infoUrl || "" }
        }
        return none
    }

    signal classesEdited()
    signal packDetailsRequested()

    title: step === "rename" ? qsTr("Rename class")
           : step === "delete" ? qsTr("Delete “%1”?").arg(chosen ? chosen.name : "")
           : step === "unused" ? qsTr("Delete unused model classes?")
           : step === "models" ? qsTr("Models of this project")
                               : qsTr("Classes")

    // A step of the sheet goes back to the list of classes, the list leaves
    function goBack() {
        if (step !== "list") {
            showList()
        } else {
            close()
            backedOut()
        }
    }

    function show(pack) {
        packId = pack
        showList()
        open()
    }

    function showList() {
        step = "list"
        chosen = null
        message = ""
        newName.text = ""
        classes = dataController.projectClasses(packId)
        unused = dataController.unusedModelClasses(packId)
        models = dataController.projectModels(packId)
        totals = totalsOfProject()
    }

    function useModel(modelPackId, used) {
        message = dataController.setProjectModel(packId, modelPackId, used)
                ? "" : qsTr("The models of the project were not changed")
        models = dataController.projectModels(packId)
    }

    function add() {
        if (newName.text.trim() === "")
            return
        if (dataController.addClassToPack(packId, newName.text) < 0) {
            message = qsTr("The class was not created")
            return
        }
        classesEdited()
        showList()
    }

    function startRename(cls) {
        chosen = cls
        message = ""
        renamed.text = cls.name
        about = aboutClass(cls)
        step = "rename"
    }

    function rename() {
        const error = dataController.renameProjectClass(packId, chosen.classId, renamed.text)
        if (error !== "") {
            message = error
            return
        }
        classesEdited()
        showList()
    }

    function startDelete(cls) {
        chosen = cls
        message = ""
        step = "delete"
    }

    // moveTo is negative to delete the boxes with their class
    function remove(moveTo) {
        if (!dataController.deleteProjectClass(packId, chosen.classId, moveTo)) {
            message = qsTr("The class was not deleted")
            return
        }
        classesEdited()
        showList()
    }

    function removeUnused() {
        if (!dataController.deleteUnusedModelClasses(packId)) {
            message = qsTr("The class was not deleted")
            return
        }
        classesEdited()
        showList()
    }

    Text {
        visible: root.message !== ""
        Layout.fillWidth: true
        text: root.message
        wrapMode: Text.WordWrap
        color: Theme.dangerText
        font.pixelSize: Theme.fontBody
    }

    RowLayout {
        visible: root.step === "list"
        Layout.fillWidth: true
        // Room for the field's floating label
        Layout.topMargin: Theme.space2
        spacing: Theme.space2
        KTextField {
            id: newName
            objectName: "projectClassesNewName"
            placeholderText: qsTr("Find or add a class")
            onAccepted: root.add()
        }
        KButton {
            objectName: "projectClassesAdd"
            text: qsTr("Add")
            enabled: newName.text.trim() !== "" || newName.field.preeditText !== ""
            onClicked: {
                Qt.inputMethod.commit()
                root.add()
            }
        }
    }

    Text {
        visible: root.step === "list" && root.classes.length === 0
        Layout.fillWidth: true
        text: qsTr("No classes yet")
        color: Theme.ink2
        font.pixelSize: Theme.fontBody
    }

    Text {
        objectName: "projectClassesTotals"
        visible: root.step === "list" && root.totals !== ""
        Layout.fillWidth: true
        text: root.totals
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontCaption
    }

    ListView {
        objectName: "projectClassesList"
        visible: root.step === "list"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.height * root.listShare)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: {
            const typed = (newName.field.displayText || newName.text).trim().toLowerCase()
            return typed ? root.classes.filter(c => c.name.toLowerCase().indexOf(typed) >= 0)
                         : root.classes
        }
        delegate: RowLayout {
            id: classRow
            required property var modelData
            width: ListView.view.width
            height: Math.max(Theme.tapTarget + Theme.space2, classTexts.implicitHeight + Theme.space2)
            spacing: Theme.space2
            ColumnLayout {
                id: classTexts
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: classRow.modelData.name
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.ink
                    font.pixelSize: Theme.fontBody
                }
                // One line: the origin gives way, the number of boxes stays whole
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Text {
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth
                        visible: text !== ""
                        text: classRow.modelData.own ? qsTr("Added by you")
                              : classRow.modelData.fromModel
                                ? qsTr("Added by %1").arg(classRow.modelData.fromModel) : ""
                        elide: Text.ElideRight
                        color: Theme.ink2
                        font.pixelSize: Theme.fontCaption
                    }
                    Text {
                        objectName: "projectClassesBoxes"
                        visible: classRow.modelData.boxes > 0
                        text: qsTr("Boxes: %1").arg(classRow.modelData.boxes)
                        color: Theme.ink2
                        font.pixelSize: Theme.fontCaption
                    }
                    Item { Layout.fillWidth: true }
                }
            }
            KButton {
                objectName: "projectClassesRename"
                MarkIcon {
                    anchors.centerIn: parent
                    mark: "pencil"
                    color: Theme.ink
                }
                variant: "icon"
                Accessible.name: qsTr("Rename class")
                implicitWidth: Theme.tapTarget
                onClicked: root.startRename(classRow.modelData)
            }
            KButton {
                objectName: "projectClassesDelete"
                MarkIcon {
                    anchors.centerIn: parent
                    mark: "cross"
                    color: Theme.ink
                }
                variant: "icon"
                Accessible.name: qsTr("Delete class")
                implicitWidth: Theme.tapTarget
                onClicked: root.startDelete(classRow.modelData)
            }
        }
    }

    KButton {
        objectName: "projectClassesUnused"
        visible: root.step === "list" && root.unused.classes > 0
        Layout.fillWidth: true
        variant: "outline"
        text: qsTr("Delete unused model classes (%1)").arg(root.unused.classes)
        onClicked: {
            root.message = ""
            root.step = "unused"
        }
    }

    Text {
        visible: root.step === "unused"
        Layout.fillWidth: true
        text: qsTr("These were added by a model and you have confirmed no box of theirs. Classes: %1. Boxes the model made for them, deleted too: %2.")
              .arg(root.unused.classes).arg(root.unused.boxes)
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontBody
    }

    KButton {
        objectName: "projectClassesUnusedConfirm"
        visible: root.step === "unused"
        Layout.fillWidth: true
        danger: true
        text: qsTr("Delete them")
        onClicked: root.removeUnused()
    }

    KButton {
        objectName: "projectClassesModels"
        visible: root.step === "list" && root.models.length > 0
        Layout.fillWidth: true
        variant: "outline"
        text: qsTr("Also recognise with other models (%1)").arg(root.modelsUsed)
        onClicked: {
            root.message = ""
            root.step = "models"
        }
    }

    Text {
        visible: root.step === "models"
        Layout.fillWidth: true
        text: qsTr("Photos recognised from now on get the boxes of these models too. Their classes join the project by name.")
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontBody
    }

    ListView {
        objectName: "projectModelsList"
        visible: root.step === "models"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.height * root.listShare)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.models
        delegate: KSwitch {
            required property var modelData
            width: ListView.view.width
            text: modelData.name
            checked: modelData.used
            onToggled: checked => root.useModel(modelData.packId, checked)
        }
    }

    Text {
        objectName: "projectClassesRenameScope"
        visible: root.step === "rename"
        Layout.fillWidth: true
        text: qsTr("Changes the name in this project only")
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontCaption
    }
    Text {
        objectName: "projectClassesAbout"
        visible: root.step === "rename" && root.about.description !== ""
        Layout.fillWidth: true
        text: root.about.description
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.ink
        font.pixelSize: Theme.fontBody
    }
    KButton {
        objectName: "projectClassesLink"
        visible: root.step === "rename" && root.about.infoUrl !== ""
        Layout.fillWidth: true
        variant: "outline"
        text: qsTr("Open the link")
        onClicked: Qt.openUrlExternally(root.about.infoUrl)
    }

    KTextField {
        id: renamed
        objectName: "projectClassesRenamed"
        visible: root.step === "rename"
        onAccepted: root.rename()
    }

    KButton {
        objectName: "projectClassesSaveName"
        visible: root.step === "rename"
        Layout.fillWidth: true
        text: qsTr("Save")
        onClicked: {
            Qt.inputMethod.commit()
            root.rename()
        }
    }

    Text {
        visible: root.step === "delete" && root.chosen !== null && root.chosen.boxes > 0
        Layout.fillWidth: true
        text: root.chosen ? qsTr("Boxes with this class: %1, on photos: %2.")
                            .arg(root.chosen.boxes).arg(root.chosen.photos) : ""
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontBody
    }

    Text {
        visible: moveList.visible
        Layout.fillWidth: true
        text: qsTr("Move the boxes to:")
        color: Theme.ink
        font.pixelSize: Theme.fontBody
        font.weight: Font.DemiBold
    }

    ListView {
        id: moveList
        objectName: "projectClassesMoveList"
        visible: root.step === "delete" && root.chosen !== null && root.chosen.boxes > 0
                 && root.otherClasses.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.height * root.listShare)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.otherClasses
        delegate: ItemDelegate {
            required property var modelData
            width: ListView.view.width
            height: Theme.tapTarget
            background: Rectangle {
                radius: Theme.radiusSmall
                color: parent.down ? Theme.outline : "transparent"
            }
            contentItem: Text {
                text: parent.modelData.name + "  ›"
                textFormat: Text.PlainText
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                color: Theme.primary
                font.pixelSize: Theme.fontBody
            }
            onClicked: root.remove(modelData.classId)
        }
    }

    KButton {
        objectName: "projectClassesDeleteConfirm"
        visible: root.step === "delete"
        Layout.fillWidth: true
        danger: true
        text: root.chosen && root.chosen.boxes > 0
              ? qsTr("Delete the class and its boxes (%1)").arg(root.chosen.boxes)
              : qsTr("Delete class")
        onClicked: root.remove(-1)
    }

    KButton {
        visible: root.step !== "list"
        Layout.fillWidth: true
        variant: "outline"
        text: root.step === "models" ? qsTr("Done") : qsTr("Cancel")
        onClicked: root.showList()
    }

    KButton {
        objectName: "projectClassesPackDetails"
        visible: root.step === "list" && root.packId !== ""
                 && dataController.isProjectOfPack(dataController.currentProject, root.packId)
        Layout.fillWidth: true
        variant: "outline"
        text: qsTr("Model names and links")
        onClicked: {
            root.close()
            root.packDetailsRequested()
        }
    }
}
