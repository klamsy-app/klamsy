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

    signal leftProject(string project)

    title: qsTr("Add to this project?")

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
                root.close()
                dataController.addModelToProject(root.packId)
            }
        },
        KButton {
            objectName: "projectModelOnly"
            Layout.fillWidth: true
            variant: "outline"
            text: qsTr("No, just use the model")
            onClicked: {
                const project = dataController.currentProjectName
                root.close()
                dataController.closeProject()
                if (root.packId !== packManager.activeId)
                    packManager.activate(root.packId)
                root.leftProject(project)
            }
        }
    ]
}
