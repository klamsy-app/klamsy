import "../.."
import ".."
import QtQuick
import QtMultimedia

// Flash mode for the capture camera. Cycles off → auto → on → torch through the modes the
// device supports; auto and on also need SettingsManager.useFlash.
// Visual chrome lives on the camera quick-settings strip; this item holds state only
// unless showButton is true.
Item {
    id: flashControl

    property Camera cameraDevice
    property bool showButton: false
    readonly property bool flashOnSupported: cameraDevice && cameraDevice.active
                                             && SettingsManager.useFlash
                                             && cameraDevice.isFlashModeSupported(Camera.FlashOn)
    readonly property bool flashAutoSupported: cameraDevice && cameraDevice.active
                                               && SettingsManager.useFlash
                                               && cameraDevice.isFlashModeSupported(Camera.FlashAuto)
    readonly property bool torchSupported: cameraDevice && cameraDevice.active
                                           && cameraDevice.isTorchModeSupported(Camera.TorchOn)
    // True when at least one mode besides off exists
    readonly property bool flashSupported: flashOnSupported || flashAutoSupported || torchSupported
    // off | auto | on | torch
    property string mode: "off"

    implicitWidth: showButton ? Theme.tapTarget : 0
    implicitHeight: showButton ? Theme.tapTarget : 0
    visible: showButton && flashSupported
    width: implicitWidth
    height: implicitHeight

    readonly property url iconSource: {
        if (mode === "auto")
            return "qrc:/icons/material/flash_auto.svg"
        if (mode === "on")
            return "qrc:/icons/material/flash_on.svg"
        if (mode === "torch")
            return "qrc:/icons/material/flashlight_on.svg"
        return "qrc:/icons/material/flash_off.svg"
    }
    readonly property bool activeMode: mode !== "off"

    function apply() {
        if (!cameraDevice)
            return
        if (mode === "on" && flashOnSupported)
            cameraDevice.flashMode = Camera.FlashOn
        else if (mode === "auto" && flashAutoSupported)
            cameraDevice.flashMode = Camera.FlashAuto
        else
            cameraDevice.flashMode = Camera.FlashOff
        if (mode === "torch" && torchSupported)
            cameraDevice.torchMode = Camera.TorchOn
        else if (cameraDevice.isTorchModeSupported(Camera.TorchOff))
            cameraDevice.torchMode = Camera.TorchOff
    }

    function next() {
        if (mode === "off") {
            if (flashAutoSupported)
                mode = "auto"
            else if (flashOnSupported)
                mode = "on"
            else if (torchSupported)
                mode = "torch"
            else
                mode = "off"
        } else if (mode === "auto") {
            mode = flashOnSupported ? "on" : (torchSupported ? "torch" : "off")
        } else if (mode === "on") {
            mode = torchSupported ? "torch" : "off"
        } else {
            mode = "off"
        }
        apply()
    }

    KButton {
        id: button
        objectName: "cameraFlashButton"
        anchors.fill: parent
        visible: flashControl.showButton
        variant: "icon"
        overPhoto: true
        iconSource: flashControl.iconSource
        Accessible.name: flashControl.mode === "auto" ? qsTr("Flash: auto")
                       : flashControl.mode === "on" ? qsTr("Flash: on")
                       : flashControl.mode === "torch" ? qsTr("Torch: on")
                       : qsTr("Flash: off")
        onClicked: flashControl.next()

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.bracket
            visible: flashControl.activeMode
        }
    }
}
