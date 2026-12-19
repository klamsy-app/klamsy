import "../.."
import ".."
import QtQuick
import QtCore
import QtQuick.Dialogs
import QtQuick.Controls 2.15
import Qt.labs.folderlistmodel 2.1
import QtQuick.Layouts
import QtMultimedia

import Qt.labs.platform 1.1

/*
Rectangle { // Use Rectangle as a base if embedding directly in a window; otherwise, consider using Popup or Dialog
    id: myFileDialog
    visible: false // Initially not visible
    anchors.fill: parent // Fill the entire parent, assuming full screen

    function open() {
        visible = true // Make the dialog visible
    }

    FolderListModel {
        id: folderModel
        folder: Qt.resolvedUrl(StandardPaths.writableLocation(StandardPaths.PicturesLocation))
        nameFilters: ["*.jpg", "*.png", "*.jpeg"]
    }

    ColumnLayout {
        anchors.fill: parent

        ListView {
            Layout.fillWidth: true
            model: folderModel
            delegate: Item {
                width: parent.width
                height: 40
                Text {
                    text: fileName
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }

        Button {
            text: "Close"
            Layout.alignment: Qt.AlignRight
            onClicked: myFileDialog.visible = false
        }
    }
}
*/
Rectangle {
    id: fileDialog
    anchors.fill: parent
    color: Theme.surface2
    visible: false

    property string lastOpenedDirectory: {
                // TODO commented as here is the warning and it is not used var picturesPath = Qt.resolvedUrl(Qt.StandardPaths.writableLocation(Qt.StandardPaths.PicturesLocation));// Warning here, but it is working
                return picturesPath;
            }

    Settings {
        property alias lastOpenedDirectory: fileDialog.lastOpenedDirectory
    }


    signal filesSelected(var selectedFiles)

    property var selectedFiles: []

    function open() {
        fileDialog.selectedFiles = []
        fileDialog.visible = true;
        fileList.update();
    }

    function close() {
        fileDialog.visible = false;
    }

    function toggleSelection(fileName) {
        const index = selectedFiles.indexOf(fileName);
        if (index !== -1) {
            selectedFiles.splice(index, 1); // Remove from selection
        } else {
            selectedFiles.push(fileName); // Add to selection
        }
    }

    function acceptSelection() {
        filesSelected(selectedFiles);
        close();
    }

    ScrollView {
        id: scrollView
        anchors.fill: parent // make the scroll view fill its parent
        background: Rectangle { // use a rectangle element as the background of the scroll view
            color: Theme.surface // set the color of the rectangle to gray
            anchors.fill: parent // make the rectangle fill its parent scroll view
        }
        contentWidth: listView.contentWidth // set the content width of the scroll view to match the list view
        contentHeight: listView.contentHeight // set the content height of the scroll view to match the list view


        FolderListModel { // TODO_cleanup in a default directory some files - clean them some time
            id: fileList
            folder: fileDialog.lastOpenedDirectory
            nameFilters: ["*.jpg", "*.png"] // Filter for image files
            onFolderChanged: fileList.update()
        }



        ListView {
            id: listView
            model: fileList
            anchors.fill: parent
            //Layout.fillWidth: true
            //orientation: ListView.Vertical

            delegate: ItemDelegate {
                text: fileName
                width: parent.width // TODO when open main annotation view  qrc:/qml/settings/CustomFileDialog.qml:123:17: TypeError: Cannot read property 'width' of null
                onClicked: fileDialog.toggleSelection(fileList.folder + "/" + fileName)
                background: Rectangle {
                    color: selectedFiles.indexOf(fileList.folder + "/" + fileName) !== -1 ? Theme.outline : "transparent"
                }
            }
            highlight: Rectangle { // add this component to highlight the current item
                color: Theme.primary // set the color of the highlight
                opacity: 0.5 // set the opacity of the highlight
                radius: 2 // set the radius of the corners
            }


        }



        RowLayout{
            Layout.alignment: Qt.AlignBottom
            Button {
                text: qsTr("Accept")
                //anchors.horizontalCenter: parent.horizontalCenter
                onClicked: fileDialog.acceptSelection()
            }
            Item {
                Layout.fillWidth: true
                //Layout.preferredWidth: parent.width / 2 - capture.width/2 // Adjust this value as needed
            }
            Button {
                text: qsTr("Close")
                //anchors.right: parent.right
                onClicked: fileDialog.close()
            }
        }
    }
}


/*
Rectangle {
    id: fileDialog
    width: 400
    height: 600
    color: Theme.surface2
    visible: false

    signal filesSelected(var selectedFiles)

    property var selectedFiles: []

    property string lastOpenedDirectory: {
                var picturesPath = Qt.resolvedUrl(Qt.standardPaths.writableLocation(Qt.StandardPaths.PicturesLocation));
                return picturesPath;
            }

    Settings {
        property alias lastOpenedDirectory: fileDialog.lastOpenedDirectory
    }

    function open() {
        fileDialog.visible = true;
        fileList.update();
    }

    function close() {
        fileDialog.visible = false;
    }

    function selectFile(fileName) {
        lastOpenedDirectory = fileList.folder;
        console.log("Selected file: " + fileList.folder + "/" + fileName);
        fileDialog.close();
    }

    Column {
        anchors.fill: parent

        FolderListModel {
            id: fileList
            folder: lastOpenedDirectory
            nameFilters: ["*.jpg", "*.png"] // Filter for image files
            onFolderChanged: {
                console.log("Current folder: " + folder);
            }
            Component.onCompleted: {
                update(); // Initially update the file list
            }
        }

        ListView {
            id: listView
            model: fileList
            delegate: ItemDelegate {
                text: fileName
                width: parent.width
                onClicked: fileDialog.selectFile(fileName)
            }
            anchors.fill: parent
        }
    }

    Button {
        text: "Close"
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        onClicked: fileDialog.close()
    }
}

*/
