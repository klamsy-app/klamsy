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

    function classCounts(project) {
        if (!project.fromModels)
            return qsTr("Classes: %1").arg(project.classes)
        return project.modelName
                ? qsTr("Classes: %1 yours + %2 from %3").arg(project.yours).arg(project.fromModels)
                  .arg(project.modelName)
                : qsTr("Classes: %1 yours + %2 from models").arg(project.yours).arg(project.fromModels)
    }

    function show() {
        showList()
        open()
    }

    function showList() {
        step = "list"
        message = ""
        projects = dataController.ownProjects()
    }

    function goBack() {
        if (step === "new")
            showList()
        else
            close()
    }

    function startNew() {
        newName.text = ""
        classLines.text = ""
        modelPackId = ""
        message = ""
        step = "new"
    }

    function choose(projectId) {
        if (!dataController.openProject(projectId)) {
            message = qsTr("The project was not opened")
            return
        }
        close()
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
        color: Theme.danger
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
        delegate: RowLayout {
            id: projectRow
            required property var modelData
            width: ListView.view.width
            spacing: Theme.space2
            KListRow {
                objectName: "projectsRow"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: projectRow.modelData.name
                note: root.classCounts(projectRow.modelData)
                marked: dataController.currentProject === projectRow.modelData.projectId
                onClicked: root.choose(projectRow.modelData.projectId)
            }
            KButton {
                objectName: "projectsEdit"
                variant: "outline"
                iconSource: "qrc:/icons/material/pen.svg"
                Accessible.name: qsTr("Edit")
                onClicked: root.edit(projectRow.modelData.projectId)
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
