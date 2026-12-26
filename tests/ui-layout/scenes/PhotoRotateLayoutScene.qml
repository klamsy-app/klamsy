import QtQuick
import QtQuick.Controls
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Photo annotate layout: icon row below thumbnails; window rotate restores geometry;
// device rotation hides title, turns icons in place, re-fits the photo, ActionsMenu header.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property var initial: null

    readonly property int chromeStrip: 64
    readonly property int viewStart: height > width ? 88 : 64
    readonly property bool landscape: width > height
    readonly property int iconRotateMs: 250
    readonly property int thumbH: 50
    readonly property int iconRow: 64
    readonly property int deviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return deviceOrientation.rotation
    }
    readonly property int iconRotation: -deviceRotation
    readonly property bool chromeRotated: !landscape && deviceRotation !== 0
    readonly property var photoFrameUpright: CameraFrame.frameRect(
                                                 "4:3", width, height, viewStart, landscape)
    readonly property real freeBottom: landscape ? height : (height - thumbH - iconRow)
    readonly property real freeHeight: Math.max(0, freeBottom - viewStart)
    readonly property var photoFrameTurned: {
        const freeW = width
        const freeH = freeHeight
        return {
            x: (freeW - freeH) / 2,
            y: viewStart + (freeH - freeW) / 2,
            width: freeH,
            height: freeW
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: photoTopChrome
        objectName: "photoTopChrome"
        x: 0
        y: 0
        width: frame.landscape ? frame.viewStart : frame.width
        height: frame.landscape ? frame.height : frame.viewStart
        Rectangle {
            anchors.fill: parent
            color: Theme.photoChrome
        }
        Text {
            id: foundTitle
            objectName: "photoFoundTitle"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 24
            text: qsTr("Found 3 things")
            color: Theme.photoInk
            font.pixelSize: Theme.fontBody
            font.weight: Font.ExtraBold
            opacity: frame.chromeRotated ? 0 : 1
            visible: !frame.landscape && opacity > 0.01
        }
        Text {
            id: packSub
            objectName: "photoPackButton"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: foundTitle.bottom
            text: qsTr("Everyday objects (COCO) · photo 5 of 5")
            color: Theme.photoInk2
            font.pixelSize: Theme.fontCaption
            opacity: frame.chromeRotated ? 0 : 1
            visible: !frame.landscape && opacity > 0.01
        }
        Item {
            id: moreBtn
            objectName: "photoMoreButton"
            anchors.right: parent.right
            anchors.rightMargin: Theme.space2
            anchors.top: parent.top
            anchors.topMargin: 20
            width: Theme.tapTarget
            height: Theme.tapTarget
            rotation: frame.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: frame.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
            Rectangle {
                anchors.fill: parent
                color: Theme.surface2
                radius: 4
            }
        }
    }

    Item {
        id: photoMedia
        objectName: "photoMainImage"
        readonly property var targetFrame: (frame.chromeRotated
                                            && (frame.deviceRotation === 90
                                                || frame.deviceRotation === 270))
                                           ? frame.photoFrameTurned
                                           : frame.photoFrameUpright
        x: targetFrame.x
        y: targetFrame.y
        width: targetFrame.width
        height: targetFrame.height
        rotation: frame.chromeRotated ? frame.iconRotation : 0
        Behavior on rotation {
            RotationAnimation {
                duration: frame.iconRotateMs
                direction: RotationAnimation.Shortest
            }
        }
        transformOrigin: Item.Center
        Rectangle {
            anchors.fill: parent
            color: Theme.surface2
        }
    }

    Item {
        id: annotateToolbar
        objectName: "annotateToolbar"
        readonly property int railWidth: 72
        x: frame.landscape ? frame.width - railWidth : 0
        y: frame.landscape ? 0 : frame.height - frame.iconRow
        width: frame.landscape ? railWidth : frame.width
        height: frame.landscape ? frame.height : frame.iconRow

        Repeater {
            model: ["photoCameraButton", "photoOpenButton",
                    "photoInfoButton", "photoActionsButton"]
            Item {
                required property string modelData
                required property int index
                objectName: modelData
                x: frame.landscape ? 4 : (20 + index * 90)
                y: frame.landscape ? (20 + index * 70) : 8
                width: 64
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
                    color: Theme.surface2
                    radius: 4
                }
            }
        }
    }

    Item {
        id: photoBottomStack
        objectName: "photoThumbnailRail"
        readonly property int thumbStripWidth: 50
        x: frame.landscape
           ? Math.max(0, frame.width - annotateToolbar.railWidth - thumbStripWidth)
           : 0
        y: frame.landscape ? 0 : frame.height - frame.thumbH - frame.iconRow
        width: frame.landscape ? thumbStripWidth : frame.width
        height: frame.landscape ? frame.height : frame.thumbH

        Rectangle {
            id: thumbSample
            objectName: "photoThumbSample"
            width: 50
            height: 50
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.surface2
            rotation: frame.iconRotation
            Behavior on rotation {
                RotationAnimation {
                    duration: frame.iconRotateMs
                    direction: RotationAnimation.Shortest
                }
            }
        }
    }

    ActionsMenu {
        id: actionsMenu
        showPhotoHeader: frame.chromeRotated
        photoHeaderTitle: qsTr("Found 3 things")
        photoHeaderSubtitle: qsTr("Everyday objects (COCO) · photo 5 of 5")
    }

    function snap() {
        return {
            chromeX: photoTopChrome.x,
            chromeY: photoTopChrome.y,
            chromeW: photoTopChrome.width,
            chromeH: photoTopChrome.height,
            photoX: photoMedia.x,
            photoY: photoMedia.y,
            photoW: photoMedia.width,
            photoH: photoMedia.height,
            thumbX: photoBottomStack.x,
            thumbY: photoBottomStack.y,
            thumbW: photoBottomStack.width,
            thumbH: photoBottomStack.height,
            iconX: annotateToolbar.x,
            iconY: annotateToolbar.y,
            iconW: annotateToolbar.width,
            iconH: annotateToolbar.height
        }
    }

    function nearly(a, b) { return Math.abs(a - b) <= 1 }

    function compare(label, a, b, out) {
        const keys = Object.keys(a)
        for (let i = 0; i < keys.length; ++i) {
            const k = keys[i]
            if (!nearly(a[k], b[k]))
                out.push(label + " " + k + " " + Math.round(b[k]) + " != initial "
                         + Math.round(a[k]))
        }
    }

    function normRot(v) {
        let r = ((v % 360) + 360) % 360
        if (r > 180)
            r -= 360
        return r
    }

    function findMenu(name) {
        for (let i = 0; i < actionsMenu.count; ++i) {
            const it = actionsMenu.itemAt(i)
            if (it && it.objectName === name)
                return it
        }
        return null
    }

    function problems() {
        if (!ready)
            return ["PhotoRotateLayout checks not finished"]
        return collectedProblems
    }

    Timer {
        id: step
        interval: 80
        property int phase: 0
        property var out: []
        property var iconPositions: ({})
        running: true
        repeat: true
        onTriggered: {
            if (phase === 0) {
                initial = frame.snap()
                if (!nearly(initial.chromeH, frame.viewStart)
                        || !nearly(initial.photoY, frame.viewStart))
                    out.push("initial portrait chrome/photo not at viewStart")
                // Icon row visible below the thumbnail strip (not overlapped).
                if (!(initial.iconY >= initial.thumbY + initial.thumbH - 1))
                    out.push("icon row not below thumbnail strip: iconY "
                             + Math.round(initial.iconY) + " thumbBottom "
                             + Math.round(initial.thumbY + initial.thumbH))
                if (initial.iconY + initial.iconH > frame.height + 1)
                    out.push("icon row extends past screen bottom")
                if (initial.iconY < initial.thumbY + initial.thumbH - 1
                        && initial.iconY + initial.iconH > initial.thumbY + 1)
                    out.push("icon row overlaps thumbnail strip")

                frame.width = 844
                frame.height = 390
                phase = 1
                return
            }
            if (phase === 1) {
                if (!(photoBottomStack.x + photoBottomStack.width <= annotateToolbar.x + 1))
                    out.push("landscape thumbs overlap icons")
                frame.width = 390
                frame.height = 844
                phase = 2
                return
            }
            if (phase === 2) {
                const again = frame.snap()
                compare("after window rotate", initial, again, out)
                iconPositions = {
                    more: { x: moreBtn.x, y: moreBtn.y },
                    cam: {
                        x: annotateToolbar.children[0] ? annotateToolbar.children[0].x : -1,
                        y: annotateToolbar.children[0] ? annotateToolbar.children[0].y : -1
                    },
                    thumb: { x: thumbSample.x, y: thumbSample.y }
                }
                if (foundTitle.opacity < 0.9)
                    out.push("title should be visible at rotation 0")
                if (actionsMenu.showPhotoHeader)
                    out.push("ActionsMenu header must be off at rotation 0")
                deviceOrientation.rotation = 90
                phase = 3
                interval = frame.iconRotateMs + 100
                return
            }
            if (phase === 3) {
                if (foundTitle.opacity > 0.1)
                    out.push("title should be hidden at rotation 90")
                if (packSub.opacity > 0.1)
                    out.push("pack subtitle should be hidden at rotation 90")
                if (!nearly(normRot(moreBtn.rotation), -90))
                    out.push("more button rotation " + Math.round(moreBtn.rotation)
                             + " expected -90")
                if (!nearly(moreBtn.x, iconPositions.more.x)
                        || !nearly(moreBtn.y, iconPositions.more.y))
                    out.push("more button moved on device rotation")
                if (annotateToolbar.children[0]
                        && (!nearly(annotateToolbar.children[0].x, iconPositions.cam.x)
                            || !nearly(annotateToolbar.children[0].y, iconPositions.cam.y)))
                    out.push("camera icon moved on device rotation")
                if (annotateToolbar.children[0]
                        && !nearly(normRot(annotateToolbar.children[0].rotation), -90))
                    out.push("camera icon rotation expected -90")
                if (!nearly(thumbSample.x, iconPositions.thumb.x)
                        || !nearly(thumbSample.y, iconPositions.thumb.y))
                    out.push("thumbnail moved on device rotation")
                if (!nearly(normRot(photoMedia.rotation), -90))
                    out.push("photo rotation " + Math.round(photoMedia.rotation)
                             + " expected -90")
                const freeH = frame.freeHeight
                if (!nearly(photoMedia.width, freeH) || !nearly(photoMedia.height, frame.width))
                    out.push("photo size " + Math.round(photoMedia.width) + "x"
                             + Math.round(photoMedia.height) + " expected "
                             + Math.round(freeH) + "x" + frame.width)
                // Visual centre of rotated photo stays inside the free band.
                const cy = photoMedia.y + photoMedia.height / 2
                if (cy < frame.viewStart - 2 || cy > frame.freeBottom + 2)
                    out.push("photo centre y " + Math.round(cy) + " outside free band")
                if (!actionsMenu.showPhotoHeader)
                    out.push("ActionsMenu header must be on at rotation 90")
                actionsMenu.open()
                phase = 4
                interval = 100
                return
            }
            if (phase === 4) {
                if (!findMenu("actionsMenuPhotoTitle"))
                    out.push("actionsMenuPhotoTitle missing when rotated")
                if (!findMenu("actionsMenuPhotoPack"))
                    out.push("actionsMenuPhotoPack missing when rotated")
                actionsMenu.dismiss()
                deviceOrientation.rotation = 0
                phase = 5
                interval = frame.iconRotateMs + 100
                return
            }
            if (phase === 5) {
                if (foundTitle.opacity < 0.9)
                    out.push("title should return at rotation 0")
                if (actionsMenu.showPhotoHeader)
                    out.push("ActionsMenu header must be off again at rotation 0")
                collectedProblems = out
                ready = true
                stop()
            }
        }
    }
}
