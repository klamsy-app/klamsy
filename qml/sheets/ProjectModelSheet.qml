import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Layouts

// Asked when a model the open project does not use is tapped
KSheet {
    id: root
    objectName: "projectModelSheet"
    dropsFromTop: true

    property string packId: ""
    property string modelName: ""

    title: qsTr("Add to this project?")

    // Closed without adding it, a model that came into use by itself gives way to the project's own
    onClosed: dataController.useProjectModel()

    function ask(id, name) {
        packId = id
        modelName = name
        open()
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("“%1” is not a model of the project “%2”.")
              .arg(root.modelName).arg(dataController.currentProjectName)
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: Theme.ink
        font.pixelSize: Theme.fontBody
    }

    footer: [
        KButton {
            objectName: "projectModelAdd"
            Layout.fillWidth: true
            text: qsTr("Add to the project")
            onClicked: {
                dataController.addModelToProject(root.packId)
                root.close()
            }
        },
        KButton {
            objectName: "projectModelCancel"
            Layout.fillWidth: true
            variant: "outline"
            text: qsTr("Cancel")
            onClicked: root.close()
        }
    ]
}
