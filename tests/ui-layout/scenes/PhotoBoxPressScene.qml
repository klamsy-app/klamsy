import QtQuick
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame
import "../../../qml/photo/lasso.js" as Lasso

// Portrait (rotation 0): press at 10% / 25% / 50% of the painted photo height places a new-box
// corner under the finger within 2 px, for landscape and portrait source sizes. Also checks that
// turned-hidden chrome / hint / notice items do not accept input over the photo.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int chromeStrip: 64
    readonly property int viewStart: 88
    readonly property int deviceRotation: 0
    readonly property bool photoLandscape: width > height
    readonly property bool photoChromeRotated: !photoLandscape && deviceRotation !== 0

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Item {
        id: photoTopChrome
        objectName: "photoTopChrome"
        x: 0
        y: 0
        width: parent.width
        height: frame.viewStart
        Rectangle {
            anchors.fill: parent
            color: Theme.photoChrome
            opacity: 0.55
        }
        Column {
            id: photoTitlePackColumn
            objectName: "photoTitlePackColumn"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 24
            spacing: 2
            opacity: frame.photoChromeRotated ? 0 : 1
            visible: opacity > 0.01
            enabled: visible
            Text {
                objectName: "photoFoundTitle"
                text: qsTr("Found 0 things")
                color: Theme.photoInk
                font.pixelSize: Theme.fontBody
                font.weight: Font.ExtraBold
            }
            Text {
                objectName: "photoPackButton"
                text: qsTr("Demo model")
                color: Theme.photoInk2
                font.pixelSize: Theme.fontCaption
            }
        }
    }

    Item {
        id: clipItem
        objectName: "photoMediaStage"
        anchors.fill: parent

        Rectangle {
            id: packNoticeBanner
            objectName: "packNoticeBanner"
            z: 21
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 120
            width: noticeLabel.implicitWidth + Theme.space4
            height: Theme.tapTarget / 2
            radius: height / 2
            color: Qt.alpha(Theme.photoChrome, 0.8)
            visible: !frame.photoChromeRotated
            enabled: visible
            Text {
                id: noticeLabel
                anchors.centerIn: parent
                text: qsTr("Demo model")
                color: Theme.photoInk2
                font.pixelSize: Theme.fontCaption
            }
        }

        Rectangle {
            id: drawHintPill
            objectName: "drawHintPill"
            z: 10
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            width: 180
            height: 28
            radius: 14
            color: Qt.alpha(Theme.photoChrome, 0.7)
            visible: !frame.photoChromeRotated
            enabled: visible
        }

        // Two source sizes: landscape 4624×3468 and portrait 3468×4624 (scaled down for the test).
        Repeater {
            id: photoCases
            model: [
                { w: 4624, h: 3468, name: "landscape-src" },
                { w: 3468, h: 4624, name: "portrait-src" }
            ]

            Item {
                id: caseRoot
                required property var modelData
                anchors.fill: parent
                visible: false

                readonly property var photoFrame: CameraFrame.frameRectForImage(
                    modelData.w, modelData.h, frame.width, frame.height,
                    frame.viewStart, frame.photoLandscape)

                Image {
                    id: mainImage
                    objectName: "photoMainImage-" + caseRoot.modelData.name
                    x: caseRoot.photoFrame.x
                    y: caseRoot.photoFrame.y
                    width: caseRoot.photoFrame.width
                    height: caseRoot.photoFrame.height
                    fillMode: Image.PreserveAspectFit
                    asynchronous: false
                    // 1×1 PNG; sourceSize supplies the case's natural pixel size for frame maths.
                    source: "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
                    sourceSize.width: caseRoot.modelData.w
                    sourceSize.height: caseRoot.modelData.h

                    property var lastPress: null

                    function pointOnPhoto(mx, my) {
                        const left = (width - paintedWidth) / 2
                        const top = (height - paintedHeight) / 2
                        return mx >= left && mx <= left + paintedWidth
                            && my >= top && my <= top + paintedHeight
                    }

                    function clampPress(mx, my) {
                        const rect = Lasso.paintedRect(width, height, paintedWidth, paintedHeight)
                        return Lasso.clampPoint(mx, my, rect)
                    }

                    MouseArea {
                        id: selectedArea
                        objectName: "photoSelectedArea-" + caseRoot.modelData.name
                        anchors.fill: parent
                        z: 50
                        onPressed: (mouse) => {
                            if (!mainImage.pointOnPhoto(mouse.x, mouse.y)) {
                                mouse.accepted = false
                                mainImage.lastPress = null
                                return
                            }
                            mainImage.lastPress = mainImage.clampPress(mouse.x, mouse.y)
                        }
                    }
                }

                function checkPresses(out) {
                    if (mainImage.status !== Image.Ready || mainImage.paintedWidth <= 0) {
                        out.push(caseRoot.modelData.name + " image not ready")
                        return
                    }
                    const left = (mainImage.width - mainImage.paintedWidth) / 2
                    const top = (mainImage.height - mainImage.paintedHeight) / 2
                    const fractions = [0.10, 0.25, 0.50]
                    for (let i = 0; i < fractions.length; ++i) {
                        const frac = fractions[i]
                        const localX = left + mainImage.paintedWidth * 0.5
                        const localY = top + mainImage.paintedHeight * frac
                        mainImage.lastPress = null
                        // Map photo-local → scene and back through the MouseArea path.
                        const scene = mainImage.mapToItem(frame, localX, localY)
                        const inArea = selectedArea.mapFromItem(frame, scene.x, scene.y)
                        if (!mainImage.pointOnPhoto(inArea.x, inArea.y)) {
                            out.push(caseRoot.modelData.name + " @" + Math.round(frac * 100)
                                     + "% rejected by pointOnPhoto at "
                                     + Math.round(inArea.x) + "," + Math.round(inArea.y)
                                     + " painted "
                                     + Math.round(mainImage.paintedWidth) + "x"
                                     + Math.round(mainImage.paintedHeight)
                                     + " in "
                                     + Math.round(mainImage.width) + "x"
                                     + Math.round(mainImage.height))
                            continue
                        }
                        const press = mainImage.clampPress(inArea.x, inArea.y)
                        if (Math.abs(press.x - localX) > 2 || Math.abs(press.y - localY) > 2) {
                            out.push(caseRoot.modelData.name + " @" + Math.round(frac * 100)
                                     + "% press " + Math.round(press.x) + "," + Math.round(press.y)
                                     + " expected " + Math.round(localX) + "," + Math.round(localY))
                        }
                    }
                }
            }
        }
    }

    function itemAcceptsInput(item) {
        if (!item || !item.visible || item.opacity <= 0 || item.enabled === false)
            return false
        return item.acceptedButtons !== undefined
               && item.acceptedButtons !== Qt.NoButton
    }

    function problems() {
        if (!ready)
            return ["PhotoBoxPress checks not finished"]
        return collectedProblems
    }

    Timer {
        id: waitReady
        interval: 40
        running: true
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            let allReady = photoCases.count > 0
            for (let i = 0; i < photoCases.count; ++i) {
                const caseItem = photoCases.itemAt(i)
                if (!caseItem) {
                    allReady = false
                    break
                }
                // Keep both cases laid out so each Image can become Ready.
                caseItem.visible = true
                caseItem.opacity = (i === 0) ? 1 : 0.01
                const img = caseItem.children.length > 0 ? caseItem.children[0] : null
                if (!img || img.status !== Image.Ready || img.paintedWidth <= 0)
                    allReady = false
            }
            if (allReady || ticks > 50) {
                stop()
                runChecks()
            }
        }
    }

    function runChecks() {
        const out = []
        // Turned-hidden items must not take input over the photo at rotation 0 they are shown;
        // at chromeRotated they must be disabled / invisible.
        if (frame.photoChromeRotated) {
            if (photoTitlePackColumn.visible)
                out.push("title/pack still visible when chromeRotated")
            if (packNoticeBanner.enabled)
                out.push("packNoticeBanner still enabled when chromeRotated")
            if (drawHintPill.enabled)
                out.push("drawHintPill still enabled when chromeRotated")
        } else {
            // Decorative notice / hint must not use a MouseArea that covers the photo.
            if (itemAcceptsInput(packNoticeBanner))
                out.push("packNoticeBanner accepts input over the photo")
            if (itemAcceptsInput(drawHintPill))
                out.push("drawHintPill accepts input over the photo")
            if (itemAcceptsInput(photoTitlePackColumn))
                out.push("photoTitlePackColumn accepts input")
        }

        for (let i = 0; i < photoCases.count; ++i) {
            const caseItem = photoCases.itemAt(i)
            if (!caseItem) {
                out.push("missing photo case " + i)
                continue
            }
            caseItem.opacity = 1
            caseItem.visible = true
            caseItem.checkPresses(out)
        }

        collectedProblems = out
        ready = true
    }
}
