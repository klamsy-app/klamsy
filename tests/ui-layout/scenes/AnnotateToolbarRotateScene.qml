import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Real Main.qml photo annotate chrome: AnnotateToolbar reparents between the portrait
// slot under the thumbnails and the landscape right rail. Window 390x844 → 844x390 →
// 390x844 must keep the toolbar visible, sized, and below the thumbnail strip in portrait.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property bool photoAnnotateActive: true
    readonly property bool annotateBarShown: true
    readonly property bool photoLandscape: width > height
    readonly property int iconRotateMs: 250
    property int iconRotation: 0

    // Stand-in for systemBarsInsets (desktop / offscreen has none).
    QtObject {
        id: systemBarsInsets
        property int left: 0
        property int top: 0
        property int right: 0
        property int bottom: 0
    }

    Item {
        id: clipItem
        objectName: "clipItem"
        anchors.fill: parent

        // Same structure as Main.qml: toolbar reparents; stack uses Binding + slot.
        AnnotateToolbar {
            id: annotateToolbar
            objectName: "annotateToolbar"
            z: 12
            readonly property bool isLandscape: frame.photoLandscape
                                                && frame.photoAnnotateActive
            readonly property int railWidth: 72
            visible: frame.annotateBarShown
            landscape: isLandscape
            iconRotation: frame.iconRotation
            iconRotateMs: frame.iconRotateMs
            parent: isLandscape ? clipItem : annotateToolbarSlot
            anchors.fill: parent
            anchors.leftMargin: isLandscape
                                ? Math.max(0, parent.width - railWidth
                                           - systemBarsInsets.right)
                                : 0
            anchors.rightMargin: isLandscape ? systemBarsInsets.right : 0
            Rectangle {
                visible: annotateToolbar.isLandscape
                z: -1
                anchors.fill: parent
                color: Theme.photoChrome
                opacity: 0.55
            }
        }

        Item {
            id: photoBottomStack
            objectName: "photoBottomStack"
            readonly property bool overPhoto: frame.photoAnnotateActive
            readonly property bool landscapeRail: overPhoto && frame.photoLandscape
            readonly property int thumbStripWidth: 50
            parent: clipItem
            z: 19
            implicitHeight: stackColumn.implicitHeight

            Binding on x {
                when: photoBottomStack.overPhoto
                value: photoBottomStack.landscapeRail
                       ? Math.max(0, clipItem.width - systemBarsInsets.right
                                  - annotateToolbar.railWidth
                                  - photoBottomStack.thumbStripWidth)
                       : 0
                restoreMode: Binding.RestoreBinding
            }
            Binding on y {
                when: photoBottomStack.overPhoto
                value: photoBottomStack.landscapeRail
                       ? 0
                       : Math.max(0, clipItem.height - systemBarsInsets.bottom
                                  - stackColumn.implicitHeight)
                restoreMode: Binding.RestoreBinding
            }
            Binding on width {
                when: photoBottomStack.overPhoto
                value: photoBottomStack.landscapeRail ? photoBottomStack.thumbStripWidth
                                                     : clipItem.width
                restoreMode: Binding.RestoreBinding
            }
            Binding on height {
                when: photoBottomStack.overPhoto
                value: photoBottomStack.landscapeRail ? clipItem.height
                                                     : stackColumn.implicitHeight
                restoreMode: Binding.RestoreBinding
            }

            Rectangle {
                anchors.fill: parent
                visible: photoBottomStack.overPhoto
                z: 0
                color: Theme.photoChrome
                opacity: 0.55
            }

            ColumnLayout {
                id: stackColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: photoBottomStack.landscapeRail
                                   ? (systemBarsInsets.top + Theme.space2) : 0
                height: photoBottomStack.landscapeRail
                        ? (parent.height - anchors.topMargin)
                        : implicitHeight
                spacing: 0
                z: 1

                Item {
                    id: imagesViewLayout
                    objectName: "photoThumbnailRail"
                    Layout.fillWidth: true
                    Layout.fillHeight: photoBottomStack.landscapeRail
                    Layout.preferredHeight: photoBottomStack.landscapeRail ? -1 : 50
                    Layout.minimumHeight: photoBottomStack.landscapeRail ? 0 : 50
                    Layout.maximumHeight: photoBottomStack.landscapeRail ? Number.POSITIVE_INFINITY : 50

                    Rectangle {
                        objectName: "photoThumbSample"
                        width: 50
                        height: 50
                        anchors.left: parent.left
                        anchors.top: parent.top
                        color: Theme.surface2
                    }
                }

                Item {
                    id: annotateToolbarSlot
                    objectName: "annotateToolbarSlot"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    Layout.minimumHeight: 64
                    Layout.maximumHeight: 64
                    Layout.bottomMargin: photoBottomStack.overPhoto ? 0 : -6
                    visible: frame.annotateBarShown && !photoBottomStack.landscapeRail
                }
            }
        }
    }

    function nearly(a, b) { return Math.abs(a - b) <= 1 }

    function toolbarMapped() {
        return annotateToolbar.mapToItem(frame, 0, 0, annotateToolbar.width, annotateToolbar.height)
    }

    function stripMapped() {
        return imagesViewLayout.mapToItem(frame, 0, 0, imagesViewLayout.width, imagesViewLayout.height)
    }

    function checkToolbar(label, expectLandscape, out) {
        if (!annotateToolbar.visible)
            out.push(label + ": annotateToolbar not visible")
        if (!(annotateToolbar.width > 0))
            out.push(label + ": annotateToolbar width " + annotateToolbar.width)
        if (!(annotateToolbar.height > 0))
            out.push(label + ": annotateToolbar height " + annotateToolbar.height)

        const r = toolbarMapped()
        if (r.x + r.width < 1 || r.y + r.height < 1
                || r.x > frame.width - 1 || r.y > frame.height - 1)
            out.push(label + ": annotateToolbar mapped rect outside window "
                     + Math.round(r.x) + "," + Math.round(r.y) + " "
                     + Math.round(r.width) + "x" + Math.round(r.height))

        if (expectLandscape) {
            if (!(nearly(annotateToolbar.width, annotateToolbar.railWidth)))
                out.push(label + ": landscape rail width "
                         + Math.round(annotateToolbar.width) + " expected "
                         + annotateToolbar.railWidth)
            if (annotateToolbar.height < frame.height * 0.5)
                out.push(label + ": landscape rail too short "
                         + Math.round(annotateToolbar.height))
            const strip = stripMapped()
            if (!(strip.x + strip.width <= r.x + 1))
                out.push(label + ": landscape thumbs overlap icons")
        } else {
            const strip = stripMapped()
            // Portrait: icon row directly below the thumbnail strip, above the bottom inset.
            if (!(r.y >= strip.y + strip.height - 1))
                out.push(label + ": icon row not below thumbnail strip: iconY "
                         + Math.round(r.y) + " thumbBottom "
                         + Math.round(strip.y + strip.height))
            if (r.y + r.height > frame.height - systemBarsInsets.bottom + 1)
                out.push(label + ": icon row extends past bottom inset")
            if (r.y < strip.y + strip.height - 1
                    && r.y + r.height > strip.y + 1)
                out.push(label + ": icon row overlaps thumbnail strip")
            if (!(nearly(r.width, frame.width) || r.width > frame.width * 0.8))
                out.push(label + ": portrait icon row too narrow "
                         + Math.round(r.width))
            if (!(annotateToolbarSlot.visible))
                out.push(label + ": annotateToolbarSlot not visible in portrait")
            if (!(annotateToolbarSlot.height >= 64 - 1))
                out.push(label + ": annotateToolbarSlot height "
                         + annotateToolbarSlot.height)
            if (!(stackColumn.implicitHeight >= 50 + 64 - 1))
                out.push(label + ": stackColumn.implicitHeight "
                         + stackColumn.implicitHeight + " missing icon slot")
        }
    }

    function problems() {
        if (!ready)
            return ["AnnotateToolbarRotate checks not finished"]
        return collectedProblems
    }

    Timer {
        id: step
        interval: 80
        property int phase: 0
        property var out: []
        running: true
        repeat: true
        onTriggered: {
            if (phase === 0) {
                checkToolbar("initial portrait", false, out)
                frame.width = 844
                frame.height = 390
                phase = 1
                return
            }
            if (phase === 1) {
                checkToolbar("landscape", true, out)
                frame.width = 390
                frame.height = 844
                phase = 2
                return
            }
            if (phase === 2) {
                checkToolbar("after portrait restore", false, out)
                // Turned-phone portrait: window stays portrait, icons rotate in place.
                frame.iconRotation = -90
                phase = 3
                interval = frame.iconRotateMs + 100
                return
            }
            if (phase === 3) {
                checkToolbar("turned-phone portrait", false, out)
                let camBtn = null
                function findCam(node) {
                    if (!node)
                        return
                    if (node.objectName === "photoCameraButton") {
                        camBtn = node
                        return
                    }
                    const kids = node.children
                    if (kids) {
                        for (let i = 0; i < kids.length; ++i) {
                            findCam(kids[i])
                            if (camBtn)
                                return
                        }
                    }
                }
                findCam(annotateToolbar)
                if (!camBtn)
                    out.push("photoCameraButton missing after turn")
                else if (Math.abs((((camBtn.rotation % 360) + 360) % 360) - 270) > 2
                         && Math.abs(camBtn.rotation + 90) > 2)
                    out.push("camera icon rotation expected -90, got " + camBtn.rotation)
                frame.iconRotation = 0
                collectedProblems = out
                ready = true
                stop()
            }
        }
    }
}
