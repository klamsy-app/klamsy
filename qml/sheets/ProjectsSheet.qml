import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The projects: switch between them or make a new one. The first row is the work kept with the
// model in use; a project of one's own has its own classes and boxes.
KSheet {
    id: root
    objectName: "projectsSheet"
    page: true
    dropsFromTop: true

    property string step: "list" // list | new
    property var projects: []
    property string modelPackId: "" // of the project being made; empty for none
    property string message: ""
    readonly property real listShare: 0.4
    // Packs a project of one's own can recognise with: those that run on the device
    readonly property var localPacks: {
        const packs = packManager && packManager.packs ? packManager.packs : []
        return packs.filter(pack => !packManager.packInfo(pack.id).cloud)
    }

    signal takePhotoRequested()
    signal pickPhotosRequested()
    signal editRequested(int projectId)

    title: step === "new" ? qsTr("New project") : qsTr("Projects")

    function show() {
        showList()
        open()
    }

    function showList() {
        step = "list"
        message = ""
        infoOf = 0
        projects = dataController.ownProjects()
    }

    function goBack() {
        if (step === "new") {
            showList()
        } else {
            close()
            backedOut()
        }
    }

    function startNew() {
        newName.text = ""
        classLines.text = ""
        modelPackId = ""
        message = ""
        step = "new"
    }

    // Opens it and stays: Back leaves the list
    function choose(projectId) {
        message = dataController.openProject(projectId) ? "" : qsTr("The project was not opened")
    }

    // The project whose facts are unfolded, none at 0
    property int infoOf: 0

    function recognisedBy(models) {
        if (models.length === 0)
            return qsTr("No model: photos are not recognised")
        return (models.length === 1 ? qsTr("Model: %1") : qsTr("Models: %1")).arg(models.join(", "))
    }

    function facts(project) {
        const lines = [recognisedBy(project.models || []),
                       qsTr("Your classes: %1").arg(project.yours || 0)]
        if (project.fromModels)
            lines.push(project.modelName
                       ? qsTr("Classes from %1: %2").arg(project.modelName).arg(project.fromModels)
                       : qsTr("Classes from models: %1").arg(project.fromModels))
        if (project.kept)
            lines.push(qsTr("Kept because they have boxes: %1").arg(project.kept))
        lines.push(qsTr("Boxes: %1").arg(project.boxes || 0))
        lines.push(qsTr("Photos: %1").arg(project.photos || 0))
        return lines.join("\n")
    }

    // A name as it is compared: two that differ only in case or spaces look the same
    function tidied(name) {
        return name.trim().replace(/\s+/g, " ").toLowerCase()
    }

    // The page of a project edits the open one, so it is opened first
    function edit(projectId) {
        if (dataController.currentProject !== projectId && !dataController.openProject(projectId)) {
            message = qsTr("The project was not opened")
            return
        }
        // The list stays underneath: Back from the project's page returns to it
        editRequested(projectId)
    }

    // Makes the project, then asks for its first photo the chosen way
    function create(fromGallery) {
        Qt.inputMethod.commit()
        const wanted = tidied(newName.text)
        if (projects.some(project => tidied(project.name) === wanted)) {
            message = qsTr("Another project has this name")
            return
        }
        if (dataController.createProject(newName.text, classLines.text, modelPackId) <= 0) {
            message = qsTr("The project was not created")
            return
        }
        close()
        if (fromGallery)
            pickPhotosRequested()
        else
            takePhotoRequested()
    }

    Text {
        visible: root.message !== ""
        Layout.fillWidth: true
        text: root.message
        wrapMode: Text.WordWrap
        color: Theme.dangerText
        font.pixelSize: Theme.fontBody
    }

    ListView {
        objectName: "projectsList"
        visible: root.step === "list" && root.projects.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.height * root.listShare)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.projects
        delegate: ColumnLayout {
            id: projectRow
            required property var modelData
            readonly property bool unfolded: root.infoOf === modelData.projectId
            width: ListView.view.width
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                KListRow {
                    objectName: "projectsRow"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: projectRow.modelData.name
                    marked: dataController.currentProject === projectRow.modelData.projectId
                    onClicked: root.choose(projectRow.modelData.projectId)
                }
                KButton {
                    objectName: "projectsInfo"
                    variant: "icon"
                    iconSource: "qrc:/icons/material/info.svg"
                    Accessible.name: qsTr("About this project")
                    onClicked: root.infoOf = projectRow.unfolded ? 0 : projectRow.modelData.projectId
                }
                KButton {
                    objectName: "projectsEdit"
                    variant: "outline"
                    iconSource: "qrc:/icons/material/pen.svg"
                    Accessible.name: qsTr("Edit")
                    onClicked: root.edit(projectRow.modelData.projectId)
                }
            }
            Text {
                objectName: "projectsFacts"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.space3
                Layout.bottomMargin: Theme.space2
                visible: projectRow.unfolded
                text: visible ? root.facts(projectRow.modelData) : ""
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Theme.ink2
                font.pixelSize: Theme.fontBody
            }
        }
    }

    KTextField {
        id: newName
        objectName: "newProjectName"
        visible: root.step === "new"
        label: qsTr("Name")
    }

    Text {
        visible: root.step === "new"
        Layout.fillWidth: true
        text: qsTr("Classes, one per line (can be added later)")
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: 13
        font.weight: Font.Bold
    }

    KTextBox {
        id: classLines
        objectName: "newProjectClasses"
        visible: root.step === "new"
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.tapTarget * 2
        color: Theme.ink
        font.pixelSize: 15
        // The style's own insets would draw the box lower than the text
        topInset: 0
        bottomInset: 0
        leftPadding: 14
        rightPadding: 14
        topPadding: 12
        bottomPadding: 12
        verticalAlignment: TextEdit.AlignTop
        wrapMode: TextEdit.Wrap
        background: Rectangle {
            radius: Theme.radiusControl
            color: Theme.background
            border.width: classLines.activeFocus ? 2 : 1.5
            border.color: classLines.activeFocus ? Theme.primary : Theme.edge
        }
    }

    Text {
        visible: root.step === "new" && root.localPacks.length > 0
        Layout.fillWidth: true
        text: qsTr("Model (optional)")
        color: Theme.ink2
        font.pixelSize: 13
        font.weight: Font.Bold
    }

    ListView {
        objectName: "newProjectModels"
        visible: root.step === "new" && root.localPacks.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.height * root.listShare / 2)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: [{ id: "", name: qsTr("No model") }].concat(root.localPacks)
        delegate: KListRow {
            required property var modelData
            width: ListView.view.width
            text: modelData.name
            marked: root.modelPackId === modelData.id
            onClicked: root.modelPackId = modelData.id
        }
    }

    // The buttons stay below the form, which scrolls when the phone is turned
    footer: [
        KButton {
            objectName: "projectsNew"
            visible: root.step === "list"
            Layout.fillWidth: true
            text: qsTr("New project")
            onClicked: root.startNew()
        },
        KButton {
            objectName: "newProjectTakePhoto"
            visible: root.step === "new"
            Layout.fillWidth: true
            enabled: newName.text.trim() !== "" || newName.field.preeditText !== ""
            text: qsTr("Create and take a photo")
            onClicked: root.create(false)
        },
        KButton {
            objectName: "newProjectPickPhotos"
            visible: root.step === "new"
            Layout.fillWidth: true
            variant: "outline"
            enabled: newName.text.trim() !== "" || newName.field.preeditText !== ""
            text: qsTr("Create and choose from gallery")
            onClicked: root.create(true)
        }
    ]
}
