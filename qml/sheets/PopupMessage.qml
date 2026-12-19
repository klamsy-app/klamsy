import "../.."
import ".."
import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Controls
import "../components/RotatedAnchor.js" as RotatedAnchor

Popup {
    topMargin: useTurnedLayout ? 0 : systemBarsInsets.top
    bottomMargin: useTurnedLayout ? 0 : systemBarsInsets.bottom
    leftMargin: useTurnedLayout ? 0 : systemBarsInsets.left
    rightMargin: useTurnedLayout ? 0 : systemBarsInsets.right
    property alias popupDialogText: popupMessage.text
    property alias popupDialogTitle: popupTitle.text

    id: errorPopup
    objectName: "popupMessage"
    modal: true
    focus: true
    dim: true
    padding: 0

    property int openRotation: 0
    property real laidBoxX: 0
    property real laidBoxY: 0
    property real laidBoxW: 200
    property real laidBoxH: 200
    property real laidPanelW: 200
    property real laidPanelH: 200
    property real laidRotation: 0
    readonly property bool useTurnedLayout: openRotation !== 0
    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    x: useTurnedLayout ? 0 : (parent.width - width) / 2
    y: useTurnedLayout ? 0 : (parent.height - height) / 2
    // The panel is as tall as its text and button, up to the screen; a long message
    // scrolls instead of growing past the edges.
    readonly property int panelMaxWidth: 360
    readonly property int contentMargin: Theme.space4
    readonly property real chromeHeight: 2 * contentMargin + popupTitle.implicitHeight
                                         + 2 * Theme.space3 + okButton.implicitHeight
    readonly property real naturalPanelHeight: chromeHeight + popupMessage.implicitHeight

    width: useTurnedLayout ? (parent ? parent.width : 390)
                           : Math.min(parent.width - 2 * Theme.space4, panelMaxWidth)
    height: useTurnedLayout ? (parent ? parent.height : 844)
                            : Math.min(naturalPanelHeight,
                                       parent.height - topMargin - bottomMargin - 2 * Theme.space4)

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    function visualRect() {
        if (!useTurnedLayout)
            return Qt.rect(x, y, width, height)
        return Qt.rect(laidBoxX, laidBoxY, laidBoxW, laidBoxH)
    }

    function layoutTurned() {
        if (!parent || openRotation === 0) {
            laidRotation = 0
            return
        }
        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const panelW = Math.min(parent.width / 1.5, panelMaxWidth)
        // Reflow the text at the panel width first, so the height fits the message.
        laidPanelW = panelW
        const panelH = naturalPanelHeight
        const placed = RotatedAnchor.layout(parent.width, parent.height, openRotation,
                                            panelW, panelH, insets, Theme.space2, "centre", null)
        laidBoxX = placed.box.x
        laidBoxY = placed.box.y
        laidBoxW = placed.box.width
        laidBoxH = placed.box.height
        laidPanelW = placed.panel.width
        laidPanelH = placed.panel.height
        laidRotation = placed.rotation
    }

    onLiveDeviceRotationChanged: {
        if (!opened)
            return
        if (liveDeviceRotation !== openRotation)
            close()
    }

    onAboutToShow: {
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onClosed: {
        openRotation = 0
        laidRotation = 0
    }

    background: Item { }

    contentItem: Item {
        width: errorPopup.width
        height: errorPopup.height

        MouseArea {
            anchors.fill: parent
            visible: useTurnedLayout
            onClicked: errorPopup.close()
        }

        Item {
            anchors.fill: useTurnedLayout ? undefined : parent
            x: useTurnedLayout ? errorPopup.laidBoxX : 0
            y: useTurnedLayout ? errorPopup.laidBoxY : 0
            width: useTurnedLayout ? errorPopup.laidBoxW : parent.width
            height: useTurnedLayout ? errorPopup.laidBoxH : parent.height

            Item {
                anchors.centerIn: parent
                width: useTurnedLayout ? errorPopup.laidPanelW : parent.width
                height: useTurnedLayout ? errorPopup.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? errorPopup.laidRotation : 0

                Rectangle {
                    objectName: "popupMessagePanel"
                    anchors.fill: parent
                    color: Theme.surface
                }
                Text {
                    id: popupTitle
                    objectName: "popupMessageTitle"
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: errorPopup.contentMargin
                    text: qsTr("Login Error")
                    color: Theme.ink
                    font.bold: true
                    font.pixelSize: Theme.fontTitle
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                }
                Flickable {
                    id: messageFlick
                    objectName: "popupMessageScroll"
                    anchors.top: popupTitle.bottom
                    anchors.topMargin: Theme.space3
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: errorPopup.contentMargin
                    anchors.rightMargin: errorPopup.contentMargin
                    anchors.bottom: okButton.top
                    anchors.bottomMargin: Theme.space3
                    clip: true
                    contentWidth: width
                    contentHeight: popupMessage.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentHeight > height
                    ScrollIndicator.vertical: ScrollIndicator { }

                    Text {
                        id: popupMessage
                        objectName: "popupMessageText"
                        width: messageFlick.width
                        text: qsTr("Unexpected Error")
                        color: Theme.ink
                        // A file name or path has no spaces; break it anywhere rather than
                        // letting it run past the panel.
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
                KButton {
                    id: okButton
                    objectName: "popupMessageOk"
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottomMargin: errorPopup.contentMargin
                    text: qsTr("OK")
                    variant: "primary"
                    onClicked: errorPopup.close()
                }
            }
        }
    }
}
