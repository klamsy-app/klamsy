import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Photo annotate screen: fixture image with a classed box, an unclassed box, and a selected edit box.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "default"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property string targetObjectName: "cameraMediaStage"
    readonly property int insetTop: 24
    readonly property int insetBottom: 48
    readonly property int deviceRotation: deviceOrientation ? deviceOrientation.rotation : 0
    readonly property int iconRotation: -deviceRotation

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Text {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.space3
        anchors.topMargin: frame.insetTop
        text: qsTr("Photo")
        color: Theme.photoInk
        font.pixelSize: Theme.fontTitle
        font.family: Theme.fontFamily
        font.weight: Font.DemiBold
        rotation: frame.iconRotation
        transformOrigin: Item.TopLeft
        visible: frame.deviceRotation === 0
    }

    Item {
        id: mediaStage
        objectName: "cameraMediaStage"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: toolbar.top
        anchors.topMargin: frame.insetTop + Theme.space5
        anchors.bottomMargin: Theme.space2

        Image {
            id: mainImage
            anchors.fill: parent
            source: fixturePhotoUrl
            fillMode: Image.PreserveAspectFit
            asynchronous: false
            cache: true
        }

        // Classed box
        Rectangle {
            id: boxClassed
            visible: variant !== "empty"
            x: mainImage.x + mainImage.width * 0.18
            y: mainImage.y + mainImage.height * 0.22
            width: mainImage.width * 0.28
            height: mainImage.height * 0.18
            color: "transparent"
            border.color: Theme.detectionColor(1)
            border.width: 3
            Rectangle {
                anchors.left: parent.left
                anchors.bottom: parent.top
                height: 22
                width: classLabel.implicitWidth + 16
                color: Theme.detectionColor(1)
                radius: Theme.radiusSmall
                Text {
                    id: classLabel
                    anchors.centerIn: parent
                    text: "person"
                    color: Theme.detectionLabelInk
                    font.pixelSize: Theme.fontCaption
                    font.family: Theme.fontFamily
                }
            }
        }

        // Unclassed box (no label pill) — dashed look via thin segments
        Item {
            visible: variant !== "empty"
            x: mainImage.x + mainImage.width * 0.55
            y: mainImage.y + mainImage.height * 0.45
            width: mainImage.width * 0.22
            height: mainImage.height * 0.16
            Rectangle { anchors.left: parent.left; anchors.top: parent.top; width: parent.width * 0.35; height: 3; color: Theme.bracket }
            Rectangle { anchors.right: parent.right; anchors.top: parent.top; width: parent.width * 0.35; height: 3; color: Theme.bracket }
            Rectangle { anchors.left: parent.left; anchors.bottom: parent.bottom; width: parent.width * 0.35; height: 3; color: Theme.bracket }
            Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; width: parent.width * 0.35; height: 3; color: Theme.bracket }
            Rectangle { anchors.left: parent.left; anchors.top: parent.top; width: 3; height: parent.height * 0.35; color: Theme.bracket }
            Rectangle { anchors.left: parent.left; anchors.bottom: parent.bottom; width: 3; height: parent.height * 0.35; color: Theme.bracket }
            Rectangle { anchors.right: parent.right; anchors.top: parent.top; width: 3; height: parent.height * 0.35; color: Theme.bracket }
            Rectangle { anchors.right: parent.right; anchors.bottom: parent.bottom; width: 3; height: parent.height * 0.35; color: Theme.bracket }
        }

        // Selected box in edit mode — real ResizableRectangle (knobs + label + ✓).
        ResizableRectangle {
            id: activeEdit
            visible: variant !== "empty"
            objectName: "activeEditBox"
            x: mainImage.x + mainImage.width * 0.30
            y: mainImage.y + mainImage.height * 0.58
            width: mainImage.width * 0.32
            height: mainImage.height * 0.20
            mainImageScale: 1
            mainImageWidth: mainImage.width
            mainImageHeight: mainImage.height
            mainImageX: mainImage.x
            scaledImageWidth: mainImage.paintedWidth > 0 ? mainImage.paintedWidth : mainImage.width
            scaledImageHeight: mainImage.paintedHeight > 0 ? mainImage.paintedHeight : mainImage.height
            widthScaleFactor: 1
            heightScaleFactor: 1
            predictionClass: "2"
            classChosen: true
            names: ({ "2": "bicycle" })
            pack: ({})
            showConfidence: false
        }

        // Nested inactive outer box (dimmed) while the inner activeEdit is selected.
        Rectangle {
            objectName: "nestedOuterStroke"
            visible: variant === "nested" || variant === "active-edit"
            x: mainImage.x + mainImage.width * 0.22
            y: mainImage.y + mainImage.height * 0.48
            width: mainImage.width * 0.48
            height: mainImage.height * 0.36
            color: "transparent"
            border.color: Theme.detectionColor(0)
            border.width: 3
            opacity: 0.6
            z: -1
        }
    }

    // Strip selection mode (variant strip-select): the bar of Main.qml's stripSelectionBar over the
    // photo, and the thumbnail strip with three photos ticked.
    ColumnLayout {
        objectName: "stripSelectVisualBox"
        visible: variant === "strip-select"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: toolbar.top
        anchors.bottomMargin: Theme.space2
        spacing: Theme.space2
        z: 2

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space2
            spacing: Theme.space2
            KButton {
                objectName: "stripSelectionCancel"
                Layout.fillWidth: true
                variant: "tonal"
                overPhoto: true
                text: qsTr("Cancel")
                onClicked: stripTicks.selectionActive = false
            }
            KButton {
                objectName: "stripSelectAll"
                Layout.fillWidth: true
                variant: "tonal"
                overPhoto: true
                text: qsTr("Select all")
                onClicked: stripTicks.tickedCount = stripTicks.thumbCount
            }
            KButton {
                objectName: "stripRemoveSelected"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                enabled: stripTicks.tickedCount > 0
                text: qsTr("Remove (%1)").arg(stripTicks.tickedCount)
                onClicked: stripTicks.confirmRemove = true
            }
        }

        Label {
            visible: stripTicks.confirmRemove && stripTicks.selectionActive
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space2
            wrapMode: Text.WordWrap
            color: Theme.photoInk
            font.pixelSize: Theme.fontBody
            text: qsTr("Remove %n photo(s)?", "", stripTicks.tickedCount)
        }

        Row {
            id: stripTicks
            property int tickedCount: 3
            readonly property int thumbCount: 5
            property bool selectionActive: true
            property bool confirmRemove: false
            visible: selectionActive
            Layout.leftMargin: Theme.space2
            spacing: 0
            Repeater {
                model: 5
                Item {
                    readonly property int thumbSize: 50
                    readonly property int imageInset: 6
                    readonly property int tickSize: 18
                    readonly property bool ticked: index < stripTicks.tickedCount
                    readonly property bool current: index === 0
                    width: thumbSize
                    height: thumbSize
                    Rectangle {
                        anchors.fill: parent
                        color: "transparent"
                        radius: Theme.radiusSmall
                        border.width: 2
                        border.color: parent.current ? Theme.bracket : "transparent"
                        Image {
                            anchors.centerIn: parent
                            width: parent.width - parent.parent.imageInset
                            height: parent.height - parent.parent.imageInset
                            source: fixturePhotoUrl
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: false
                            opacity: parent.parent.ticked ? 1 : 0.5
                        }
                    }
                    Rectangle {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 2
                        width: parent.tickSize
                        height: parent.tickSize
                        radius: parent.tickSize / 2
                        color: parent.ticked ? Theme.bracket : Qt.alpha(Theme.photoChrome, 0.6)
                        border.color: Theme.photoInk
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            visible: parent.parent.ticked
                            text: "\u2713"
                            color: Theme.detectionLabelInk
                            font.pixelSize: Theme.fontCaption
                            font.bold: true
                        }
                    }
                }
            }
        }
    }

    AnnotateToolbar {
        id: toolbar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: frame.insetBottom
        height: 56
        iconRotation: frame.iconRotation
        iconRotateMs: 0
        onInfo: function(anchor) { photoInfoSheet.openFrom(anchor || toolbar) }
        onActionsRequested: function(anchor) { photoMenu.openFrom(anchor || toolbar) }
    }

    PhotoMenuSheet {
        id: photoMenu
        parent: frame
        paths: ["fixture-photo.png"]
        boxes: 2
        otherProjects: true
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: frame
        anchorMode: "corner"
        photoUrl: fixturePhotoUrl
        packName: "Model robo"
        objectCount: 3
        details: ({
            name: "fixture-photo.png",
            width: 960,
            height: 1280,
            bytes: 102400,
            lastModified: new Date(2026, 3, 2, 14, 30, 0),
            folder: "/fixtures"
        })
    }

    KSheet {
        id: removePhotoSheet
        objectName: "removePhotoSheet"
        parent: frame
        title: qsTr("Remove this photo?")
        anchorMode: "corner"
        Text {
            Layout.fillWidth: true
            text: qsTr("It leaves this set of photos. The file stays on your phone.")
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            font.family: Theme.fontFamily
            wrapMode: Text.WordWrap
        }
        footer: RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            KButton {
                objectName: "removePhotoCancel"
                Layout.fillWidth: true
                variant: "outline"
                text: qsTr("Cancel")
                onClicked: removePhotoSheet.close()
            }
            KButton {
                objectName: "removePhotoConfirm"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                text: qsTr("Remove")
                onClicked: removePhotoSheet.close()
            }
        }
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: frame.ready = true
    }
}
