import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components/RotatedAnchor.js" as RotatedAnchor

// Edit an installed pack: class names, and for a cloud pack the consent and API key. The list of
// packs only has Activate / Edit / Delete; the key and consent live here so they are not shown for
// every other pack. Class names sit at the bottom and grow with the text (up to classNamesMaxLines),
// then scroll inside the field so they do not push the cloud controls away.
// When the phone is turned over a portrait-locked camera/photo screen, the dialog re-lays upright
// and centred (RotatedAnchor); edits are kept across turns.
Dialog {
    id: editor
    objectName: "packEditDialog"
    topMargin: useTurnedLayout ? 0 : systemBarsInsets.top
    bottomMargin: useTurnedLayout ? 0 : keyboard.insets.bottom
    leftMargin: useTurnedLayout ? 0 : systemBarsInsets.left
    rightMargin: useTurnedLayout ? 0 : systemBarsInsets.right
    padding: 0

    property string packId
    readonly property var info: (packId && typeof packManager !== "undefined" && packManager)
                                ? packManager.packInfo(packId) : ({})
    readonly property bool isCloud: !!(info.cloud)
    readonly property real widthShare: 0.94
    readonly property real heightShare: 0.9
    readonly property int classNamesMinLines: 3
    readonly property int classNamesMaxLines: 20
    readonly property int turnedPreferredWidth: 720
    readonly property int scrollBarReserve: Theme.space5

    property string message

    property string savedClassNamesText: ""
    property var classes: [] // packManager.classList(): the classes shown as labels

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

    function refreshClasses() {
        classes = packId ? packManager.classList(packId) : []
        // The text shows the labels too; keep it current unless the user has typed in it
        if (classNamesField.text === savedClassNamesText) {
            savedClassNamesText = packManager.classNamesText(packId)
            classNamesField.text = savedClassNamesText
        }
    }

    function openFor(id) {
        packId = id
        message = ""
        asText.checked = false
        classes = packManager.classList(id)
        const text = packManager.classNamesText(id)
        classNamesField.text = text
        savedClassNamesText = text
        const pack = packManager.packInfo(id)
        if (pack.cloud) {
            allowCloud.checked = packManager.cloudAllowed(id)
            apiKeyField.text = packManager.apiKey(id)
        } else {
            allowCloud.checked = false
            apiKeyField.text = ""
        }
        open()
    }

    // Close used to leave typed names unsaved (easy to miss with the tall field). Save on close if
    // the text changed; keep the dialog open and show the error when the text is refused.
    function saveClassNamesIfNeeded() {
        if (classNamesField.text === savedClassNamesText)
            return true
        const error = packManager.setClassNames(packId, classNamesField.text)
        if (error) {
            message = error
            return false
        }
        classNamesField.text = packManager.classNamesText(packId)
        savedClassNamesText = classNamesField.text
        message = qsTr("Class names saved")
        return true
    }

    // How many text lines the class-names viewport should show (grows with content, capped)
    function classNamesVisibleLines(text) {
        if (!text || text.length === 0)
            return classNamesMinLines
        const parts = text.split(/\r\n|\n|\r/)
        const count = Math.max(parts.length, 1)
        return Math.min(classNamesMaxLines, Math.max(classNamesMinLines, count))
    }

    property KKeyboardRoom keyboard: KKeyboardRoom {
        host: editor.parent
        flick: bodyFlick
        bars: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
        onInsetsChanged: if (editor.useTurnedLayout) editor.layoutTurned()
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


    modal: true
    dim: true
    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    width: useTurnedLayout ? (parent ? parent.width : 390)
                           : (parent ? parent.width * widthShare : implicitWidth)
    height: useTurnedLayout ? (parent ? parent.height : 844)
                            : (parent ? Math.max(0, parent.height - topMargin - bottomMargin)
                                        * heightShare
                                      : implicitHeight)
    x: useTurnedLayout ? 0 : (parent ? Math.round((parent.width - width) / 2) : 0)
    y: useTurnedLayout ? 0 : (parent ? Math.round((parent.height - height) / 2) : 0)
    title: useTurnedLayout ? ""
                           : (info.name ? qsTr("Edit %1").arg(info.name) : qsTr("Edit model"))
    closePolicy: Popup.CloseOnEscape

    // The fills of the title and the buttons would cover the dialog's edge; some styles read
    // their size, so they are hidden and stay
    Binding {
        target: editor.header ? editor.header.background : null
        property: "visible"
        value: false
        when: target !== null
    }
    Binding {
        target: editor.footer ? editor.footer.background : null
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
        implicitWidth: packEditBody.implicitWidth
        implicitHeight: useTurnedLayout ? 0 : packEditBody.implicitHeight
        id: editorHost
        width: editor.availableWidth
        height: editor.availableHeight

        MouseArea {
            anchors.fill: parent
            visible: useTurnedLayout
            onClicked: {
                if (editor.saveClassNamesIfNeeded())
                    editor.close()
            }
        }

        Item {
            id: visualBox
            objectName: "packEditVisualBox"
            anchors.fill: useTurnedLayout ? undefined : parent
            x: useTurnedLayout ? editor.laidBoxX : 0
            y: useTurnedLayout ? editor.laidBoxY : 0
            width: useTurnedLayout ? editor.laidBoxW : parent.width
            height: useTurnedLayout ? editor.laidBoxH : parent.height

            MouseArea {
                anchors.fill: parent
                onClicked: { }
            }

            Item {
                id: rotatedPanel
                objectName: "packEditRotatedPanel"
                anchors.centerIn: parent
                width: useTurnedLayout ? editor.laidPanelW : parent.width
                height: useTurnedLayout ? editor.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? editor.laidPanelRotation : 0
                clip: true

                Rectangle {
                    anchors.fill: parent
                    visible: useTurnedLayout
                    radius: Theme.radiusCard
                    color: Theme.surface
                    border.color: Theme.edge
                }

                ColumnLayout {
                    id: packEditBody
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space3
                    anchors.rightMargin: Theme.space3
                    anchors.topMargin: useTurnedLayout ? Theme.space3 : 0
                    anchors.bottomMargin: useTurnedLayout ? Theme.space3 : 0
                    spacing: Theme.space2

                    Label {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        text: editor.info.name ? qsTr("Edit %1").arg(editor.info.name)
                                               : qsTr("Edit model")
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.ExtraBold
                        color: Theme.ink
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0

                    Flickable {
                        id: bodyFlick
                        objectName: "packEditBodyFlick"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        // A Flickable has no implicit height of its own
                        Layout.preferredHeight: body.implicitHeight
                        clip: true
                        contentWidth: width
                        contentHeight: body.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        // Scroll indicator lives in the sibling strip to the right of the chips.

                        ColumnLayout {
                            id: body
                            width: bodyFlick.width
                            spacing: 8

                            ColumnLayout {
                                visible: editor.isCloud
                                Layout.fillWidth: true
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    font.bold: true
                                    text: qsTr("Cloud recognition")
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere // a long host has no spaces
                                    textFormat: Text.PlainText
                                    text: editor.info.cloud
                                          ? qsTr("This model recognises on a server: photos are sent to %1.").arg(editor.info.cloud.host)
                                          : ""
                                }
                                WrappedCheckBox {
                                    id: allowCloud
                                    objectName: "packEditAllowCloud"
                                    Layout.fillWidth: true
                                    text: editor.info.cloud
                                          ? qsTr("Send photos to %1 for recognition").arg(editor.info.cloud.host)
                                          : ""
                                    onToggled: packManager.allowCloud(editor.packId, checked)
                                }
                                Label { text: qsTr("API key") }
                                RowLayout {
                                    Layout.fillWidth: true
                                    KLineField {
                                        id: apiKeyField
                                        placeholderTextColor: Theme.ink2
                                        objectName: "packEditApiKeyField"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: Theme.tapTarget
                                        echoMode: TextInput.Password
                                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                                        placeholderText: qsTr("Paste the service's API key")
                                    }
                                    Button {
                                        objectName: "packEditSaveApiKey"
                                        text: qsTr("Save")
                                        onClicked: {
                                            packManager.setApiKey(editor.packId, apiKeyField.text)
                                            editor.message = qsTr("API key saved")
                                        }
                                    }
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                                text: editor.message
                            }

                            // The classes as labels: a tap opens the class's properties (alias, description, link)
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.bold: true
                                text: qsTr("Classes")
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: editor.classes.length > 0
                                      ? qsTr("Tap a class to give it your own name.")
                                      : qsTr("The classes appear here after the server has named them on a photo.")
                            }
                            Flow {
                                id: classChipFlow
                                objectName: "packEditClassFlow"
                                Layout.fillWidth: true
                                spacing: 6
                                Repeater {
                                    model: editor.classes
                                    delegate: Rectangle {
                                        required property var modelData
                                        objectName: "packEditClassChip"
                                        radius: 5
                                        // A renamed class is filled with the primary colour, the others are tonal
                                        color: modelData.alias !== "" ? Theme.primary : Theme.surface2
                                        border.width: modelData.alias !== "" ? 0 : 1
                                        border.color: Theme.outline
                                        height: chipText.implicitHeight + 14
                                        width: chipText.implicitWidth + 20
                                        Text {
                                            id: chipText
                                            anchors.centerIn: parent
                                            color: modelData.alias !== "" ? Theme.inkOnPrimary : Theme.ink
                                            textFormat: Text.PlainText // class names from the pack or the server
                                            text: modelData.alias !== "" && modelData.original !== ""
                                                  ? modelData.alias + " (" + modelData.original + ")"
                                                  : modelData.display
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: classProps.openFor(editor.packId, modelData)
                                        }
                                    }
                                }
                            }

                            Button {
                                objectName: "packEditForgetClasses"
                                visible: editor.isCloud && editor.classes.length > 0
                                Layout.fillWidth: true
                                text: qsTr("Forget the classes the server named")
                                onClicked: {
                                    packManager.forgetServerClasses(editor.packId)
                                    editor.message = qsTr("Done. Your own names stay; the list fills again from new photos.")
                                }
                            }
                            Label {
                                visible: editor.isCloud && editor.classes.length > 0
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.pixelSize: Theme.fontCaption
                                text: qsTr("Use it when the model behind the server was replaced and its classes have other numbers.")
                            }

                            // The same labels as text, for pasting a whole list; grows downward up to
                            // classNamesMaxLines, then scrolls inside
                            WrappedCheckBox {
                                id: asText
                                objectName: "packEditAsText"
                                Layout.fillWidth: true
                                text: qsTr("Edit all as text")
                            }
                            Label {
                                visible: asText.checked
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: qsTr("One per line: the class number, =, your name. For example 16 = helmet. Leave empty to clear.")
                            }
                            KLineField {
                                id: classNamesHeightRef
                                placeholderTextColor: Theme.ink2
                                visible: false
                                Layout.preferredHeight: 0
                            }
                            ScrollView {
                                id: classNamesScroll
                                visible: asText.checked
                                Layout.fillWidth: true
                                Layout.preferredHeight: classNamesHeightRef.implicitHeight
                                                         * editor.classNamesVisibleLines(classNamesField.text)
                                clip: true
                                KTextBox {
                                    id: classNamesField
                                    wrapMode: TextEdit.Wrap
                                    selectByMouse: true
                                    persistentSelection: true
                                    inputMethodHints: Qt.ImhNoPredictiveText
                                    // no placeholderText: Material floats it over the first lines as a second, overlapping label
                                }
                            }
                            Button {
                                visible: asText.checked
                                text: qsTr("Save class names")
                                onClicked: {
                                    if (editor.saveClassNamesIfNeeded())
                                        editor.message = qsTr("Class names saved")
                                }
                            }
                        }
                    }

                    KScrollBar {
                        id: classScrollBar
                        moving: bodyFlick.moving
                        objectName: "packEditScrollBar"
                        Layout.fillHeight: true
                        Layout.preferredWidth: editor.scrollBarReserve
                        orientation: Qt.Vertical
                        policy: bodyFlick.contentHeight > bodyFlick.height
                                ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                        size: bodyFlick.visibleArea.heightRatio
                        position: bodyFlick.visibleArea.yPosition
                        onPositionChanged: {
                            if (!pressed)
                                return
                            bodyFlick.contentY = position * bodyFlick.contentHeight
                        }
                    }
                    }

                    DialogButtonBox {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        Button {
                            objectName: "packEditClose"
                            text: qsTr("Close")
                            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                            onClicked: {
                                if (editor.saveClassNamesIfNeeded())
                                    editor.close()
                            }
                        }
                    }
                }
            }
        }
    }

    ClassPropertiesDialog {
        id: classProps
        parent: Overlay.overlay
    }

    Connections {
        target: packManager
        function onClassNamesChanged(id) {
            if (id === editor.packId)
                editor.refreshClasses()
        }
    }

    footer: DialogButtonBox {
        visible: !editor.useTurnedLayout
        height: visible ? Math.max(implicitHeight, Theme.tapTarget) : 0
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "packEditClose"
            text: qsTr("Close")
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            onClicked: {
                if (editor.saveClassNamesIfNeeded())
                    editor.close()
            }
        }
    }
}
