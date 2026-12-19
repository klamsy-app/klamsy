import "../.."
import ".."
import QtQuick
import QtMultimedia

// Switch-camera icon button on photo chrome (Camera.dc.html): each tap moves the capture
// session between the first back and the first front camera. Hidden without both.
KButton {
    id: switchButton

    property Camera camera
    property string quality: "High"
    property string aspect: "4:3"
    // Test/offscreen: when set to a two-entry list, replaces MediaDevices discovery.
    property var choicesOverride: null
    signal switched()

    MediaDevices {
        id: mediaDevices
    }

    variant: "icon"
    overPhoto: true
    iconSource: "qrc:/icons/material/change_cam.svg"
    Accessible.name: qsTr("Switch camera")
    // Front and back only: phones list extra back lenses (wide, macro) as separate inputs
    readonly property var choices: {
        if (choicesOverride != null)
            return choicesOverride
        const inputs = mediaDevices.videoInputs
        let back = null
        let front = null
        for (let i = 0; i < inputs.length; i++) {
            if (!front && inputs[i].position === CameraDevice.FrontFace)
                front = inputs[i]
            else if (!back && inputs[i].position !== CameraDevice.FrontFace)
                back = inputs[i]
        }
        return back && front ? [back, front] : []
    }
    // Device: needs a live Camera and two inputs. Override alone is enough for goldens.
    visible: choices.length === 2 && (camera !== null || choicesOverride != null)

    onClicked: {
        if (!camera || choices.length !== 2)
            return
        const device = camera.cameraDevice.position === CameraDevice.FrontFace ? choices[0] : choices[1]
        camera.cameraDevice = device
        // CameraScreen re-selects still + preview formats for the active aspect and quality.
        switched()
    }
}
