import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"
import "../../../qml/camera/cameraframe.js" as CameraFrame

// Landscape status-bar clearance: fake insets (nav on the left, status across the top)
// and assert photo title / camera pack chip / first thumbnail / demo pill sit below top.
Item {
    id: frame
    width: 915
    height: 412
    property bool ready: false
    property var collectedProblems: []

    readonly property int insetTop: 33
    readonly property int insetLeft: 48
    readonly property int insetBottom: 0
    readonly property int insetRight: 0
    readonly property int chromeStrip: 64
    readonly property int railWidth: 72
    readonly property int thumbStripWidth: 50
    readonly property int viewStart: insetLeft + chromeStrip
    readonly property var photoFrame: CameraFrame.frameRect(
                                          "4:3", width, height, viewStart, true)

    Component.onCompleted: {
        // Same QQmlPropertyMap the harness installs; scenes may override for inset cases.
        systemBarsInsets.top = insetTop
        systemBarsInsets.bottom = insetBottom
        systemBarsInsets.left = insetLeft
        systemBarsInsets.right = insetRight
    }

    function findNamed(root, name) {
        if (!root)
            return null
        if (root.objectName === name)
            return root
        const kids = root.children
        if (!kids)
            return null
        for (let i = 0; i < kids.length; ++i) {
            const hit = findNamed(kids[i], name)
            if (hit)
                return hit
        }
        return null
    }

    function itemY(item) {
        if (!item)
            return -1
        return item.mapToItem(frame, 0, 0).y
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome

        // Photo left chrome column (title + pack).
        Item {
            id: photoLeftRail
            objectName: "photoLeftRail"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.leftMargin: systemBarsInsets.left
            width: frame.chromeStrip

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: systemBarsInsets.top + Theme.space2
                anchors.bottomMargin: systemBarsInsets.bottom + Theme.space1
                spacing: Theme.space2

                Text {
                    id: photoFoundTitle
                    objectName: "photoFoundTitle"
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignHCenter
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    text: qsTr("Found 3 things")
                    color: Theme.photoInk
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.ExtraBold
                }
                Item { Layout.fillHeight: true }
            }
        }

        // Camera left chrome: pack chip (same inset top as PhotoCaptureControls).
        Item {
            id: cameraLeftRail
            objectName: "cameraLeftRail"
            // Offset so both left columns are present without overlapping in the scene.
            x: systemBarsInsets.left + frame.chromeStrip + Theme.space2
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: frame.chromeStrip

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: systemBarsInsets.top + Theme.space2
                anchors.bottomMargin: systemBarsInsets.bottom + Theme.space2
                spacing: Theme.space2

                Rectangle {
                    id: cameraPackChip
                    objectName: "cameraPackChip"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: Math.min(parent.width - 4, 56)
                    Layout.preferredHeight: 36
                    radius: Theme.radiusControl
                    color: Theme.surface2
                    Text {
                        anchors.centerIn: parent
                        text: "EV…"
                        color: Theme.photoInk
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // Photo frame stand-in (cameraframe.js geometry — not moved by this scene).
        Rectangle {
            id: photoMedia
            objectName: "photoMediaStage"
            x: frame.photoFrame.x
            y: frame.photoFrame.y
            width: frame.photoFrame.width
            height: frame.photoFrame.height
            color: Theme.surface2
        }

        // Thumbnail strip: scrim to the top edge; content starts below the status bar.
        Item {
            id: thumbStrip
            objectName: "photoThumbnailRail"
            x: Math.max(0, frame.width - systemBarsInsets.right
                        - frame.railWidth - frame.thumbStripWidth)
            y: 0
            width: frame.thumbStripWidth
            height: frame.height

            Rectangle {
                anchors.fill: parent
                color: Theme.photoChrome
                opacity: 0.55
            }

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: systemBarsInsets.top + Theme.space2
                spacing: 0

                Rectangle {
                    id: firstThumbnail
                    objectName: "firstThumbnail"
                    width: parent.width
                    height: 50
                    color: Theme.surface2
                    border.color: Theme.bracket
                    border.width: 2
                }
            }
        }

        // Right annotate column — first icons clear the status bar.
        Item {
            id: rightRail
            objectName: "cameraRightRail"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.rightMargin: systemBarsInsets.right
            width: frame.railWidth

            AnnotateToolbar {
                id: toolbar
                anchors.fill: parent
                landscape: true
            }
        }

        // Demo / pack notice pill at the bottom of the photo frame.
        Rectangle {
            id: packNoticeBanner
            objectName: "packNoticeBanner"
            width: Math.min(
                       noticeLabel.implicitWidth + Theme.space4,
                       Math.max(80, frame.photoFrame.width - Theme.space3 * 2))
            height: Math.min(noticeLabel.implicitHeight + Theme.space2 * 2,
                             Theme.fontCaption * 2 + Theme.space2 * 2 + 4)
            radius: height / 2
            color: Qt.alpha(Theme.photoChrome, 0.8)
            x: frame.photoFrame.x
               + Math.max(0, (frame.photoFrame.width - width) / 2)
            y: frame.height - systemBarsInsets.bottom - Theme.space2 - height

            Text {
                id: noticeLabel
                anchors.fill: parent
                anchors.leftMargin: Theme.space3
                anchors.rightMargin: Theme.space3
                anchors.topMargin: Theme.space1
                anchors.bottomMargin: Theme.space1
                text: qsTr("Demo model — results are for illustration")
                color: Theme.photoInk2
                font.pixelSize: Theme.fontCaption
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    function problems() {
        if (!ready)
            return ["LandscapeInsets checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            const out = []
            const minY = frame.insetTop

            const title = findNamed(frame, "photoFoundTitle")
            const chip = findNamed(frame, "cameraPackChip")
            const thumb = findNamed(frame, "firstThumbnail")
            const pill = findNamed(frame, "packNoticeBanner")
            const media = findNamed(frame, "photoMediaStage")

            if (!title)
                out.push("photoFoundTitle missing")
            else if (itemY(title) < minY)
                out.push("photoFoundTitle y " + Math.round(itemY(title))
                         + " < status inset " + minY)

            if (!chip)
                out.push("cameraPackChip missing")
            else if (itemY(chip) < minY)
                out.push("cameraPackChip y " + Math.round(itemY(chip))
                         + " < status inset " + minY)

            if (!thumb)
                out.push("firstThumbnail missing")
            else if (itemY(thumb) < minY)
                out.push("firstThumbnail y " + Math.round(itemY(thumb))
                         + " < status inset " + minY)

            if (!pill) {
                out.push("packNoticeBanner missing")
            } else {
                const pillY = itemY(pill)
                if (pillY < minY)
                    out.push("packNoticeBanner y " + Math.round(pillY)
                             + " < status inset " + minY)
                if (!media) {
                    out.push("photoMediaStage missing")
                } else {
                    const frameBottom = media.y + media.height
                    const pillBottom = pillY + pill.height
                    // Pill sits in the photo frame's bottom band (space2 above window bottom).
                    if (pill.x < media.x - 1
                            || pill.x + pill.width > media.x + media.width + 1)
                        out.push("packNoticeBanner not centred in photo frame horizontally")
                    if (pillBottom > frameBottom + 1)
                        out.push("packNoticeBanner extends below photo frame")
                    if (pillY < frameBottom - Math.max(pill.height * 3, 80))
                        out.push("packNoticeBanner not in photo frame bottom area (y "
                                 + Math.round(pillY) + ", frameBottom "
                                 + Math.round(frameBottom) + ")")
                    const expectedY = frame.height - frame.insetBottom - Theme.space2 - pill.height
                    if (Math.abs(pillY - expectedY) > 1)
                        out.push("packNoticeBanner y " + Math.round(pillY)
                                 + " expected " + Math.round(expectedY))
                }
            }

            collectedProblems = out
            ready = true
        }
    }
}
