import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Layouts

// What can be done with the open photo, or with the photos ticked in the strip
KSheet {
    id: root
    objectName: "photoMenuSheet"
    anchorMode: "corner"

    property var paths: []
    property int boxes: 0
    property bool otherProjects: false

    signal copyRequested()
    signal clearRequested()
    signal removeRequested()
    signal deviceRemoveRequested(var anchor)

    title: paths.length > 1 ? qsTr("%n photo(s)", "", paths.length) : qsTr("This photo")

    function show(anchor, targets) {
        paths = targets
        boxes = dataController.boxesInProject(targets)
        otherProjects = dataController.ownProjects().length > 1
        openFrom(anchor)
    }

    KListRow {
        objectName: "photoMenuCopy"
        Layout.fillWidth: true
        visible: root.otherProjects
        text: qsTr("Copy to another project")
        onClicked: {
            root.close()
            root.copyRequested()
        }
    }

    KListRow {
        objectName: "photoMenuClear"
        Layout.fillWidth: true
        enabled: root.boxes > 0
        text: qsTr("Clear annotations")
        onClicked: {
            root.close()
            root.clearRequested()
        }
    }

    KListRow {
        objectName: "photoMenuRemove"
        Layout.fillWidth: true
        text: qsTr("Remove from project")
        onClicked: {
            root.close()
            root.removeRequested()
        }
    }

    KListRow {
        id: deviceRow
        objectName: "photoMenuDevice"
        Layout.fillWidth: true
        textColor: Theme.dangerText
        text: qsTr("Remove from device")
        onClicked: {
            root.close()
            root.deviceRemoveRequested(deviceRow)
        }
    }
}
