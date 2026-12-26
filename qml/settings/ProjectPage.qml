import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// The page of a project a person made
ColumnLayout {
    id: root
    objectName: "projectPage"

    property int projectId: 0
    property var details: ({ name: "", description: "", models: [] })
    property var others: [] // the projects that can take the boxes when this one goes
    property string message: ""
    property bool only: false // the last project cannot be deleted
    property alias nameText: nameField.text
    // The person was told that the change is not saved, and may leave without it
    property bool warned: false

    signal sectionRequested(string section)
    signal classesRequested()
    signal deleted()

    function refresh() {
        const found = projectId > 0 ? dataController.projectDetails(projectId) : ({})
        details = found.projectId ? found : ({ name: "", description: "", models: [] })
        only = projectId > 0 && dataController.projectsToKeepBoxes(projectId).length === 0
        nameField.text = details.name
        descriptionField.text = details.description
        settingsDialog.projectName = details.name
    }

    function save() {
        if (projectId <= 0 || !details.name)
            return
        Qt.inputMethod.commit()
        if (nameField.text === details.name && descriptionField.text === details.description)
            return
        message = dataController.saveProject(projectId, nameField.text, descriptionField.text)
        if (message === "")
            refresh()
    }

    // Whether the page may be left: what cannot be saved is said once, and kept on screen
    function leave() {
        save()
        if (message === "" || warned)
            return true
        warned = true
        return false
    }

    property int boxes: 0

    function askDelete() {
        boxes = dataController.boxesOfProject(projectId)
        others = dataController.projectsToKeepBoxes(projectId)
        keepBoxes.checked = boxes > 0 && others.length > 0
        dropBoxes.checked = !keepBoxes.checked
        target.currentIndex = 0
        deleteDialog.open()
    }

    // Models are also changed from the Classes panel over this page. Later, so that the check box
    // that changed them is not replaced while it still runs
    function refreshModels() {
        const found = projectId > 0 ? dataController.projectDetails(projectId) : ({})
        if (found.projectId)
            details = Object.assign({}, details, { models: found.models })
    }

    Connections {
        target: dataController
        function onProjectModelChanged() { Qt.callLater(root.refreshModels) }
    }

    spacing: Theme.space2
    onProjectIdChanged: {
        message = ""
        warned = false
        refresh()
    }
    onNameTextChanged: warned = false
    Component.onCompleted: refresh()

    Label {
        Layout.fillWidth: true
        visible: root.message !== ""
        wrapMode: Text.WordWrap
        text: root.message
        color: Theme.danger
    }
    KTextField {
        id: nameField
        objectName: "projectName"
        Layout.fillWidth: true
        label: qsTr("Name")
        onEditingFinished: root.save()
    }
    KTextField {
        id: descriptionField
        objectName: "projectDescription"
        Layout.fillWidth: true
        label: qsTr("Short description (optional)")
        onEditingFinished: root.save()
    }

    Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space3
        text: qsTr("Models")
        font.weight: Font.ExtraBold
        color: Theme.ink2
    }
    Label {
        Layout.fillWidth: true
        visible: root.details.models.every(m => !m.used)
        wrapMode: Text.WordWrap
        text: qsTr("No model: photos are not recognised")
        color: Theme.ink2
    }
    Repeater {
        model: root.details.models.filter(m => m.inProject)
        WrappedCheckBox {
            required property var modelData
            objectName: "projectModelCheck"
            Layout.fillWidth: true
            text: modelData.name
            checked: modelData.used
            onToggled: {
                root.message = dataController.setModelOfProject(root.projectId, modelData.packId, checked)
                               ? "" : qsTr("The models of the project were not changed")
                root.refresh()
            }
        }
    }
    // A model the project has not is offered, so that it never looks like one switched off
    Repeater {
        model: root.details.models.filter(m => !m.inProject)
        KButton {
            required property var modelData
            objectName: "projectModelAdd"
            Layout.fillWidth: true
            variant: "outline"
            text: qsTr("Add %1").arg(modelData.name)
            onClicked: {
                // Adding replaces this button, so what it knows is read first
                const page = root
                page.message = dataController.setModelOfProject(page.projectId, modelData.packId, true)
                               ? "" : qsTr("The models of the project were not changed")
                Qt.callLater(page.refresh)
            }
        }
    }

    Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space3
        text: qsTr("In this project")
        font.weight: Font.ExtraBold
        color: Theme.ink2
    }
    KCardRow {
        objectName: "projectClassesRow"
        Layout.fillWidth: true
        text: qsTr("Classes")
        onClicked: root.classesRequested()
    }
    KCardRow {
        objectName: "projectSendRow"
        Layout.fillWidth: true
        visible: AppFeatures.sending
        text: qsTr("Where to send")
        onClicked: root.sectionRequested("send")
    }
    KCardRow {
        objectName: "projectPhotosRow"
        Layout.fillWidth: true
        text: qsTr("Photos and boxes")
        onClicked: root.sectionRequested("photos")
    }
    KCardRow {
        objectName: "projectDelete"
        Layout.fillWidth: true
        Layout.topMargin: Theme.space3
        enabled: !root.only
        arrow: false
        text: qsTr("Delete the project")
        note: root.only ? qsTr("The only project cannot be deleted") : ""
        onClicked: root.askDelete()
    }

    Dialog {
        id: deleteDialog
        objectName: "projectDeleteDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - Theme.space5 : 340, 420)
        modal: true
        title: qsTr("Delete the project?")
        footer: RowLayout {
            spacing: Theme.space3
            KButton {
                objectName: "projectDeleteCancel"
                Layout.fillWidth: true
                Layout.margins: Theme.space2
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: deleteDialog.reject()
            }
            KButton {
                objectName: "projectDeleteConfirm"
                Layout.fillWidth: true
                Layout.margins: Theme.space2
                variant: "primary"
                danger: true
                text: qsTr("Delete project")
                onClicked: deleteDialog.accept()
            }
        }
        onAccepted: {
            const moveTo = keepBoxes.checked ? root.others[target.currentIndex].projectId : 0
            if (dataController.deleteProject(root.projectId, moveTo)) {
                root.details = { name: "", description: "", models: [] }
                root.deleted()
                return
            }
            root.message = qsTr("The project was not deleted")
        }

        ColumnLayout {
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: Theme.space2

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: (root.boxes > 0
                       ? qsTr("What happens to the %n box(es) of “%1”?", "", root.boxes)
                       : qsTr("“%1” has no boxes.")).arg(root.details.name)
                      + " " + qsTr("The photos stay on the phone.")
            }
            KRadio {
                id: keepBoxes
                objectName: "projectKeepBoxes"
                Layout.fillWidth: true
                visible: root.boxes > 0 && root.others.length > 0
                text: qsTr("Keep them in another project")
            }
            ComboBox {
                id: target
                objectName: "projectKeepTarget"
                Layout.fillWidth: true
                visible: keepBoxes.checked
                model: root.others
                textRole: "name"
            }
            KRadio {
                id: dropBoxes
                objectName: "projectDropBoxes"
                Layout.fillWidth: true
                visible: root.boxes > 0
                text: qsTr("Delete the boxes")
            }
        }
    }
}
