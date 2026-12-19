import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Actions ⋮ menu: root, Service submenu, or Sync submenu.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "root"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property int insetTop: 24
    // Prefer the custom panel (always laid out). Upright Qt Menu can open with
    // height 0 under the software/offscreen backend; the rotated chrome works at 0 too.
    readonly property string targetObjectName: "actionsMenuRotatedPanel"

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Button {
        id: moreButton
        objectName: "anchorMoreButton"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: Theme.space2
        anchors.topMargin: frame.insetTop
        width: 48
        height: 48
        text: "⋮"
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
    }

    PackEditDialog {
        id: packEditDialog
        parent: frame
    }

    SendSheet {
        id: sendSheet
        parent: frame
    }

    PopupMessage {
        id: popupMessage
        parent: frame
        popupDialogTitle: qsTr("Check internet")
        popupDialogText: qsTr("No connection. Check Wi‑Fi or mobile data, then try again.")
    }

    KSheet {
        id: clearAnnotationsSheet
        objectName: "clearAnnotationsSheet"
        parent: frame
        title: qsTr("Clear current annotations?")
        anchorMode: "corner"
        Text {
            Layout.fillWidth: true
            text: qsTr("Removes every box on this photo. The photo stays.")
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            font.family: Theme.fontFamily
            wrapMode: Text.WordWrap
        }
        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "clearAnnotationsCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: clearAnnotationsSheet.close()
            }
            KButton {
                objectName: "clearAnnotationsConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: qsTr("Clear")
                onClicked: clearAnnotationsSheet.close()
            }
        }
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
        context: "photo"
        openSettingsUi: false
        function confirmClearAnnotations() {
            clearAnnotationsSheet.openFrom(moreButton)
        }
        function openSendSheet() { sendSheet.openSheet() }
        function openSettings() { settingsDialog.open() }
        onClassesRequested: packEditDialog.openFor("robo")
    }

    // Service → Check internet opens the popup when the menu stub has no InternetChecker.
    Connections {
        target: actionsMenu
        function onClosed() {}
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            actionsMenu.panel = "root"
            actionsMenu.anchorButton = moreButton
            actionsMenu.rebuildModel()
            // Always use the upright-for-holder overlay panel so the grab has pixels.
            // openFrom's Qt Menu path can yield height 0 on the software backend.
            actionsMenu.openRotation = deviceOrientation ? deviceOrientation.rotation : 0
            if (actionsMenu.openRotation !== 0) {
                actionsMenu.openFrom(moreButton)
            } else {
                if (actionsMenu.opened)
                    actionsMenu.close()
                actionsMenu.visible = false
                actionsMenu.layoutRotatedOverlay(moreButton)
                actionsMenu.overlayOpen = true
            }
            Qt.callLater(function() {
                if (variant === "service")
                    actionsMenu.enterPanel("service")
                else if (variant === "sync")
                    actionsMenu.enterPanel("sync")
                Qt.callLater(function() {
                    if (!actionsMenu.overlayOpen && actionsMenu.openRotation === 0) {
                        actionsMenu.layoutRotatedOverlay(moreButton)
                        actionsMenu.overlayOpen = true
                    }
                    frame.ready = true
                })
            })
        }
    }
}
