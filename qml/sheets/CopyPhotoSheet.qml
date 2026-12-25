import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Layouts

// The projects the open photo and its boxes can be copied to
KSheet {
    id: root
    objectName: "copyPhotoSheet"
    dropsFromTop: true

    property var projects: []

    signal chosen(int projectId, string name)

    title: qsTr("Copy to another project")

    function show() {
        projects = dataController.ownProjects()
                .filter(project => project.projectId !== dataController.currentProject)
        open()
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("The photo and its boxes are copied. The two are changed separately afterwards.")
        wrapMode: Text.WordWrap
        color: Theme.ink2
        font.pixelSize: Theme.fontBody
    }

    Repeater {
        model: root.projects
        KListRow {
            required property var modelData
            objectName: "copyPhotoRow"
            Layout.fillWidth: true
            text: modelData.name
            onClicked: {
                root.close()
                root.chosen(modelData.projectId, modelData.name)
            }
        }
    }
}
