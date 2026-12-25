import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// The page of one installed model, in use or not: everything that is set per model
ColumnLayout {
    id: root
    objectName: "modelDetails"

    property string modelId
    readonly property bool used: !!packManager && modelId === packManager.activeId
    readonly property var pack: (packManager && packManager.packs.find(p => p.id === modelId)) || ({})
    // Asked again whenever the installed packs change
    readonly property int classCount: modelId && packManager && packManager.packs
                                      ? packManager.classList(modelId).length : 0
    readonly property bool editable: AppFeatures.packEditing && !pack.bundled

    signal useRequested()
    signal sectionRequested(string section)
    signal editRequested()
    signal deleteRequested()

    spacing: Theme.space2

    Label {
        Layout.fillWidth: true
        visible: root.used
        wrapMode: Text.WordWrap
        text: root.pack.version ? qsTr("In use (version %1)").arg(root.pack.version) : qsTr("In use")
        font.weight: Font.Bold
        color: Theme.ink
    }
    KButton {
        objectName: "modelUse"
        Layout.fillWidth: true
        visible: !root.used
        enabled: !!packManager && !packManager.importing
        text: qsTr("Use")
        onClicked: root.useRequested()
    }
    KListRow {
        objectName: "modelClassesRow"
        Layout.fillWidth: true
        text: qsTr("Classes")
        note: root.classCount + "  ›"
        onClicked: root.sectionRequested("modelClasses")
    }
    KListRow {
        objectName: "modelSendRow"
        Layout.fillWidth: true
        visible: AppFeatures.sending
        text: qsTr("Where to send")
        note: "›"
        onClicked: root.sectionRequested("send")
    }
    KListRow {
        objectName: "modelPhotosRow"
        Layout.fillWidth: true
        text: qsTr("Photos and boxes")
        note: "›"
        onClicked: root.sectionRequested("photos")
    }
    KButton {
        objectName: "packEditButton"
        Layout.fillWidth: true
        visible: root.editable
        enabled: !!packManager && !packManager.importing
        variant: "outline"
        text: qsTr("Edit")
        onClicked: root.editRequested()
    }
    KButton {
        objectName: "packDeleteButton"
        Layout.fillWidth: true
        visible: root.editable
        enabled: !!packManager && !packManager.importing
        danger: true
        text: qsTr("Delete")
        onClicked: root.deleteRequested()
    }
}
