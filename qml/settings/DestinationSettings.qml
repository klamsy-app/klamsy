import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// Where the annotated photos are sent, for whichever model or project uploadManager edits.
// Shown only where the app can send (AppFeatures.sending). Takes effect at once.
ColumnLayout {
    id: root
    objectName: "packUploadSettings"

    property string targetName // of the model or the project
    property bool ofProject: false

    visible: AppFeatures.sending
    spacing: 6

    Label {
        objectName: "packDestinationTitle"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.bold: true
        text: qsTr("Upload destination for %1")
              .arg(root.targetName)
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: root.ofProject ? qsTr("Where annotated photos of this project are sent.")
                             : qsTr("Where annotated photos of this model are sent. Recognition on a cloud model is separate.")
    }
    ButtonGroup { id: uploadDestinationGroup }
    Repeater {
        model: uploadManager.destinations
        KRadio {
            required property var modelData
            objectName: "packDestinationRadio"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            ButtonGroup.group: uploadDestinationGroup
            text: modelData.name
                  + (modelData.host ? " (" + modelData.host + ")" : "")
            checked: modelData.id === uploadManager.destinationId
            onClicked: uploadManager.destinationId = modelData.id
        }
    }
    ColumnLayout {
        visible: uploadManager.destinationId === "http"
        Layout.fillWidth: true
        spacing: 6
        Label { text: qsTr("Photo URL (https://…)") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            text: uploadManager.httpFileUrl
            placeholderText: "https://example.org/upload"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.httpFileUrl = text
        }
        Label { text: qsTr("Annotation URL (optional)") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            text: uploadManager.httpAnnotationUrl
            placeholderText: "https://example.org/annotate"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.httpAnnotationUrl = text
        }
        Label { text: qsTr("How the photo is sent") }
        ComboBox {
            id: httpBodyBox
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            readonly property var bodyIds: ["jpeg", "base64", "multipart"]
            model: [qsTr("Raw JPEG"), qsTr("Base64 text"), qsTr("Form upload")]
            function syncFromManager() {
                const i = bodyIds.indexOf(uploadManager.httpBody)
                currentIndex = i >= 0 ? i : 0
            }
            Component.onCompleted: syncFromManager()
            onActivated: (index) => { uploadManager.httpBody = bodyIds[index] }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("API key header (empty: Authorization)")
        }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            text: uploadManager.httpKeyHeader
            onEditingFinished: uploadManager.httpKeyHeader = text
        }
        Label { text: qsTr("API key") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            echoMode: TextInput.Password
            text: uploadManager.httpApiKey
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.httpApiKey = text
        }
    }
    ColumnLayout {
        visible: uploadManager.destinationId === "roboflow-dataset"
        Layout.fillWidth: true
        spacing: 6
        Label { text: qsTr("Dataset (project name)") }
        KLineField {
            id: roboflowDatasetField
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            text: uploadManager.roboflowDataset
            placeholderText: "my-project"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.roboflowDataset = text
        }
        Label { text: qsTr("Split") }
        ComboBox {
            id: roboflowSplitBox
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            readonly property var splitIds: ["train", "valid", "test"]
            model: [qsTr("train"), qsTr("valid"), qsTr("test")]
            function syncFromManager() {
                const i = splitIds.indexOf(uploadManager.roboflowSplit)
                currentIndex = i >= 0 ? i : 0
            }
            Component.onCompleted: syncFromManager()
            onActivated: (index) => { uploadManager.roboflowSplit = splitIds[index] }
        }
        Label { text: qsTr("API key") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            echoMode: TextInput.Password
            text: uploadManager.roboflowApiKey
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: {
                // another key has other projects
                if (text.trim() !== uploadManager.roboflowApiKey)
                    roboflowList.clear()
                uploadManager.roboflowApiKey = text
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: uploadManager.isPublishableRoboflowKey(uploadManager.roboflowApiKey)
            color: Theme.bracket
            text: qsTr("This is a publishable key (rf_…). Uploading needs the Private API Key from app.roboflow.com/settings/api.")
        }
        // The dataset chosen from the key's own projects instead of typed
        ColumnLayout {
            id: roboflowList
            property var projects: []
            property string note: ""
            property bool asking: false
            function clear() {
                projects = []
                note = ""
                asking = false
            }
            Layout.fillWidth: true
            spacing: 6
            KButton {
                objectName: "roboflowListButton"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Choose from my projects")
                enabled: !roboflowList.asking && uploadManager.allowed
                         && uploadManager.roboflowApiKey !== ""
                onClicked: {
                    roboflowList.clear()
                    roboflowList.asking = true
                    uploadManager.listRoboflowProjects()
                }
            }
            Label {
                objectName: "roboflowListNote"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                visible: text !== ""
                text: roboflowList.asking ? qsTr("Asking Roboflow…")
                      : !uploadManager.allowed
                        ? qsTr("To get the list, first tick the box below.")
                        : roboflowList.note
            }
            Repeater {
                model: roboflowList.projects
                KButton {
                    required property var modelData
                    objectName: "roboflowProject"
                    Layout.fillWidth: true
                    variant: "outline"
                    text: qsTr("%1 (photos: %2)").arg(modelData.name).arg(modelData.images)
                    onClicked: {
                        uploadManager.roboflowDataset = modelData.dataset
                        roboflowDatasetField.text = modelData.dataset
                        roboflowList.clear()
                    }
                }
            }
            Connections {
                target: uploadManager
                function onRoboflowProjectsListed(packId, projects, error) {
                    if (packId !== uploadManager.editingPackId)
                        return
                    roboflowList.asking = false
                    roboflowList.projects = projects
                    roboflowList.note = error
                }
                function onEditingPackChanged() {
                    roboflowList.clear()
                    roboflowDatasetField.text = uploadManager.roboflowDataset
                }
            }
        }
    }
    ColumnLayout {
        objectName: "huggingFaceSettings"
        visible: uploadManager.destinationId === "huggingface-dataset"
        Layout.fillWidth: true
        spacing: 6
        Label { text: qsTr("Dataset (name/dataset)") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            text: uploadManager.huggingFaceRepo
            placeholderText: "my-name/my-dataset"
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.huggingFaceRepo = text
        }
        Label { text: qsTr("Access token") }
        KLineField {
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            echoMode: TextInput.Password
            text: uploadManager.huggingFaceToken
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onEditingFinished: uploadManager.huggingFaceToken = text
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Use a token with write access from huggingface.co/settings/tokens. A new dataset is created as private. The photos go to Hugging Face’s file storage.")
        }
    }
    Repeater {
        model: uploadManager.active.hosts || []
        WrappedCheckBox {
            required property string modelData
            Layout.fillWidth: true
            text: qsTr("Send annotated photos to %1").arg(modelData)
            checked: uploadManager.hostAllowed(modelData)
            onToggled: uploadManager.setHostAllowed(modelData, checked)
        }
    }

    Connections {
        target: uploadManager
        function onEditingPackChanged() {
            httpBodyBox.syncFromManager()
            roboflowSplitBox.syncFromManager()
        }
        function onDestinationChanged() {
            httpBodyBox.syncFromManager()
            roboflowSplitBox.syncFromManager()
        }
    }
}
