import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Dialogs
import "../components/RotatedAnchor.js" as RotatedAnchor

Dialog {
    id: settingsDialog
    objectName: "settingsDialog"
    // Keep clear of the status and navigation bars (edge-to-edge). Turned mode uses a
    // full-window host and an upright panel, so margins stay 0 then.
    topMargin: useTurnedLayout ? 0 : systemBarsInsets.top
    bottomMargin: useTurnedLayout ? 0 : systemBarsInsets.bottom
    leftMargin: useTurnedLayout ? 0 : systemBarsInsets.left
    rightMargin: useTurnedLayout ? 0 : systemBarsInsets.right
    title: ""
    padding: 0
    modal: true
    dim: true

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    // Centred and never larger than the window; the page scrolls when it is taller than what is
    // left (a landscape phone), so the buttons below stay in reach
    readonly property real widthShare: 0.9
    readonly property real heightShare: 0.94
    readonly property real maxWidth: 720
    readonly property int turnedPreferredWidth: 720
    readonly property int scrollBarReserve: Theme.space5
    // The service actions of the Diagnostics screen, each {kind, title}; the opener runs them
    property var diagnostics: []
    property string aboutTitle: ""
    signal actionRequested(string kind)

    // The width of a page from which its rows stand in two columns
    readonly property int twoColumnsFrom: 480

    // "list", or the id of the section whose screen is open
    property string currentSection: "list"
    readonly property var pageIds: ["list", "models", "send", "photos", "look", "camera",
                                    "account", "diagnostics"]
    readonly property var sections: {
        const all = [
            { id: "models", title: qsTr("Models and classes"), shown: true,
              note: packManager && packManager.activeId
                    ? (packManager.active.name || packManager.activeId) : "" },
            { id: "send", title: qsTr("Where to send"),
              shown: AppFeatures.sending && !!packManager && !!packManager.activeId, note: "" },
            { id: "photos", title: qsTr("Photos and boxes"), shown: true, note: "" },
            { id: "look", title: qsTr("Look and language"), shown: true, note: "" },
            { id: "camera", title: qsTr("Camera"), shown: true, note: "" },
            { id: "account", title: qsTr("Account"), shown: true,
              note: SettingsManager && SettingsManager.userName
                    ? SettingsManager.userName : qsTr("Not signed in") },
            { id: "diagnostics", title: qsTr("Diagnostics"),
              shown: AppFeatures.logging || diagnostics.length > 0, note: "" },
            // Opens over the photo, not as a screen of Settings
            { id: "about", title: aboutTitle, shown: aboutTitle !== "", note: "" }
        ]
        return all.filter(section => section.shown)
    }
    readonly property string sectionTitle: {
        for (const section of sections) {
            if (section.id === currentSection)
                return section.title
        }
        return qsTr("Settings")
    }
    onCurrentSectionChanged: pagesFlick.contentY = 0

    property int openRotation: 0
    property real laidBoxX: 0
    property real laidBoxY: 0
    property real laidBoxW: 300
    property real laidBoxH: 400
    property real laidPanelW: 300
    property real laidPanelH: 400
    property real laidPanelRotation: 0
    readonly property bool useTurnedLayout: openRotation !== 0
    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    readonly property real portraitWidth: {
        if (!parent)
            return maxWidth
        return Math.min(maxWidth, parent.width * widthShare)
    }
    readonly property real portraitHeight: {
        if (!parent)
            return 480
        // Popup margins already keep clear of systemBarsInsets; size to that band.
        const avail = Math.max(0, parent.height - topMargin - bottomMargin)
        const bodyH = settingsColumn.implicitHeight
                      + (settingsFooter.visible ? settingsFooter.implicitHeight : 0)
                      + Theme.space4
        return Math.min(Math.max(bodyH, Theme.tapTarget * 6), avail * heightShare)
    }

    width: useTurnedLayout ? (parent ? parent.width : 390) : portraitWidth
    height: useTurnedLayout ? (parent ? parent.height : 844) : portraitHeight
    x: useTurnedLayout ? 0 : (parent ? Math.round((parent.width - width) / 2) : 0)
    y: useTurnedLayout ? 0 : (parent ? Math.round((parent.height - height) / 2) : 0)

    // The buttons' own fill would cover the dialog's edge; some styles read its size, so it is
    // hidden and stays
    Binding {
        target: settingsDialog.footer ? settingsDialog.footer.background : null
        property: "visible"
        value: false
        when: target !== null
    }

    background: Rectangle {
        color: useTurnedLayout ? "transparent" : Theme.surface
        radius: useTurnedLayout ? 0 : Theme.radiusCard
        border.color: useTurnedLayout ? "transparent" : Theme.edge
    }

    function visualRect() {
        if (!useTurnedLayout)
            return Qt.rect(x, y, width, height)
        return Qt.rect(laidBoxX, laidBoxY, laidBoxW, laidBoxH)
    }

    function panelItem() {
        return rotatedPanel
    }

    function layoutTurned() {
        if (!parent || openRotation === 0) {
            laidPanelRotation = 0
            return
        }
        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const placed = RotatedAnchor.centredDialogLayout(parent.width, parent.height,
                                                         openRotation, insets, Theme.space2,
                                                         turnedPreferredWidth)
        laidBoxX = placed.box.x
        laidBoxY = placed.box.y
        laidBoxW = placed.box.width
        laidBoxH = placed.box.height
        laidPanelW = placed.panel.width
        laidPanelH = placed.panel.height
        laidPanelRotation = placed.rotation
    }


    onLiveDeviceRotationChanged: {
        if (!opened && !visible)
            return
        if (liveDeviceRotation === openRotation)
            return
        // Keep edits; re-lay upright for the holder.
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onAboutToShow: {
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onOpened: {
        if (useTurnedLayout)
            layoutTurned()
    }

    onClosed: {
        openRotation = 0
        laidPanelRotation = 0
    }

    // Back leaves a section before it leaves Settings
    Shortcut {
        sequences: ["Back", "Esc"]
        enabled: settingsDialog.opened && settingsDialog.currentSection !== "list"
        onActivated: settingsDialog.currentSection = "list"
    }

    contentItem: Item {
        id: settingsHost
        implicitWidth: useTurnedLayout ? laidPanelW : settingsColumn.implicitWidth
        implicitHeight: useTurnedLayout ? laidPanelH : settingsColumn.implicitHeight
        width: settingsDialog.availableWidth
        height: settingsDialog.availableHeight

        MouseArea {
            anchors.fill: parent
            visible: useTurnedLayout
            onClicked: settingsDialog.reject()
        }

        Item {
            id: visualBox
            objectName: "settingsVisualBox"
            anchors.fill: useTurnedLayout ? undefined : parent
            x: useTurnedLayout ? settingsDialog.laidBoxX : 0
            y: useTurnedLayout ? settingsDialog.laidBoxY : 0
            width: useTurnedLayout ? settingsDialog.laidBoxW : parent.width
            height: useTurnedLayout ? settingsDialog.laidBoxH : parent.height

            MouseArea {
                anchors.fill: parent
                onClicked: { }
            }

            Item {
                id: rotatedPanel
                objectName: "settingsRotatedPanel"
                anchors.centerIn: parent
                width: useTurnedLayout ? settingsDialog.laidPanelW : parent.width
                height: useTurnedLayout ? settingsDialog.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? settingsDialog.laidPanelRotation : 0
                clip: true

                Rectangle {
                    anchors.fill: parent
                    visible: useTurnedLayout
                    radius: Theme.radiusCard
                    color: Theme.surface
                    border.color: Theme.edge
                }

    ColumnLayout {
        id: settingsColumn
        anchors.fill: parent
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        anchors.topMargin: useTurnedLayout ? Theme.space3 : 0
        anchors.bottomMargin: useTurnedLayout ? Theme.space3 : 0

        // The screen's title, with the way back to the list
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: useTurnedLayout ? 0 : Theme.space3
            spacing: Theme.space2

            KButton {
                objectName: "settingsBack"
                visible: settingsDialog.currentSection !== "list"
                variant: "outline"
                iconSource: "qrc:/icons/material/arrow_back.svg"
                Accessible.name: qsTr("Back")
                onClicked: settingsDialog.currentSection = "list"
            }
            Label {
                objectName: "settingsTitle"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: settingsDialog.sectionTitle
                font.pixelSize: Theme.fontTitle
                font.weight: Font.ExtraBold
                color: Theme.ink
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

        Flickable {
            id: pagesFlick
            objectName: "settingsPagesFlick"
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: screens.currentPage ? screens.currentPage.implicitHeight : 0
            clip: true
            contentWidth: width
            contentHeight: screens.height
            boundsBehavior: Flickable.StopAtBounds

        // Not a StackLayout: that is as tall as its tallest page, and a short screen would scroll
        Item {
            id: screens
            width: pagesFlick.width
            height: Math.max(currentPage.implicitHeight, pagesFlick.height)

            readonly property var pages: [listPage, modelPage, sendPage, photosPage, lookPage,
                                          cameraPage, userPage, diagnosticsPage]
            readonly property int currentIndex:
                Math.max(0, settingsDialog.pageIds.indexOf(settingsDialog.currentSection))
            readonly property Item currentPage: pages[currentIndex]

            // Hidden pages get the width too, so their text is wrapped when they open
            Component.onCompleted: {
                pages.forEach((page, index) => {
                    page.width = Qt.binding(() => screens.width)
                    page.visible = Qt.binding(() => screens.currentIndex === index)
                })
            }

            // The sections; each opens as its own screen
            GridLayout {
                id: listPage
                // A turned phone is wide and low: two columns keep every section in view
                columns: settingsDialog.useTurnedLayout ? 2 : 1
                rowSpacing: 0
                columnSpacing: Theme.space3

                Repeater {
                    model: settingsDialog.sections
                    KListRow {
                        required property var modelData
                        objectName: "settingsSection-" + modelData.id
                        Layout.fillWidth: true
                        text: modelData.title
                        note: modelData.note
                        onClicked: {
                            if (modelData.id === "about")
                                settingsDialog.actionRequested(modelData.id)
                            else
                                settingsDialog.currentSection = modelData.id
                        }
                    }
                }
            }

            // Models and classes: switching or adding a pack takes effect at once, without OK
            ColumnLayout {
                id: modelPage
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.bold: true
                    text: packManager.activeId
                          ? qsTr("In use: %1").arg(packManager.active.name || packManager.activeId)
                            + (packManager.active.version ? " " + qsTr("(version %1)").arg(packManager.active.version) : "")
                          : qsTr("No model pack: photos are not recognised")
                }

                ButtonGroup { id: packGroup }

                Repeater {
                    model: packManager.packs

                    RowLayout {
                        required property var modelData
                        Layout.fillWidth: true

                        KRadio {
                            objectName: "settingsPackRadio"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0 // a long pack name wraps instead of pushing Edit and Delete out
                            ButtonGroup.group: packGroup
                            checked: modelData.id === packManager.activeId
                            enabled: !packManager.importing
                            text: modelData.name
                                  + (modelData.version ? " " + modelData.version : "")
                                  + (modelData.bundled ? " " + qsTr("(built in)") : "")
                            onClicked: packManager.activate(modelData.id)
                        }
                        // Icon-only buttons keep the row narrow, so the pack name has room in
                        // every language; the name reaches screen readers and hover tooltips.
                        KButton {
                            objectName: "packEditButton"
                            // User-installed packs only; AppFeatures.packEditing is on in simple too
                            variant: "outline"
                            iconSource: "qrc:/icons/material/pen.svg"
                            visible: AppFeatures.packEditing && !modelData.bundled
                            enabled: !packManager.importing
                            Accessible.name: qsTr("Edit")
                            ToolTip.text: qsTr("Edit")
                            ToolTip.visible: hovered
                            onClicked: packEdit.openFor(modelData.id)
                        }
                        KButton {
                            objectName: "packDeleteButton"
                            // Filled danger: an outline danger icon is Theme.danger on the dark
                            // sheet, about 2.5:1. The filled button uses light ink on the danger colour.
                            variant: "primary"
                            danger: true
                            iconSource: "qrc:/icons/material/delete.svg"
                            visible: AppFeatures.packEditing && !modelData.bundled
                            enabled: !packManager.importing
                            Accessible.name: qsTr("Delete")
                            ToolTip.text: qsTr("Delete")
                            ToolTip.visible: hovered
                            onClicked: {
                                deleteConfirm.packId = modelData.id
                                deleteConfirm.packName = modelData.name
                                deleteConfirm.open()
                            }
                        }
                    }
                }

                Flow { // wraps on a narrow screen instead of widening the whole tab
                    Layout.fillWidth: true
                    spacing: 8
                    KButton {
                        objectName: "addZipPackButton"
                        variant: "outline"
                        text: qsTr("Add a pack (.zip)")
                        visible: AppFeatures.packAdding
                        enabled: !packManager.importing
                        onClicked: packFileDialog.open()
                    }
                    KButton {
                        objectName: "addCloudPackButton"
                        variant: "outline"
                        text: qsTr("Add a cloud pack")
                        visible: AppFeatures.cloudPackAdding
                        enabled: !packManager.importing
                        onClicked: cloudWizard.open()
                    }
                    BusyIndicator {
                        running: packManager.importing
                        visible: running
                        width: 32
                        height: 32
                    }
                }

                Label {
                    id: packMessage
                    property string result // of the last add or delete
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    text: packManager.importing ? qsTr("Adding the pack...") : result
                }

                Item { Layout.fillHeight: true }

                FileDialog {
                    id: packFileDialog
                    title: qsTr("Choose a model pack")
                    fileMode: FileDialog.OpenFile
                    nameFilters: [ qsTr("Model pack (*.zip)") ]
                    onAccepted: packManager.importZip(selectedFile.toString())
                }

                CloudPackWizard {
                    id: cloudWizard
                    parent: Overlay.overlay
                    onPackAdded: message => packMessage.result = message
                }

                PackEditDialog {
                    id: packEdit
                    parent: Overlay.overlay
                }

                Dialog {
                    id: deleteConfirm
                    property string packId
                    property string packName
                    parent: settingsDialog.contentItem
                    anchors.centerIn: parent
                    modal: true
                    title: qsTr("Delete the pack?")
                    Label {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("\"%1\" is deleted from this device. Photos annotated with it keep their boxes.")
                              .arg(deleteConfirm.packName)
                    }
                    standardButtons: Dialog.Yes | Dialog.No
                    onAccepted: packMessage.result = packManager.removePack(packId)
                }

                Connections {
                    target: packManager
                    function onImportFinished(success, message) {
                        packMessage.result = message
                    }
                }
            }

            // Where to send: takes effect at once, like the pack it belongs to
            ColumnLayout {
                id: sendPage
                ColumnLayout {
                    id: packDestinationEditor
                    objectName: "packDestinationEditor"
                    visible: !!packManager.activeId
                    Layout.fillWidth: true
                    spacing: 6

                    // Where this pack's annotated photos are sent. Shown only where the app can
                    // send (AppFeatures.sending), the same rule as "Send images" in the menu.
                    ColumnLayout {
                        id: packUploadSettings
                        objectName: "packUploadSettings"
                        visible: AppFeatures.sending
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            objectName: "packDestinationTitle"
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font.bold: true
                            text: qsTr("Upload destination for %1")
                                  .arg(packManager.active.name || packManager.activeId)
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Where annotated photos of this pack are sent. Recognition on a cloud pack is separate.")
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
                            TextField {
                                placeholderTextColor: Theme.ink2
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.tapTarget
                                text: uploadManager.httpFileUrl
                                placeholderText: "https://example.org/upload"
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                                onEditingFinished: uploadManager.httpFileUrl = text
                            }
                            Label { text: qsTr("Annotation URL (optional)") }
                            TextField {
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
                            Label { text: qsTr("API key header (empty: Authorization)") }
                            TextField {
                                placeholderTextColor: Theme.ink2
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.tapTarget
                                text: uploadManager.httpKeyHeader
                                onEditingFinished: uploadManager.httpKeyHeader = text
                            }
                            Label { text: qsTr("API key") }
                            TextField {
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
                            TextField {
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
                            TextField {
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
                            TextField {
                                placeholderTextColor: Theme.ink2
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.tapTarget
                                text: uploadManager.huggingFaceRepo
                                placeholderText: "my-name/my-dataset"
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                                onEditingFinished: uploadManager.huggingFaceRepo = text
                            }
                            Label { text: qsTr("Access token") }
                            TextField {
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
                    }
                }
            }

            // Photos and boxes
            ColumnLayout {
                id: photosPage
                spacing: Theme.space3

                // Moved here from the photo toolbar (PhotoV2.dc.html)
                CheckBox {
                    objectName: "showConfidenceCheck"
                    Layout.fillWidth: true
                    visible: typeof mainWindow !== "undefined" && !!mainWindow
                    text: qsTr("Show confidence % on boxes")
                    checked: visible && mainWindow.showConfidence
                    onToggled: mainWindow.showConfidence = checked
                }

                CheckBox {
                    objectName: "snapBoxesCheck"
                    Layout.fillWidth: true
                    visible: typeof mainWindow !== "undefined" && !!mainWindow
                    text: qsTr("Tighten boxes and suggest the class")
                    checked: visible && mainWindow.snapBoxes
                    onToggled: mainWindow.snapBoxes = checked
                }
                Label {
                    objectName: "snapBoxesNote"
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.space6
                    wrapMode: Text.WordWrap
                    visible: typeof mainWindow !== "undefined" && !!mainWindow
                    text: qsTr("Only around objects the model recognises.")
                    font.pixelSize: Theme.fontCaption
                    color: Theme.ink2
                }

                // What follows is kept for each pack
                Label {
                    objectName: "photosPackName"
                    visible: !!packManager.activeId
                             && (AppFeatures.sending || duplicateBoxesSlider.mergesDuplicates)
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.space3
                    wrapMode: Text.WordWrap
                    text: qsTr("For the model pack %1")
                          .arg(packManager.active.name || packManager.activeId)
                    font.weight: Font.Bold
                    color: Theme.ink
                }

                // The sizes photos are sent in, for the pack in use
                ColumnLayout {
                    visible: AppFeatures.sending && !!packManager.activeId
                    Layout.fillWidth: true
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Photo size")
                    }
                    ComboBox {
                        id: photoSizeBox
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.tapTarget
                        readonly property var sizeIds: ["original", "2048", "1024"]
                        model: [qsTr("Original"), qsTr("2048 px"), qsTr("1024 px")]
                        function syncFromManager() {
                            const i = sizeIds.indexOf(uploadManager.photoSize)
                            currentIndex = i >= 0 ? i : 0
                        }
                        Component.onCompleted: syncFromManager()
                        onActivated: (index) => { uploadManager.photoSize = sizeIds[index] }
                    }

                    // Original sends the file's own bytes; quality only applies to resized copies.
                    Label {
                        objectName: "imageQualityLabel"
                        visible: uploadManager && uploadManager.photoSize !== "original"
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Image Quality: ") + (uploadManager ? uploadManager.imageQuality + "%" : "100%")
                    }
                    Slider {
                        objectName: "imageQualitySlider"
                        visible: uploadManager && uploadManager.photoSize !== "original"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.tapTarget
                        from: 10
                        to: 100
                        stepSize: 1
                        value: uploadManager ? uploadManager.imageQuality : 100
                        onMoved: if (uploadManager) uploadManager.imageQuality = Math.round(value)
                    }
                }

                ColumnLayout {
                    visible: !!packManager.activeId
                    Layout.fillWidth: true
                    spacing: 6

                    Label {
                        visible: duplicateBoxesSlider.mergesDuplicates
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Duplicate boxes")
                    }
                    Label {
                        visible: duplicateBoxesSlider.mergesDuplicates
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.ink2
                        font.pixelSize: Theme.fontCaption
                        text: duplicateBoxesSlider.packInfo && duplicateBoxesSlider.packInfo.classAgnostic === true
                              ? qsTr("Boxes that overlap more than this are merged into the strongest one, whatever their class. Lower merges more.")
                              : qsTr("Boxes of the same class that overlap more than this are merged into the strongest one. Lower merges more.")
                    }
                    Label {
                        objectName: "duplicateBoxesIouLabel"
                        visible: duplicateBoxesSlider.mergesDuplicates
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Overlap: %1%").arg(Math.round(duplicateBoxesSlider.effectiveIou * 100))
                    }
                    Slider {
                        id: duplicateBoxesSlider
                        objectName: "duplicateBoxesIouSlider"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.tapTarget
                        readonly property var packInfo: uploadManager && packManager
                                                        ? packManager.packInfo(uploadManager.editingPackId) : null
                        // Packs that keep every box (no overlap merge) ignore this setting. The labels
                        // bind to this, not to visible: on a hidden page visible reads false, which
                        // would drop them from the page's height.
                        readonly property bool mergesDuplicates: !packInfo || packInfo.mergesDuplicates !== false
                        visible: mergesDuplicates
                        readonly property bool usesPackIou: !uploadManager
                                                            || !iouInRange(uploadManager.duplicateBoxesIou)
                        // What the detector uses: the pack's own value until the slider is moved
                        readonly property real effectiveIou: usesPackIou && packInfo
                                                             && packInfo.defaultIou !== undefined
                                                             ? Number(packInfo.defaultIou) : value
                        from: uploadManager ? uploadManager.duplicateBoxesMinIou : 0
                        to: uploadManager ? uploadManager.duplicateBoxesMaxIou : 1
                        stepSize: uploadManager ? uploadManager.duplicateBoxesIouStep : 0
                        function iouInRange(v) {
                            return v >= from && v <= to
                        }
                        function packDefaultIou() {
                            if (!uploadManager || !packManager)
                                return from
                            const fallback = uploadManager.duplicateBoxesFallbackIou
                            const info = packManager.packInfo(uploadManager.editingPackId)
                            const v = info && info.defaultIou !== undefined ? Number(info.defaultIou)
                                                                           : fallback
                            if (!iouInRange(v))
                                return fallback
                            return Math.round(v / stepSize) * stepSize
                        }
                        function syncFromManager() {
                            if (!uploadManager)
                                return
                            const stored = uploadManager.duplicateBoxesIou
                            value = iouInRange(stored) ? stored : packDefaultIou()
                        }
                        Component.onCompleted: syncFromManager()
                        onMoved: {
                            if (uploadManager)
                                uploadManager.duplicateBoxesIou = value
                        }
                    }


                }

                Connections {
                    target: uploadManager
                    function onEditingPackChanged() {
                        httpBodyBox.syncFromManager()
                        roboflowSplitBox.syncFromManager()
                        photoSizeBox.syncFromManager()
                        duplicateBoxesSlider.syncFromManager()
                    }
                    function onDestinationChanged() {
                        httpBodyBox.syncFromManager()
                        roboflowSplitBox.syncFromManager()
                        photoSizeBox.syncFromManager()
                        duplicateBoxesSlider.syncFromManager()
                    }
                }
            }

            // Look
            ColumnLayout {
                id: lookPage
                spacing: Theme.space3

                Label {
                    text: qsTr("Appearance")
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.ExtraBold
                    color: Theme.ink2
                }

                KSegmented {
                    id: colorSchemeSegments
                    objectName: "colorSchemeSegments"
                    Layout.fillWidth: true
                    model: [qsTr("System"), qsTr("Light"), qsTr("Dark")]
                    currentIndex: {
                        if (Theme.colorScheme === "Light")
                            return 1
                        if (Theme.colorScheme === "Dark")
                            return 2
                        return 0
                    }
                    onActivated: function (index) {
                        const values = ["System", "Light", "Dark"]
                        Theme.setColorScheme(values[index])
                    }
                }

                Label {
                    visible: languageSegments.visible
                    text: qsTr("Language")
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.ExtraBold
                    color: Theme.ink2
                }

                KSegmented {
                    id: languageSegments
                    objectName: "languageSegments"
                    readonly property var choices: ["", "en", "uk"]
                    visible: typeof appLanguage !== "undefined" && !!appLanguage
                    Layout.fillWidth: true
                    // A language is named in itself
                    model: [qsTr("As on the phone"), "English", "Українська"]
                    currentIndex: visible ? Math.max(0, choices.indexOf(appLanguage.choice)) : 0
                    onActivated: function (index) {
                        appLanguage.choice = choices[index]
                    }
                }

                Label {
                    objectName: "languageRestartNote"
                    visible: languageSegments.visible && appLanguage.restartNeeded
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("Close the app and open it again to change the language.")
                    color: Theme.ink2
                }

                KListRow {
                    objectName: "replayMascotTourRow"
                    visible: Theme.mascot
                    Layout.fillWidth: true
                    text: qsTr("Replay the tour")
                    onClicked: {
                        if (typeof mascotTour !== "undefined" && mascotTour)
                            mascotTour.replay()
                        settingsDialog.close()
                    }
                }

            }

            // Camera
            ColumnLayout {
                id: cameraPage
                spacing: Theme.space3

                CheckBox {
                    objectName: "usePreviewCheck"
                    Layout.fillWidth: true
                    text: qsTr("Use Preview")
                    checked: SettingsManager ? SettingsManager.usePreview : false
                    onCheckedChanged: SettingsManager ? SettingsManager.setUsePreview(checked) : ""
                }

                CheckBox {
                    objectName: "useFlashCheck"
                    Layout.fillWidth: true
                    text: qsTr("Use Flash")
                    checked: SettingsManager ? SettingsManager.useFlash : false
                    onCheckedChanged: SettingsManager ? SettingsManager.setUseFlash(checked) : ""
                }

            }

            // Account
            ColumnLayout {
                id: userPage
                // Account row (cloud brands only).
                Label {
                    visible: AppFeatures.cloudSync
                    text: qsTr("Account")
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.ExtraBold
                    color: Theme.ink2
                }
                Rectangle {
                    id: settingsAccountRow
                    objectName: "settingsAccountRow"
                    visible: AppFeatures.cloudSync
                    Layout.fillWidth: true
                    implicitHeight: 68
                    radius: Theme.radiusCard
                    color: Theme.surface
                    border.color: Theme.outline
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.space3
                        spacing: Theme.space3
                        Rectangle {
                            width: 40
                            height: 40
                            radius: 20
                            color: Theme.surface2
                            Rectangle {
                                width: 14
                                height: 14
                                radius: 7
                                color: Theme.primary
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.top: parent.top
                                anchors.topMargin: 8
                            }
                            Rectangle {
                                width: 22
                                height: 12
                                radius: 6
                                color: Theme.primary
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 6
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: qsTr("Cloud account")
                                color: Theme.ink
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: {
                                    const email = SettingsManager ? (SettingsManager.email || "") : ""
                                    const name = SettingsManager ? (SettingsManager.userName || "") : ""
                                    if (name && email)
                                        return qsTr("Signed in as %1").arg(email)
                                    if (name)
                                        return qsTr("Signed in as %1").arg(name)
                                    return qsTr("Not signed in")
                                }
                                color: Theme.ink2
                                font.pixelSize: Theme.fontCaption
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        KButton {
                            objectName: (SettingsManager && SettingsManager.userName
                                         && String(SettingsManager.userName).trim())
                                        ? "settingsSignOutButton" : "settingsSignInButton"
                            Layout.preferredHeight: 36
                            variant: "outline"
                            text: (SettingsManager && SettingsManager.userName
                                   && String(SettingsManager.userName).trim())
                                  ? qsTr("Sign out") : qsTr("Sign in")
                            onClicked: {
                                const signedIn = SettingsManager && SettingsManager.userName
                                                 && String(SettingsManager.userName).trim()
                                if (signedIn) {
                                    SettingsManager.setUserName("")
                                    SettingsManager.setEmail("")
                                    SettingsManager.saveSettings()
                                } else if (typeof registrationDialog !== "undefined" && registrationDialog) {
                                    registrationDialog.openWithReason(qsTr("Sign in to the cloud"))
                                }
                            }
                        }
                    }
                }

                // User Name
                Label { text: qsTr("User Name") }
                TextField {
                    placeholderTextColor: Theme.ink2
                    objectName: "settingsUserNameField"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.userName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setUserName(text) : ""
                }

                // Email
                Label { text: qsTr("Email") }
                TextField {
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.email : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setEmail(text) : ""
                }

                Label { text: qsTr("Referral") }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    // Referral Code Text Field

                    TextField {
                        id: referralCodeTextField
                        placeholderTextColor: Theme.ink2
                        Layout.fillWidth: true
                        Layout.preferredHeight: Theme.tapTarget
                        text: SettingsManager ? SettingsManager.userReferralCodeHash : ""
                        enabled: false
                    }

                    Button {
                        text: qsTr("Copy")
                        onClicked: {
                            clipboard.setText(referralCodeTextField.text)
                        }
                    }

                }

                // First Name
                Label { text: qsTr("First Name") }
                TextField {
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.firstName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setFirstName(text) : ""
                }

                // Last Name
                Label { text: qsTr("Last Name") }
                TextField {
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.lastName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setLastName(text) : ""
                }
            }

            // Diagnostics
            GridLayout {
                id: diagnosticsPage
                // A wide panel, as of a turned phone, is low: two columns keep the rows in view
                columns: width >= settingsDialog.twoColumnsFrom ? 2 : 1
                rowSpacing: 0
                columnSpacing: Theme.space3

                // Logging toggle — off the feature table in simple
                CheckBox {
                    objectName: "enableLoggingCheck"
                    Layout.fillWidth: true
                    text: qsTr("Enable Logging")
                    visible: AppFeatures.logging
                    checked: SettingsManager ? SettingsManager.loggingEnabled : false
                    onCheckedChanged: {
                        if (SettingsManager && SettingsManager.loggingEnabled !== checked) {
                            SettingsManager.setLoggingEnabled(checked);
                        }
                    }
                }

                Repeater {
                    model: settingsDialog.diagnostics
                    KListRow {
                        required property var modelData
                        objectName: "settingsAction-" + modelData.kind
                        Layout.fillWidth: true
                        text: modelData.title
                        onClicked: settingsDialog.actionRequested(modelData.kind)
                    }
                }
            }

        }
        }

        ScrollBar {
            id: settingsScrollBar
            objectName: "settingsScrollBar"
            Layout.fillHeight: true
            Layout.preferredWidth: settingsDialog.scrollBarReserve
            orientation: Qt.Vertical
            policy: pagesFlick.contentHeight > pagesFlick.height
                    ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            size: pagesFlick.visibleArea.heightRatio
            position: pagesFlick.visibleArea.yPosition
            onPositionChanged: {
                if (!pressed)
                    return
                pagesFlick.contentY = position * pagesFlick.contentHeight
            }
        }
        }

        DialogButtonBox {
            id: turnedSettingsButtons
            visible: useTurnedLayout
            Layout.fillWidth: true
            Button {
                objectName: "settingsOk"
                text: qsTr("OK")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                onClicked: settingsDialog.accept()
            }
            Button {
                objectName: "settingsCancel"
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: settingsDialog.reject()
            }
        }
    }
            }
        }
    }

    // Save and Cancel buttons (portrait). Turned mode uses turnedSettingsButtons inside the panel.
    standardButtons: Dialog.NoButton
    footer: DialogButtonBox {
        id: settingsFooter
        visible: !settingsDialog.useTurnedLayout
        height: visible ? Math.max(implicitHeight, Theme.tapTarget) : 0
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "settingsOk"
            text: qsTr("OK")
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            onClicked: settingsDialog.accept()
        }
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "settingsCancel"
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: settingsDialog.reject()
        }
    }

    onAccepted: {
        SettingsManager ? SettingsManager.saveSettings() : ""
    }

    onRejected: {
        SettingsManager ? SettingsManager.loadSettings() : ""
    }
}
