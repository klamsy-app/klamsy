import "../.."
import ".."
import "../sheets"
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

    // "list", or the id of the section whose screen is open
    property string currentSection: "list"
    readonly property var pageIds: ["list", "models", "send", "photos", "look", "camera",
                                    "account", "diagnostics", "boxes", "model", "modelClasses",
                                    "project"]
    // The model or the project whose page is open
    property string modelId: ""
    property int projectId: 0
    // Whose "Where to send" and "Photos and boxes" are shown
    readonly property string targetId: projectId > 0 ? "project-" + projectId
                                       : modelId || (packManager ? packManager.activeId : "")
    property string projectName: ""
    readonly property string targetName: {
        if (projectId > 0)
            return projectName
        if (!packManager || !targetId)
            return ""
        const found = packManager.packs.find(pack => pack.id === targetId)
        return found && found.name ? found.name : targetId
    }
    readonly property var sections: {
        const all = [
            { id: "models", title: qsTr("Models"), shown: true,
              note: packManager && packManager.activeId
                    ? (packManager.active.name || packManager.activeId) : "" },
            { id: "boxes", title: qsTr("Boxes"), shown: true, note: "" },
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
        const titles = { send: qsTr("Where to send"), photos: qsTr("Photos and boxes"),
                         model: targetName, modelClasses: qsTr("Classes"), project: qsTr("Project") }
        return titles[currentSection] || qsTr("Settings")
    }

    // One step back: from a setting to the page of its model or project, and from there on
    function goUp() {
        const owner = projectId > 0 ? "project" : modelId ? "model" : "list"
        if (currentSection === "send" || currentSection === "photos")
            currentSection = owner
        else if (currentSection === "modelClasses")
            currentSection = "model"
        else if (currentSection === "model") {
            modelId = ""
            currentSection = "models"
        } else if (currentSection === "project")
            close()
        else
            currentSection = "list"
    }

    function openModel(id) {
        modelId = id
        currentSection = "model"
    }

    // A project that does not use the model is asked about, never left in silence
    function useModel(id) {
        if (dataController && dataController.currentProject > 0 && !dataController.isModelOfProject(id)) {
            const pack = packManager.packs.find(candidate => candidate.id === id)
            projectModelSheet.ask(id, pack && pack.name ? pack.name : id)
        } else {
            packManager.activate(id)
        }
    }

    function editTarget() {
        if (typeof uploadManager === "undefined" || !uploadManager || !packManager)
            return
        const own = currentSection === "send" || currentSection === "photos"
        uploadManager.editingPackId = own ? targetId : packManager.activeId
    }
    onCurrentSectionChanged: {
        pagesFlick.contentY = 0
        editTarget()
    }
    Component.onCompleted: editTarget()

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
        projectPage.save()
        if (typeof uploadManager !== "undefined" && uploadManager && packManager)
            uploadManager.editingPackId = packManager.activeId
        openRotation = 0
        laidPanelRotation = 0
    }

    // Back leaves a section before it leaves Settings
    Shortcut {
        sequences: ["Back", "Esc"]
        enabled: settingsDialog.opened && settingsDialog.currentSection !== "list"
        onActivated: settingsDialog.goUp()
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
        onAccepted: {
            packMessage.result = packManager.removePack(packId)
            if (settingsDialog.modelId === packId) {
                settingsDialog.modelId = ""
                settingsDialog.currentSection = "models"
            }
        }
    }

    ClassPropertiesDialog {
        id: classProperties
        parent: Overlay.overlay
        onClosed: modelClassesPage.refresh()
    }

    ProjectModelSheet {
        id: projectModelSheet
        parent: Overlay.overlay
        onLeftProject: project => packMessage.result = qsTr("Left the project “%1”").arg(project)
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
                visible: settingsDialog.currentSection !== "list" && settingsDialog.currentSection !== "project"
                variant: "outline"
                iconSource: "qrc:/icons/material/arrow_back.svg"
                Accessible.name: qsTr("Back")
                onClicked: settingsDialog.goUp()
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
                                          cameraPage, userPage, diagnosticsPage, boxesPage,
                                          modelDetailsPage, modelClassesPage, projectPage]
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
                columns: 1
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

                Repeater {
                    model: packManager.packs

                    RowLayout {
                        id: packRow
                        required property var modelData
                        readonly property bool used: modelData.id === packManager.activeId
                        Layout.fillWidth: true
                        spacing: Theme.space2

                        KListRow {
                            objectName: "settingsPackRow"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: packRow.modelData.name
                                  + (packRow.modelData.version ? " " + packRow.modelData.version : "")
                                  + (packRow.modelData.bundled ? " " + qsTr("(built in)") : "")
                            note: "›"
                            marked: packRow.used
                            onClicked: settingsDialog.openModel(packRow.modelData.id)
                        }
                        KButton {
                            objectName: "settingsPackUse"
                            visible: !packRow.used
                            enabled: !packManager.importing
                            variant: "outline"
                            text: qsTr("Use")
                            onClicked: settingsDialog.useModel(packRow.modelData.id)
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

                Connections {
                    target: packManager
                    function onImportFinished(success, message) {
                        packMessage.result = message
                    }
                }
            }

            // Where to send, of the model or project whose page led here
            ColumnLayout {
                id: sendPage
                DestinationSettings {
                    objectName: "packDestinationEditor"
                    Layout.fillWidth: true
                    visible: AppFeatures.sending && settingsDialog.targetId !== ""
                    targetName: settingsDialog.targetName
                    ofProject: settingsDialog.projectId > 0
                }
            }

            // Photos and boxes, of the same
            ColumnLayout {
                id: photosPage
                spacing: Theme.space3
                Label {
                    objectName: "photosPackName"
                    visible: settingsDialog.targetId !== ""
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: settingsDialog.projectId > 0
                          ? qsTr("For the project %1").arg(settingsDialog.targetName)
                          : qsTr("For the model pack %1").arg(settingsDialog.targetName)
                    font.weight: Font.Bold
                    color: Theme.ink
                }
                PhotoSettings {
                    Layout.fillWidth: true
                    modelId: settingsDialog.projectId > 0 ? packManager.activeId : settingsDialog.targetId
                }
            }

            // Boxes: for the whole app
            ColumnLayout {
                id: boxesPage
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
            }

            ModelDetails {
                id: modelDetailsPage
                modelId: settingsDialog.modelId
                onUseRequested: settingsDialog.useModel(modelId)
                onSectionRequested: section => settingsDialog.currentSection = section
                onEditRequested: packEdit.openFor(modelId)
                onDeleteRequested: {
                    deleteConfirm.packId = modelId
                    deleteConfirm.packName = settingsDialog.targetName
                    deleteConfirm.open()
                }
            }

            ModelClasses {
                id: modelClassesPage
                modelId: settingsDialog.modelId
                onClassChosen: cls => classProperties.openFor(settingsDialog.modelId, cls)
            }

            ProjectPage {
                id: projectPage
                projectId: settingsDialog.projectId
                onSectionRequested: section => settingsDialog.currentSection = section
                onClassesRequested: settingsDialog.actionRequested("classes")
                onDeleted: settingsDialog.close()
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
                    text: qsTr("Ask before keeping each photo")
                    checked: SettingsManager ? SettingsManager.usePreview : false
                    onCheckedChanged: SettingsManager ? SettingsManager.setUsePreview(checked) : ""
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.space6
                    wrapMode: Text.WordWrap
                    text: qsTr("After a shot you see the photo and choose to keep it or take another.")
                    font.pixelSize: Theme.fontCaption
                    color: Theme.ink2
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
                KLineField {
                    placeholderTextColor: Theme.ink2
                    objectName: "settingsUserNameField"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.userName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setUserName(text) : ""
                }

                // Email
                Label { text: qsTr("Email") }
                KLineField {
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

                    KLineField {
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
                KLineField {
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.firstName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setFirstName(text) : ""
                }

                // Last Name
                Label { text: qsTr("Last Name") }
                KLineField {
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    text: SettingsManager ? SettingsManager.lastName : ""
                    onEditingFinished: SettingsManager ? SettingsManager.setLastName(text) : ""
                }
            }

            // Diagnostics
            ColumnLayout {
                id: diagnosticsPage
                spacing: Theme.space3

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

        KScrollBar {
            id: settingsScrollBar
            moving: pagesFlick.moving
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
