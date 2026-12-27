import "../.."
import ".."
import "../sheets"
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Dialogs
import "../components/RotatedAnchor.js" as RotatedAnchor

Dialog {
    id: settingsDialog
    objectName: "settingsDialog"
    // The whole window: the content keeps clear of the system bars itself
    margins: 0
    title: ""
    padding: 0
    // A style may set these by itself, and the named side wins over padding
    topPadding: 0
    bottomPadding: 0
    modal: true
    dim: true

    readonly property real maxWidth: 720 // of the column of rows, on a wide window
    // The service actions of the Diagnostics screen, each {kind, title}; the opener runs them
    property var diagnostics: []
    property string aboutTitle: ""
    signal actionRequested(string kind)

    // While the phone is turned the title over the photo is hidden: the heading of the open
    // project then opens the panel the title would
    property bool headingOpensProject: false
    property int photoCount: 0
    property string openProjectName: ""
    function refreshOpenProject() {
        if (typeof dataController === "undefined" || !dataController)
            return
        const open = (dataController.ownProjects() || [])
                     .find(project => project.projectId === dataController.currentProject)
        openProjectName = open ? open.name : ""
        photoCount = open ? open.photos : 0
    }
    Connections {
        target: dataController
        ignoreUnknownSignals: true
        function onCurrentProjectChanged() { settingsDialog.refreshOpenProject() }
        function onProjectModelChanged() { settingsDialog.refreshOpenProject() }
    }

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
    readonly property string lookNote: {
        const scheme = Theme.colorScheme === "Light" ? qsTr("Light")
                       : Theme.colorScheme === "Dark" ? qsTr("Dark") : qsTr("System")
        if (typeof appLanguage === "undefined" || !appLanguage)
            return scheme
        const chosen = appLanguage.languages.find(language => language.code === appLanguage.choice)
        const language = chosen ? chosen.name : qsTr("As on the phone")
        return scheme + " · " + language
    }
    // The rows of the first screen. A group is one card; the rows of an "action" leave the list
    // where it is and open over it
    readonly property var sections: {
        const material = "qrc:/icons/material/"
        const all = [
            { id: "send", group: "project", action: true, title: qsTr("Send images"), icon: "send",
              shown: AppFeatures.sending, enabled: photoCount > 0,
              note: photoCount > 0 ? "" : qsTr("No photos yet") },
            { id: "export", group: "project", action: true, title: qsTr("Export (YOLO + COCO)"),
              icon: "file_export", shown: AppFeatures.serviceMenu || AppFeatures.localExport,
              enabled: photoCount > 0, note: photoCount > 0 ? "" : qsTr("No photos yet") },
            { id: "projects", group: "library", action: true, title: qsTr("Projects"),
              icon: "folder", shown: true, note: "" },
            { id: "models", group: "library", title: qsTr("Models"), icon: "list", shown: true,
              note: packManager ? qsTr("Installed: %1").arg(packManager.packs.length) : "" },
            { id: "boxes", group: "options", title: qsTr("Boxes"), icon: "square", shown: true,
              note: qsTr("Tighter boxes, confidence percent") },
            { id: "look", group: "options", title: qsTr("Look and language"), icon: "preview",
              shown: true, note: lookNote },
            { id: "camera", group: "options", title: qsTr("Camera"), icon: "photo_camera",
              shown: true, note: qsTr("Preview before saving, flash") },
            // An account is one on our own server, which an edition may not have
            { id: "account", group: "app", title: qsTr("Account"), icon: "manage_accounts",
              shown: AppFeatures.cloudSync,
              note: SettingsManager && SettingsManager.userName
                    ? SettingsManager.userName : qsTr("Not signed in") },
            { id: "diagnostics", group: "app", title: qsTr("Diagnostics"), icon: "build",
              shown: AppFeatures.logging || diagnostics.length > 0, note: "" },
            // Opens over the photo, not as a screen of Settings
            { id: "about", group: "app", action: true, title: aboutTitle, icon: "info",
              shown: aboutTitle !== "", note: Qt.application.version }
        ]
        return all.filter(section => section.shown)
                  .map(section => Object.assign(section, { icon: material + section.icon + ".svg" }))
    }
    readonly property var groups: ["project", "library", "options", "app"]
        .filter(group => sections.some(section => section.group === group))
    readonly property string sectionTitle: {
        // "send" is also the page of where to send, which is not the row "Send images"
        for (const section of sections) {
            if (section.id === currentSection && !section.action)
                return section.title
        }
        const titles = { send: qsTr("Where to send"), photos: qsTr("Photos and boxes"),
                         model: targetName, modelClasses: qsTr("Classes"), project: qsTr("Project") }
        return titles[currentSection] || qsTr("Settings")
    }

    // The section Settings was opened straight at; Back from it leaves
    property string entrySection: ""
    property bool modelsFromProject: false

    // One step back: from a setting to the page of its model or project, and from there on
    property alias projectEditor: projectPage

    function goUp() {
        const owner = projectId > 0 ? "project" : modelId ? "model" : "list"
        if (entrySection !== "" && currentSection === entrySection) {
            reject()
            return
        }
        if (currentSection === "models" && modelsFromProject) {
            modelsFromProject = false
            currentSection = "project"
            projectPage.refresh()
            return
        }
        if (currentSection === "send" || currentSection === "photos")
            currentSection = owner
        else if (currentSection === "modelClasses")
            currentSection = "model"
        else if (currentSection === "model") {
            modelId = ""
            currentSection = "models"
        } else if (currentSection === "project") {
            if (projectPage.leave())
                reject()
        } else if (currentSection === "list")
            reject()
        else
            currentSection = "list"
    }

    function openModel(id) {
        modelId = id
        currentSection = "model"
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
    Component.onCompleted: {
        editTarget()
        refreshOpenProject()
    }

    property int openRotation: 0
    property real laidPanelRotation: 0
    readonly property bool useTurnedLayout: openRotation !== 0
    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    property KKeyboardRoom keyboard: KKeyboardRoom {
        host: settingsDialog.parent
        flick: pagesFlick
        bars: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
    }
    readonly property var insets: keyboard.insets
    readonly property rect safeArea: Qt.rect(insets.left, insets.top,
                                             width - insets.left - insets.right,
                                             height - insets.top - insets.bottom)
    readonly property bool sideways: openRotation === 90 || openRotation === 270
    readonly property real laidPanelW: sideways ? safeArea.height : safeArea.width
    readonly property real laidPanelH: sideways ? safeArea.width : safeArea.height

    x: 0
    y: 0
    width: parent ? parent.width : 390
    height: parent ? parent.height : 844

    background: Rectangle {
        color: Theme.background
    }

    // Where the content is, as seen on the screen
    function visualRect() {
        return safeArea
    }

    function panelItem() {
        return rotatedPanel
    }

    function layoutTurned() {
        if (!parent || openRotation === 0) {
            laidPanelRotation = 0
            return
        }
        laidPanelRotation = RotatedAnchor.centredDialogLayout(parent.width, parent.height, openRotation,
                                                              insets, 0, maxWidth).rotation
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

    property double shownAt: 0

    onAboutToShow: {
        shownAt = Date.now()
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onOpened: {
        if (useTurnedLayout)
            layoutTurned()
    }

    // There is no button to confirm with: what was changed is saved on the way out
    onClosed: {
        SettingsManager ? SettingsManager.saveSettings() : ""
        projectPage.save()
        if (typeof uploadManager !== "undefined" && uploadManager && packManager)
            uploadManager.editingPackId = packManager.activeId
        openRotation = 0
        laidPanelRotation = 0
    }

    // Back leaves a section before it leaves Settings, and is taken here at the list too. The one
    // place that takes the key: a second one would make two steps of one press
    Shortcut {
        sequences: ["Back", "Esc"]
        enabled: settingsDialog.opened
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
        title: qsTr("Delete the model?")
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("\"%1\" is deleted from this device. Photos annotated with it keep their boxes.")
                  .arg(deleteConfirm.packName)
        }
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: {
            packMessage.result = packManager.removePack(packId)
            // The open project goes on with another of its models
            dataController.useProjectModel()
            if (settingsDialog.modelId === packId) {
                settingsDialog.modelId = ""
                settingsDialog.currentSection = "models"
            }
        }
    }

    // The Back key is one step back here too, not the whole page
    contentItem: Item {
        id: settingsHost
        implicitHeight: settingsColumn.implicitHeight

        Item {
            id: visualBox
            objectName: "settingsVisualBox"
            x: settingsDialog.safeArea.x
            y: settingsDialog.safeArea.y
            width: settingsDialog.safeArea.width
            height: settingsDialog.safeArea.height

            Item {
                id: rotatedPanel
                objectName: "settingsRotatedPanel"
                anchors.centerIn: parent
                width: settingsDialog.laidPanelW
                height: settingsDialog.laidPanelH
                transformOrigin: Item.Center
                rotation: settingsDialog.laidPanelRotation
                clip: true

    ColumnLayout {
        id: settingsColumn
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 2 * Theme.space4, settingsDialog.maxWidth)

        // The screen's title, with the way back to the list
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.space3
            Layout.bottomMargin: Theme.space3
            spacing: Theme.space2

            KButton {
                objectName: "settingsBack"
                variant: "icon"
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
            // The same page as the last row, without scrolling to it
            KButton {
                objectName: "settingsAboutButton"
                visible: settingsDialog.currentSection === "list" && settingsDialog.aboutTitle !== ""
                variant: "icon"
                iconSource: "qrc:/icons/material/info.svg"
                Accessible.name: settingsDialog.aboutTitle
                // It stands where the ⋮ did: the second tap of a double one is not for it
                onClicked: if (Date.now() - settingsDialog.shownAt >= Qt.styleHints.mouseDoubleClickInterval)
                               settingsDialog.actionRequested("about")
            }
        }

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

            // The sections in their groups; each opens as its own screen
            ColumnLayout {
                id: listPage
                spacing: Theme.space3

                Repeater {
                    model: settingsDialog.groups

                    ColumnLayout {
                        id: group
                        required property string modelData
                        readonly property var rows: settingsDialog.sections.filter(
                                                        section => section.group === modelData)
                        // An edition that neither sends nor exports keeps the open project's name
                        visible: rows.length > 0 || modelData === "project"
                        Layout.fillWidth: true
                        spacing: Theme.space2

                        AbstractButton {
                            id: heading
                            objectName: "settingsProjectHeading"
                            readonly property bool leads: settingsDialog.headingOpensProject
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.space4
                            Layout.rightMargin: Theme.space4
                            visible: group.modelData === "project"
                                     && settingsDialog.openProjectName !== ""
                            text: settingsDialog.openProjectName
                            enabled: leads
                            implicitHeight: leads ? Math.max(Theme.tapTarget, headingLine.implicitHeight)
                                                  : headingLine.implicitHeight
                            onClicked: settingsDialog.actionRequested("photo")
                            contentItem: RowLayout {
                                id: headingLine
                                Label {
                                    Layout.fillWidth: true
                                    text: heading.text
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.ExtraBold
                                    color: Theme.ink2
                                }
                                Label {
                                    visible: heading.leads
                                    text: "›"
                                    font.pixelSize: Theme.fontTitle
                                    color: Theme.ink2
                                }
                            }
                        }

                        Rectangle {
                            visible: group.rows.length > 0
                            Layout.fillWidth: true
                            implicitHeight: rowColumn.implicitHeight
                            radius: Theme.radiusCard
                            color: Theme.surface

                            ColumnLayout {
                                id: rowColumn
                                width: parent.width
                                spacing: 0

                                Repeater {
                                    model: group.rows

                                    KCardRow {
                                        required property var modelData
                                        required property int index
                                        objectName: "settingsSection-" + modelData.id
                                        Layout.fillWidth: true
                                        grouped: true
                                        iconSource: modelData.icon
                                        text: modelData.title
                                        note: modelData.note
                                        enabled: modelData.enabled !== false
                                        onClicked: {
                                            if (modelData.action)
                                                settingsDialog.actionRequested(modelData.id)
                                            else
                                                settingsDialog.currentSection = modelData.id
                                        }

                                        Rectangle {
                                            visible: parent.index > 0
                                            x: Theme.space4
                                            width: parent.width - 2 * Theme.space4
                                            height: 1
                                            color: Theme.outline
                                            opacity: 0.5
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Under the last card the same space as between cards
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 0
                }
            }

            // Models: adding or deleting one takes effect at once
            ColumnLayout {
                id: modelPage
                spacing: Theme.space3
                // Counts the changes of the project's models, for the rows to ask again
                property int projectModels: 0

                Connections {
                    target: dataController
                    ignoreUnknownSignals: true
                    function onProjectModelChanged() { modelPage.projectModels += 1 }
                    function onCurrentProjectChanged() { modelPage.projectModels += 1 }
                }

                Label {
                    Layout.fillWidth: true
                    visible: packManager.packs.length === 0
                    wrapMode: Text.WordWrap
                    text: qsTr("No model: photos are not recognised")
                }

                Repeater {
                    model: packManager.packs

                    KCardRow {
                        required property var modelData
                        objectName: "settingsPackRow"
                        Layout.fillWidth: true
                        text: modelData.name + (modelData.version ? " " + modelData.version : "")
                        note: {
                            const notes = []
                            if (modelData.bundled)
                                notes.push(qsTr("Built in"))
                            if (modelPage.projectModels >= 0 && dataController
                                    && dataController.currentProject > 0
                                    && dataController.recognisingModels.indexOf(modelData.id) >= 0)
                                notes.push(qsTr("Recognises in this project"))
                            return notes.join(" · ")
                        }
                        onClicked: settingsDialog.openModel(modelData.id)
                    }
                }

                Flow { // wraps on a narrow screen instead of widening the whole tab
                    Layout.fillWidth: true
                    spacing: 8
                    KButton {
                        objectName: "addZipPackButton"
                        variant: "outline"
                        text: qsTr("Add a model (.zip)")
                        visible: AppFeatures.packAdding
                        enabled: !packManager.importing
                        onClicked: packFileDialog.open()
                    }
                    KButton {
                        objectName: "addCloudPackButton"
                        variant: "outline"
                        text: qsTr("Add a cloud model")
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
                    text: packManager.importing ? qsTr("Adding the model...") : result
                }

                Item { Layout.fillHeight: true }

                FileDialog {
                    id: packFileDialog
                    title: qsTr("Choose a model")
                    fileMode: FileDialog.OpenFile
                    nameFilters: [ qsTr("Model (*.zip)") ]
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
                          : qsTr("For the model %1").arg(settingsDialog.targetName)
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
                WrappedCheckBox {
                    objectName: "showConfidenceCheck"
                    Layout.fillWidth: true
                    visible: typeof mainWindow !== "undefined" && !!mainWindow
                    text: qsTr("Show confidence % on boxes")
                    checked: visible && mainWindow.showConfidence
                    onToggled: mainWindow.showConfidence = checked
                }

                WrappedCheckBox {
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
            }

            ProjectPage {
                id: projectPage
                projectId: settingsDialog.projectId
                onSectionRequested: section => {
                    // Back from the models returns to the project that asked for one more
                    settingsDialog.modelsFromProject = section === "models"
                    settingsDialog.currentSection = section
                }
                onClassesRequested: settingsDialog.actionRequested("classes")
                onExportRequested: settingsDialog.actionRequested("export")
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
                    visible: languageChoice.visible
                    text: qsTr("Language")
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.ExtraBold
                    color: Theme.ink2
                }

                // A list, which holds any number of languages
                ColumnLayout {
                    id: languageChoice
                    objectName: "languageChoice"
                    visible: typeof appLanguage !== "undefined" && !!appLanguage
                    Layout.fillWidth: true
                    spacing: 0

                    Repeater {
                        model: languageChoice.visible
                               ? [{ code: "", name: qsTr("As on the phone") }].concat(Array.from(appLanguage.languages))
                               : []
                        delegate: KRadio {
                            required property var modelData
                            objectName: "language-" + modelData.code
                            Layout.fillWidth: true
                            // A language is named in itself
                            text: modelData.name
                            checked: appLanguage.choice === modelData.code
                            onClicked: appLanguage.choice = modelData.code
                        }
                    }
                }

                Label {
                    objectName: "languageRestartNote"
                    visible: languageChoice.visible && appLanguage.restartNeeded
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
                    text: qsTr("Preview before saving")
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
                    KCardRow {
                        required property var modelData
                        arrow: false
                        objectName: "settingsAction-" + modelData.kind
                        Layout.fillWidth: true
                        text: modelData.title
                        onClicked: settingsDialog.actionRequested(modelData.kind)
                    }
                }
            }

        }
        }

        }

                // In the margin beside the pages, so that showing it moves nothing
                KScrollBar {
                    id: settingsScrollBar
                    objectName: "settingsScrollBar"
                    moving: pagesFlick.moving
                    anchors.right: parent.right
                    y: settingsColumn.y + pagesFlick.y
                    height: pagesFlick.height
                    orientation: Qt.Vertical
                    policy: pagesFlick.contentHeight > pagesFlick.height
                            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    size: pagesFlick.visibleArea.heightRatio
                    position: pagesFlick.visibleArea.yPosition
                    onPositionChanged: {
                        if (pressed)
                            pagesFlick.contentY = position * pagesFlick.contentHeight
                    }
                }
            }
        }
    }

    standardButtons: Dialog.NoButton
}
