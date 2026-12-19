import QtQuick
import QtQuick.Controls
import "../../../qml"

// Camera chrome icons rotate in place with deviceOrientation; x/y stay put.
// Pack chip hides when turned (pack row moves into the ⋮ menu; see CameraPackChipScene).
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int iconRotateMs: 250

    readonly property int iconRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return -deviceOrientation.rotation
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome

        Item {
            id: lastPhoto
            objectName: "cameraLastPhotoTile"
            x: 32
            y: 700
            width: 52
            height: 52
            rotation: frame.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: frame.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 6
                color: Theme.surface2
                border.color: Theme.photoInk
                border.width: 2
            }
        }

        Item {
            id: switchCam
            objectName: "cameraSwitchButton"
            x: 306
            y: 700
            width: 48
            height: 48
            rotation: frame.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: frame.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Theme.surface2
            }
        }

        Item {
            id: fourDots
            objectName: "cameraQuickSettingsButton"
            x: 322
            y: 612
            width: 40
            height: 40
            rotation: frame.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: frame.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: Theme.photoChrome
                opacity: 0.55
            }
        }
    }

    function nearly(a, b, eps) {
        return Math.abs(a - b) <= (eps === undefined ? 1 : eps)
    }

    function checkRotations(expected, out) {
        const items = [lastPhoto, switchCam, fourDots]
        for (let i = 0; i < items.length; ++i) {
            const it = items[i]
            let r = ((it.rotation % 360) + 360) % 360
            if (r > 180)
                r -= 360
            let exp = ((expected % 360) + 360) % 360
            if (exp > 180)
                exp -= 360
            if (!nearly(r, exp, 1))
                out.push(it.objectName + " rotation " + Math.round(it.rotation)
                         + " expected " + expected)
        }
    }

    function checkPositions(snapshot, out) {
        const items = [lastPhoto, switchCam, fourDots]
        for (let i = 0; i < items.length; ++i) {
            const it = items[i]
            const s = snapshot[it.objectName]
            if (!nearly(it.x, s.x) || !nearly(it.y, s.y))
                out.push(it.objectName + " moved to " + Math.round(it.x) + ","
                         + Math.round(it.y) + " from " + s.x + "," + s.y)
        }
    }

    Timer {
        id: stepTimer
        interval: frame.iconRotateMs + 80
        repeat: false
        property int step: 0
        property var out: []
        property var positions: ({})

        onTriggered: {
            if (step === 0) {
                positions = {
                    "cameraLastPhotoTile": { x: lastPhoto.x, y: lastPhoto.y },
                    "cameraSwitchButton": { x: switchCam.x, y: switchCam.y },
                    "cameraQuickSettingsButton": { x: fourDots.x, y: fourDots.y }
                }
                checkRotations(0, out)
                deviceOrientation.rotation = 90
                step = 1
                restart()
                return
            }
            if (step === 1) {
                checkRotations(-90, out)
                checkPositions(positions, out)
                deviceOrientation.rotation = 0
                step = 2
                restart()
                return
            }
            checkRotations(0, out)
            checkPositions(positions, out)
            collectedProblems = out
            ready = true
        }
    }

    Component.onCompleted: stepTimer.start()

    function problems() {
        if (!ready)
            return ["DeviceIconRotation checks not finished"]
        return collectedProblems
    }
}
