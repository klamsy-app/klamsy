import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Camera / photo chrome with menu, sheets and dialogs wired for real window taps.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "camera"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property int insetTop: 24
    readonly property int insetBottom: 48
    readonly property int deviceRotation: deviceOrientation ? deviceOrientation.rotation : 0
    readonly property int iconRotation: -deviceRotation
    readonly property string packLabel: "Model robo"
    readonly property string targetObjectName: {
        if (variant === "sheet-open")
            return "photoMenuSheet"
        if (variant === "photo-menu" || variant.indexOf("menu") >= 0)
            return "actionsMenuRotatedPanel"
        return "cameraMoreButton"
    }

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Rectangle {
        id: packChip
        objectName: "cameraPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: frame.insetTop + Theme.space2
        height: 36
        width: 160
        radius: Theme.radiusControl
        color: Theme.surface2
        visible: frame.deviceRotation === 0
        Text {
            anchors.centerIn: parent
            text: frame.packLabel
            color: Theme.photoInk
            font.pixelSize: Theme.fontBody
            font.family: Theme.fontFamily
        }
        MouseArea {
            anchors.fill: parent
            onClicked: packPicker.openFrom(packChip)
        }
    }

    Button {
        id: moreButton
        objectName: "cameraMoreButton"
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: Theme.space2
        anchors.topMargin: frame.insetTop
        width: 48
        height: 48
        text: "⋮"
        rotation: frame.iconRotation
        onClicked: openMenu()
    }

    function openMenu() {
        const photo = variant.indexOf("photo") === 0 || variant === "sheet-open"
        actionsMenu.context = photo ? "photo" : "camera"
        actionsMenu.showPhotoHeader = frame.deviceRotation !== 0
        actionsMenu.photoHeaderSubtitle = frame.packLabel
        actionsMenu.anchorButton = moreButton
        actionsMenu.rebuildModel()
        actionsMenu.openRotation = frame.deviceRotation
        if (frame.deviceRotation !== 0) {
            actionsMenu.forceOpenFrom(moreButton)
        } else {
            if (actionsMenu.opened)
                actionsMenu.close()
            actionsMenu.visible = false
            actionsMenu.layoutRotatedOverlay(moreButton)
            actionsMenu.overlayOpen = true
        }
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
    }

    PackEditDialog {
        id: packEditDialog
        parent: frame
    }

    PhotoMenuSheet {
        id: photoMenu
        parent: frame
        paths: ["fixture-photo.png"]
        boxes: 2
        otherProjects: true
    }

    ActionsMenu {
        id: actionsMenu
        parent: frame
        openSettingsUi: false
        function openSendSheet() {}
        function openSettings() {
            settingsDialog.open()
        }
        onClassesRequested: packEditDialog.openFor("robo")
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            if (variant === "photo-menu" || variant === "menu") {
                openMenu()
                waitMenu.start()
                return
            }
            if (variant === "sheet-open") {
                photoMenu.openFrom(moreButton)
                waitSheet.start()
                return
            }
            frame.ready = true
        }
    }

    Timer {
        id: waitMenu
        interval: 80
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            if (actionsMenu.overlayOpen || actionsMenu.opened || ticks > 15) {
                stop()
                frame.ready = true
            }
        }
    }

    Timer {
        id: waitSheet
        interval: 80
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            const row = findNamed(photoMenu.contentItem, "photoMenuRemove")
            if ((row && row.visible && row.height > 0) || ticks > 20) {
                stop()
                frame.ready = true
            }
        }
    }

    function findNamed(item, name) {
        if (!item || !name)
            return null
        if (item.objectName === name)
            return item
        if (item.contentItem) {
            const c = findNamed(item.contentItem, name)
            if (c)
                return c
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        return null
    }
}
