import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components/RotatedAnchor.js" as RotatedAnchor

// The properties of one class of an installed pack: the name people see instead of the server's
// (the alias), and optionally a description and a link the box's info button opens. More settings
// of a class can join here later. Turned over a portrait-locked screen: upright centred panel.
Dialog {
    id: props
    objectName: "classPropertiesDialog"
    topMargin: useTurnedLayout ? 0 : systemBarsInsets.top
    bottomMargin: useTurnedLayout ? 0 : keyboard.insets.bottom
    leftMargin: useTurnedLayout ? 0 : systemBarsInsets.left
    rightMargin: useTurnedLayout ? 0 : systemBarsInsets.right
    padding: 0
    dim: true

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    property string packId
    property int classId: -1
    property string original // the name the server gave; may be empty
    property string message
    readonly property int turnedPreferredWidth: 720
    readonly property real widthShare: 0.94
    readonly property real heightShare: 0.9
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

    function openFor(pack, cls) {
        packId = pack
        classId = cls.classId
        original = cls.original
        aliasField.text = cls.alias
        descriptionField.text = cls.description
        urlField.text = cls.infoUrl
        message = ""
        open()
    }

    function save(alias, description, url) {
        const error = packManager.setClassProperties(packId, classId, alias, description, url)
        if (error) {
            message = error
            return
        }
        close()
    }

    property KKeyboardRoom keyboard: KKeyboardRoom {
        host: props.parent
        flick: flick
        bars: typeof systemBarsInsets !== "undefined" ? systemBarsInsets : null
        onInsetsChanged: if (props.useTurnedLayout) props.layoutTurned()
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


    modal: true
    readonly property real portraitWidth: parent
            ? Math.min(parent.width * widthShare, 420) : 420
    readonly property real portraitHeight: {
        if (!parent)
            return Theme.tapTarget * 8
        const avail = Math.max(0, parent.height - topMargin - bottomMargin)
        const bodyH = propsBody.implicitHeight
                      + (propsFooter.visible ? propsFooter.implicitHeight : 0)
                      + Theme.space4
        const floor = parent.width > parent.height ? parent.height * 0.7 : Theme.tapTarget * 6
        return Math.min(Math.max(bodyH, floor), avail * heightShare)
    }
    width: useTurnedLayout ? (parent ? parent.width : 390) : portraitWidth
    height: useTurnedLayout ? (parent ? parent.height : 844) : portraitHeight
    x: useTurnedLayout ? 0 : (parent ? Math.round((parent.width - width) / 2) : 0)
    y: useTurnedLayout ? 0 : (parent ? Math.round((parent.height - height) / 2) : 0)
    title: useTurnedLayout ? ""
                           : (original ? qsTr("Class %1").arg(original) : qsTr("Class %1").arg(classId))
    closePolicy: Popup.CloseOnEscape

    // The fills of the title and the buttons would cover the dialog's edge; some styles read
    // their size, so they are hidden and stay
    Binding {
        target: props.header ? props.header.background : null
        property: "visible"
        value: false
        when: target !== null
    }
    Binding {
        target: props.footer ? props.footer.background : null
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

    // Scrolls when the window is low (a landscape phone), so Save stays in the footer
    contentItem: Item {
        // The dialog sizes itself from the form, not from this wrapper
        implicitWidth: propsBody.implicitWidth
        implicitHeight: useTurnedLayout ? 0 : propsBody.implicitHeight
        width: props.availableWidth
        height: props.availableHeight

        MouseArea {
            anchors.fill: parent
            visible: useTurnedLayout
            onClicked: props.close()
        }

        Item {
            objectName: "classPropsVisualBox"
            anchors.fill: useTurnedLayout ? undefined : parent
            x: useTurnedLayout ? props.laidBoxX : 0
            y: useTurnedLayout ? props.laidBoxY : 0
            width: useTurnedLayout ? props.laidBoxW : parent.width
            height: useTurnedLayout ? props.laidBoxH : parent.height

            MouseArea {
                anchors.fill: parent
                onClicked: { }
            }

            Item {
                objectName: "classPropsRotatedPanel"
                anchors.centerIn: parent
                width: useTurnedLayout ? props.laidPanelW : parent.width
                height: useTurnedLayout ? props.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? props.laidPanelRotation : 0
                clip: true

                Rectangle {
                    anchors.fill: parent
                    visible: useTurnedLayout
                    radius: Theme.radiusCard
                    color: Theme.surface
                    border.color: Theme.edge
                }

                ColumnLayout {
                    id: propsBody
                    anchors.fill: parent
                    anchors.leftMargin: Theme.space3
                    anchors.rightMargin: Theme.space3
                    anchors.topMargin: useTurnedLayout ? Theme.space3 : 0
                    anchors.bottomMargin: useTurnedLayout ? Theme.space3 : 0
                    spacing: Theme.space2

                    Label {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        text: props.original ? qsTr("Class %1").arg(props.original)
                                             : qsTr("Class %1").arg(props.classId)
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.ExtraBold
                        color: Theme.ink
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: useTurnedLayout ? 0 : form.implicitHeight
                        spacing: 0

                    Flickable {
                        id: flick
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: useTurnedLayout ? 0 : form.implicitHeight
                        implicitHeight: form.implicitHeight
                        clip: true
                        contentWidth: width
                        contentHeight: form.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds

                        ColumnLayout {
                            id: form
                            width: flick.width
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                                visible: props.original !== ""
                                text: qsTr("Name from the server: %1").arg(props.original)
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Your name for it (alias)")
                                font.bold: true
                            }
                            KLineField {
                                id: aliasField
                                placeholderTextColor: Theme.ink2
                                objectName: "classPropsAliasField"
                                Layout.fillWidth: true
                                // Material + software/offscreen can report implicitHeight 0;
                                // keep a tap-target row so the form lays out and paints.
                                Layout.preferredHeight: Theme.tapTarget
                                placeholderText: props.original
                                inputMethodHints: Qt.ImhNoPredictiveText
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Description")
                                font.bold: true
                            }
                            KLineField {
                                id: descriptionField
                                placeholderTextColor: Theme.ink2
                                objectName: "classPropsDescriptionField"
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.tapTarget
                                inputMethodHints: Qt.ImhNoPredictiveText
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Link the info button opens")
                                font.bold: true
                            }
                            KLineField {
                                id: urlField
                                placeholderTextColor: Theme.ink2
                                objectName: "classPropsUrlField"
                                Layout.fillWidth: true
                                Layout.preferredHeight: Theme.tapTarget
                                placeholderText: "https://"
                                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                                visible: props.message !== ""
                                text: props.message
                            }
                            // Beside the content, not in the footer: four buttons do not fit a phone's width there
                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "classPropsRemove"
                                    flat: true
                                    text: qsTr("Remove")
                                    onClicked: {
                                        packManager.forgetClass(props.packId, props.classId)
                                        props.close()
                                    }
                                }
                                Button {
                                    objectName: "classPropsReset"
                                    flat: true
                                    text: qsTr("Reset")
                                    onClicked: props.save("", "", "")
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }

                    KScrollBar {
                        id: propsScrollBar
                        moving: flick.moving
                        objectName: "classPropsScrollBar"
                        Layout.fillHeight: true
                        Layout.preferredWidth: props.scrollBarReserve
                        orientation: Qt.Vertical
                        policy: flick.contentHeight > flick.height
                                ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                        size: flick.visibleArea.heightRatio
                        position: flick.visibleArea.yPosition
                        onPositionChanged: {
                            if (!pressed)
                                return
                            flick.contentY = position * flick.contentHeight
                        }
                    }
                    }

                    DialogButtonBox {
                        visible: useTurnedLayout
                        Layout.fillWidth: true
                        Button {
                            objectName: "classPropsCancel"
                            text: qsTr("Cancel")
                            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                            onClicked: props.close()
                        }
                        Button {
                            objectName: "classPropsSave"
                            text: qsTr("Save")
                            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                            onClicked: props.save(aliasField.text, descriptionField.text, urlField.text)
                        }
                    }
                }
            }
        }
    }

    footer: DialogButtonBox {
        id: propsFooter
        visible: !props.useTurnedLayout
        height: visible ? Math.max(implicitHeight, Theme.tapTarget) : 0
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "classPropsCancel"
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: props.close()
        }
        Button {
            implicitHeight: Theme.tapTarget
            objectName: "classPropsSave"
            text: qsTr("Save")
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            onClicked: props.save(aliasField.text, descriptionField.text, urlField.text)
        }
    }
}
