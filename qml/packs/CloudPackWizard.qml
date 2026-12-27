import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Dialogs
import "../components/RotatedAnchor.js" as RotatedAnchor

// "Add a cloud pack": makes a model pack that recognises on a server (Roboflow or the user's
// own), asks for the key and for consent to send photos there, and can try one photo before
// saving. Nothing is saved until Save. Turned over a portrait-locked screen: upright
// centred panel (RotatedAnchor).
Dialog {
    id: wizard
    objectName: "cloudPackWizard"
    topMargin: useTurnedLayout ? 0 : systemBarsInsets.top
    bottomMargin: useTurnedLayout ? 0 : keyboard.insets.bottom
    leftMargin: useTurnedLayout ? 0 : systemBarsInsets.left
    rightMargin: useTurnedLayout ? 0 : systemBarsInsets.right
    padding: 0

    signal packAdded(string message)

    readonly property int serviceStep: 0
    readonly property int whereStep: 1
    readonly property int keyStep: 2
    readonly property int tryStep: 3
    readonly property real widthShare: 0.94
    readonly property real heightShare: 0.9
    readonly property int classNamesLines: 3 // the height of the class names field, in text lines
    readonly property int turnedPreferredWidth: 720
    readonly property int scrollBarReserve: Theme.space5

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

    property KKeyboardRoom keyboard: KKeyboardRoom {
        host: wizard.parent
        flick: wizardFlick
        bars: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
        onInsetsChanged: if (wizard.useTurnedLayout) wizard.layoutTurned()
    }

    function visualRect() {
        if (!useTurnedLayout)
            return Qt.rect(x, y, width, height)
        return Qt.rect(laidBoxX, laidBoxY, laidBoxW, laidBoxH)
    }

    function layoutTurned() {
        if (!parent || openRotation === 0) {
            laidPanelRotation = 0
            return
        }
        const insets = keyboard.insets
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


    readonly property var services: [
        { id: "roboflow", name: qsTr("Roboflow model"),
          hint: qsTr("An object detection model trained on Roboflow. You need its project name and version, and your Roboflow API key."),
          modelLabel: qsTr("Model (project/version)"), modelExample: "my-project/3" },
        { id: "roboflow-workflow", name: qsTr("Roboflow Workflow"),
          hint: qsTr("A Roboflow Workflow that finds objects. You need its address and your Roboflow API key."),
          modelLabel: qsTr("Workflow (workspace/workflows/name)"), modelExample: "my-space/workflows/my-workflow" },
        { id: "http", name: qsTr("My own server"),
          hint: qsTr("Any server that takes a photo over https and answers with boxes. You describe the request and the answer."),
          modelLabel: "", modelExample: "" }
    ]
    readonly property var bodies: [
        { id: "multipart", name: qsTr("Form upload") },
        { id: "base64", name: qsTr("Base64 text") },
        { id: "json", name: qsTr("JSON") },
        { id: "jpeg", name: qsTr("Raw JPEG") }
    ]
    readonly property var current: {
        const idx = serviceBox ? serviceBox.currentIndex : 0
        if (idx >= 0 && idx < services.length)
            return services[idx]
        return services[0]
    }
    readonly property bool ownServer: !!(current && current.id === "http")

    property int step: serviceStep
    // An old result describes old answers
    onStepChanged: { testMessage = ''; testOk = false }
    property bool testing: false
    property string testMessage
    property bool testOk: false
    property string saveError

    readonly property bool hasResponsePath: ownServer || current.id === "roboflow-workflow"

    // Only the fields the chosen service shows: one left in a field that is hidden now must not
    // reach the pack. withSecrets: the key and the consent, which are not part of the pack's manifest.
    function answers(withSecrets) {
        return {
            service: current.id,
            name: nameField.text,
            classNames: classNamesField.text,
            model: ownServer ? "" : modelField.text,
            url: ownServer ? urlField.text : "",
            body: ownServer ? bodies[bodyBox.currentIndex].id : "",
            keyHeader: ownServer ? keyHeaderField.text : "",
            responseList: hasResponsePath ? responseListField.text : "",
            apiKey: withSecrets ? keyField.text : "",
            allowed: withSecrets ? consent.checked : false
        }
    }
    readonly property var check: (typeof packManager !== "undefined" && packManager)
                                 ? packManager.checkCloudAnswers(answers(false))
                                 : ({ error: "", host: "" })
    readonly property string problem: check.error || ""
    readonly property string host: check.host || ""

    function resetWizard() {
        step = serviceStep
        testing = false
        testMessage = ""
        testOk = false
        saveError = ""
        consent.checked = false
        keyField.text = ""
    }

    modal: true
    dim: true
    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }
    readonly property real portraitWidth: parent ? parent.width * widthShare : 390
    // Sized from the form body (Dialog.implicitHeight is 0 with a custom contentItem).
    readonly property real portraitHeight: {
        if (!parent)
            return Theme.tapTarget * 8
        const avail = Math.max(0, parent.height - topMargin - bottomMargin)
        const bodyH = wizardBody.implicitHeight
                      + (wizardFooter.visible ? wizardFooter.implicitHeight : 0)
                      + Theme.space4
        const floor = parent.width > parent.height ? parent.height * 0.7 : Theme.tapTarget * 6
        return Math.min(Math.max(bodyH, floor), avail * heightShare)
    }
    width: useTurnedLayout ? (parent ? parent.width : 390) : portraitWidth
    height: useTurnedLayout ? (parent ? parent.height : 844) : portraitHeight
    x: useTurnedLayout ? 0 : (parent ? Math.round((parent.width - width) / 2) : 0)
    y: useTurnedLayout ? 0 : (parent ? Math.round((parent.height - height) / 2) : 0)
    title: useTurnedLayout ? "" : qsTr("Add a cloud model")
    closePolicy: Popup.CloseOnEscape

    // The fills of the title and the buttons would cover the dialog's edge; some styles read
    // their size, so they are hidden and stay
    Binding {
        target: wizard.header ? wizard.header.background : null
        property: "visible"
        value: false
        when: target !== null
    }
    Binding {
        target: wizard.footer ? wizard.footer.background : null
        property: "visible"
        value: false
        when: target !== null
    }

    background: Rectangle {
        color: useTurnedLayout ? "transparent" : Theme.surface
        radius: useTurnedLayout ? 0 : Theme.radiusCard
        border.color: useTurnedLayout ? "transparent" : Theme.edge
    }

    onLiveDeviceRotationChanged: {
        if (!opened && !visible)
            return
        if (liveDeviceRotation === openRotation)
            return
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onAboutToShow: {
        resetWizard()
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

    contentItem: Item {
        // The dialog sizes itself from the form, not from this wrapper
        implicitWidth: wizardBody.implicitWidth
        implicitHeight: useTurnedLayout ? 0 : wizardBody.implicitHeight
        width: wizard.availableWidth
        height: wizard.availableHeight

        MouseArea {
            anchors.fill: parent
            visible: useTurnedLayout
            onClicked: wizard.close()
        }

        Item {
            objectName: "wizardVisualBox"
            anchors.fill: useTurnedLayout ? undefined : parent
            x: useTurnedLayout ? wizard.laidBoxX : 0
            y: useTurnedLayout ? wizard.laidBoxY : 0
            width: useTurnedLayout ? wizard.laidBoxW : parent.width
            height: useTurnedLayout ? wizard.laidBoxH : parent.height

            MouseArea {
                anchors.fill: parent
                onClicked: { }
            }

            Item {
                objectName: "wizardRotatedPanel"
                anchors.centerIn: parent
                width: useTurnedLayout ? wizard.laidPanelW : parent.width
                height: useTurnedLayout ? wizard.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? wizard.laidPanelRotation : 0
                clip: true

                Rectangle {
                    anchors.fill: parent
                    visible: useTurnedLayout
                    radius: Theme.radiusCard
                    color: Theme.surface
                    border.color: Theme.edge
                }

                ColumnLayout {
                    id: wizardBody
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space3
                    anchors.rightMargin: Theme.space3
                    anchors.topMargin: useTurnedLayout ? Theme.space3 : 0
                    anchors.bottomMargin: useTurnedLayout ? Theme.space3 : 0
                    spacing: Theme.space2

                    Label {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        text: qsTr("Add a cloud model")
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.ExtraBold
                        color: Theme.ink
                    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: useTurnedLayout ? 0 : pages.implicitHeight
        spacing: 0

    Flickable {
        id: wizardFlick
        // The dialog sizes itself from this, so the pages' size is passed on
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: useTurnedLayout ? 0 : pages.implicitHeight
        implicitWidth: pages.implicitWidth
        implicitHeight: pages.implicitHeight
        clip: true
        contentHeight: pages.implicitHeight
        contentWidth: width
        boundsBehavior: Flickable.StopAtBounds

        StackLayout {
            id: pages
            width: wizardFlick.width
            currentIndex: wizard.step

            // 1. The service
            ColumnLayout {
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("Where is the model?"); font.bold: true }
                ComboBox {
                    id: serviceBox
                    objectName: "wizardServiceCombo"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    model: wizard.services
                    textRole: "name"
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    text: wizard.current.hint
                }
            }

            // 2. Which model
            ColumnLayout {
                Label {
                    visible: !wizard.ownServer
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap // a path with no spaces breaks anywhere
                    text: wizard.current.modelLabel
                }
                KLineField {
                    id: modelField
                    placeholderTextColor: Theme.ink2
                    objectName: "wizardModelField"
                    visible: !wizard.ownServer
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    placeholderText: wizard.current.modelExample
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: wizard.ownServer; text: qsTr("Server address (https://...)") }
                KLineField {
                    id: urlField
                    placeholderTextColor: Theme.ink2
                    objectName: "wizardUrlField"
                    visible: wizard.ownServer
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    placeholderText: "https://example.org/detect"
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: wizard.ownServer; text: qsTr("How the photo is sent") }
                ComboBox {
                    id: bodyBox
                    visible: wizard.ownServer
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    model: wizard.bodies
                    textRole: "name"
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: wizard.ownServer; text: qsTr("Header for the API key (empty: Authorization)") }
                KLineField {
                    id: keyHeaderField
                    placeholderTextColor: Theme.ink2
                    visible: wizard.ownServer
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    placeholderText: "Authorization"
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                }
                Label {
                    visible: wizard.hasResponsePath
                    text: qsTr("Where the boxes are in the answer (empty: the usual place)")
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                KLineField {
                    id: responseListField
                    placeholderTextColor: Theme.ink2
                    visible: wizard.hasResponsePath
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    placeholderText: wizard.ownServer ? "result.objects" : "0.predictions.predictions"
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("Name of the model (optional)") }
                KLineField {
                    id: nameField
                    placeholderTextColor: Theme.ink2
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("Class names (optional): one per line, as \"16 = name\" or just names in the model's order")
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: nameField.implicitHeight * wizard.classNamesLines
                    KTextBox {
                        id: classNamesField
                        wrapMode: TextEdit.Wrap
                        inputMethodHints: Qt.ImhNoPredictiveText
                        placeholderText: "16 = helmet"
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    color: "red"
                    visible: text !== ""
                    text: wizard.step === wizard.whereStep ? wizard.problem : ""
                }
            }

            // 3. Key and consent
            ColumnLayout {
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("API key"); font.bold: true }
                KLineField {
                    id: keyField
                    placeholderTextColor: Theme.ink2
                    objectName: "wizardKeyField"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.tapTarget
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    placeholderText: wizard.ownServer ? qsTr("empty if the server needs none") : ""
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere // a long host has no spaces
                    text: qsTr("The key stays on this device and is sent only to %1.").arg(wizard.host)
                }
                WrappedCheckBox {
                    id: consent
                    objectName: "wizardConsentCheck"
                    Layout.fillWidth: true
                    text: qsTr("Send my photos to %1 for recognition").arg(wizard.host)
                }
            }

            // 4. Try one photo, then save
            ColumnLayout {
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: qsTr("Try it"); font.bold: true }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("Choose a photo to send, to see whether the key and the model work. You can also save without trying.")
                }
                RowLayout {
                    Button {
                        objectName: "wizardChoosePhoto"
                        text: qsTr("Choose a photo")
                        enabled: !wizard.testing
                        onClicked: photoDialog.open()
                    }
                    BusyIndicator {
                        running: wizard.testing
                        visible: running
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    color: wizard.testOk ? "green" : "red"
                    visible: text !== ""
                    text: wizard.testMessage
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    color: "red"
                    visible: text !== ""
                    text: wizard.saveError
                }
            }
        }
    }

    KScrollBar {
        id: wizardScrollBar
        moving: wizardFlick.moving
        objectName: "wizardScrollBar"
        Layout.fillHeight: true
        Layout.preferredWidth: wizard.scrollBarReserve
        orientation: Qt.Vertical
        policy: wizardFlick.contentHeight > wizardFlick.height
                ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        size: wizardFlick.visibleArea.heightRatio
        position: wizardFlick.visibleArea.yPosition
        onPositionChanged: {
            if (!pressed)
                return
            wizardFlick.contentY = position * wizardFlick.contentHeight
        }
    }
    }

                    DialogButtonBox {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        Button {
                            objectName: "wizardCancel"
                            text: qsTr("Cancel")
                            onClicked: wizard.close()
                        }
                        Button {
                            objectName: "wizardBack"
                            text: qsTr("Back")
                            visible: wizard.step > wizard.serviceStep
                            enabled: !wizard.testing
                            onClicked: wizard.step -= 1
                        }
                        Button {
                            objectName: wizard.step === wizard.tryStep ? "wizardSave" : "wizardNext"
                            text: wizard.step === wizard.tryStep ? qsTr("Save") : qsTr("Next")
                            enabled: !wizard.testing
                                     && (wizard.step !== wizard.whereStep || wizard.problem === "")
                                     && (wizard.step !== wizard.keyStep || consent.checked)
                            onClicked: {
                                if (wizard.step < wizard.tryStep) {
                                    wizard.step += 1
                                    return
                                }
                                wizard.saveError = packManager.createCloudPack(wizard.answers(true))
                                if (wizard.saveError === "") {
                                    wizard.packAdded(qsTr("Cloud model added"))
                                    wizard.close()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    footer: DialogButtonBox {
        id: wizardFooter
        visible: !wizard.useTurnedLayout
        height: visible ? Math.max(implicitHeight, Theme.tapTarget) : 0
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "wizardCancel"
            text: qsTr("Cancel")
            onClicked: wizard.close()
        }
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "wizardBack"
            text: qsTr("Back")
            visible: wizard.step > wizard.serviceStep
            enabled: !wizard.testing
            onClicked: wizard.step -= 1
        }
        Button {
            implicitHeight: Theme.tapTarget
            objectName: wizard.step === wizard.tryStep ? "wizardSave" : "wizardNext"
            text: wizard.step === wizard.tryStep ? qsTr("Save") : qsTr("Next")
            enabled: !wizard.testing
                     && (wizard.step !== wizard.whereStep || wizard.problem === "")
                     && (wizard.step !== wizard.keyStep || consent.checked)
            onClicked: {
                if (wizard.step < wizard.tryStep) {
                    wizard.step += 1
                    return
                }
                wizard.saveError = packManager.createCloudPack(wizard.answers(true))
                if (wizard.saveError === "") {
                    wizard.packAdded(qsTr("Cloud model added"))
                    wizard.close()
                }
            }
        }
    }

    FileDialog {
        id: photoDialog
        title: qsTr("Choose a photo")
        fileMode: FileDialog.OpenFile
        nameFilters: [ qsTr("Photos (*.jpg *.jpeg *.png)") ]
        onAccepted: {
            wizard.testing = true
            wizard.testMessage = ""
            packManager.testCloudPack(wizard.answers(true), selectedFile.toString())
        }
    }

    Connections {
        target: packManager
        function onCloudTestFinished(success, message) {
            if (!wizard.visible)
                return
            wizard.testing = false
            wizard.testOk = success
            wizard.testMessage = message
        }
    }
}
