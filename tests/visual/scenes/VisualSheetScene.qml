import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Pack picker, Photo info, Remove photo, Send sheet, What is it?, Clear annotations.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "photo-info"
    property string colorScheme: "Light"
    property bool ready: false
    readonly property int insetTop: 24
    readonly property int insetBottom: 48
    readonly property int deviceRotation: deviceOrientation ? deviceOrientation.rotation : 0
    readonly property string targetObjectName: {
        if (variant.indexOf("pack-picker") === 0)
            return "packPickerPanel"
        if (variant === "photo-info" || variant === "remove-photo" || variant === "clear-annotations"
                || variant === "projects" || variant === "new-project")
            return "kSheetRotatedPanel"
        if (variant === "send-sheet")
            return "whatToSendLabel"
        if (variant.indexOf("what-is-it") === 0)
            return "annotationEditorVisualBox"
        return ""
    }
    // Send sheet chrome is Theme.background; skip surface probe (button/label pixels vary).
    readonly property string themeProbeToken: variant === "send-sheet" ? "none" : "surface"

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

    Rectangle {
        id: topPackChip
        objectName: "testPackChip"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: frame.insetTop
        width: 160
        height: 36
        radius: Theme.radiusControl
        color: Theme.surface2
        visible: deviceRotation === 0
        Text {
            anchors.centerIn: parent
            text: "Everyday objects"
            color: Theme.ink
            font.pixelSize: Theme.fontBody
            font.family: Theme.fontFamily
        }
    }

    // Turned pack-picker anchor: same corner as the camera ⋮ (pack row opens from there).
    Rectangle {
        id: turnedPackAnchor
        objectName: "turnedPackAnchor"
        width: 48
        height: 48
        radius: Theme.radiusControl
        color: Theme.surface2
        visible: variant === "pack-picker-edge"
        rotation: -deviceRotation
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: Theme.space2
        anchors.topMargin: frame.insetTop
        Text {
            anchors.centerIn: parent
            text: "⋮"
            color: Theme.photoInk
            font.pixelSize: Theme.fontTitle
            font.family: Theme.fontFamily
        }
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
    }

    PackEditDialog {
        id: packEditDialog
        parent: frame
    }

    PackPickerSheet {
        id: packPicker
        parent: frame
        onEditClassesRequested: packEditDialog.openFor(packManager.activeId || "robo")
        onAddPackRequested: settingsDialog.open()
    }

    ProjectsSheet {
        id: projectsSheet
        parent: frame
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: frame
        anchorMode: "corner"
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

    SendSheet {
        id: sendSheet
        parent: frame
    }

    AnnotationEditorDialog {
        id: annotationEditor
        parent: frame
        objectName: "annotationEditorDialog"
        names: classNamesForVariant()
    }

    function classNamesForVariant() {
        if (variant === "what-is-it-few")
            return ({ 1: "cat", 2: "dog", 3: "bird" })
        if (variant === "what-is-it-80") {
            const o = ({})
            for (let i = 1; i <= 80; ++i)
                o[i] = "class-" + i
            return o
        }
        return ({
            1: "cat", 2: "dog", 3: "bird", 4: "car", 5: "cup",
            6: "boat", 7: "bus", 8: "train", 9: "truck", 10: "bike",
            11: "apple", 12: "banana", 13: "orange", 14: "chair", 15: "couch",
            16: "app", 17: "apple pie", 18: "appliance"
        })
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        if (item.contentItem)
            return findNamed(item.contentItem, name)
        return null
    }

    function typeInto(objectName, text) {
        const field = findNamed(frame, objectName)
        if (!field)
            return false
        if (field.text !== undefined)
            field.text = text
        if (field.displayText !== undefined) {
            // Force filter update used by AnnotationEditorDialog
            field.text = text
        }
        return true
    }

    Timer {
        interval: 60
        running: true
        repeat: false
        onTriggered: openVariant()
    }

    function openVariant() {
        const anchor = (variant === "pack-picker-edge") ? turnedPackAnchor : topPackChip
        if (variant === "pack-picker-header" || variant === "pack-picker-edge") {
            packPicker.openFrom(anchor)
            finishSoon()
            return
        }
        if (variant === "photo-info") {
            photoInfoSheet.photoUrl = fixturePhotoUrl
            photoInfoSheet.packName = "Model robo"
            photoInfoSheet.objectCount = 3
            // Fixed date string path: supply details so the sheet does not touch the filesystem.
            photoInfoSheet.details = ({
                name: "fixture-photo.png",
                width: 960,
                height: 1280,
                bytes: 102400,
                lastModified: new Date(2026, 3, 2, 14, 30, 0),
                folder: "/fixtures"
            })
            photoInfoSheet.openFrom(moreButton)
            finishSoon()
            return
        }
        if (variant === "projects" || variant === "new-project") {
            projectsSheet.show()
            if (variant === "new-project") {
                projectsSheet.startNew()
                // A sheet's content is not among the frame's children
                findNamed(projectsSheet.contentItem, "newProjectName").text = "Warehouse"
                findNamed(projectsSheet.contentItem, "newProjectClasses").text = "helmet\nvest"
            }
            finishSoon()
            return
        }
        if (variant === "remove-photo") {
            removePhotoSheet.openFrom(moreButton)
            finishSoon()
            return
        }
        if (variant === "clear-annotations") {
            clearAnnotationsSheet.openFrom(moreButton)
            finishSoon()
            return
        }
        if (variant === "send-sheet") {
            sendSheet.openSheet()
            waitSend.ticks = 0
            waitSend.start()
            return
        }
        if (variant.indexOf("what-is-it") === 0) {
            annotationEditor.open()
            waitWhatIsIt.ticks = 0
            waitWhatIsIt.start()
            return
        }
        finishSoon()
    }

    function finishSoon() {
        Qt.callLater(function() {
            Qt.callLater(function() { frame.ready = true })
        })
    }

    Timer {
        id: waitSend
        interval: 40
        repeat: true
        property int ticks: 0
        property real lastListH: -1
        property int stableTicks: 0
        onTriggered: {
            ticks += 1
            const label = findNamed(frame, "whatToSendLabel")
            const listFrame = findNamed(frame, "packListFrame")
            const listH = listFrame ? listFrame.measuredHeight : -1
            if (listH === lastListH && listH > 1)
                stableTicks += 1
            else {
                stableTicks = 0
                lastListH = listH
            }
            // Wait until pack-list height stops oscillating (scrollbar / remeasure).
            const laidOut = sendSheet.opened && sendSheet.height > 8
                            && label && label.height > 0 && stableTicks >= 8 && ticks >= 12
            if (laidOut || ticks > 60) {
                stop()
                frame.ready = true
            }
        }
    }

    // Wait for the sheet panel to lay out; callLater alone races the Delete label.
    Timer {
        id: waitWhatIsIt
        interval: 40
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks += 1
            // Search exists only in portrait; turned layout uses the letter strip instead.
            if (variant === "what-is-it-app" && ticks === 1 && deviceRotation === 0)
                typeInto("annotationEditorSearch", "app")
            const box = findNamed(frame, "annotationEditorVisualBox")
            const field = findNamed(frame, "annotationEditorSearch")
            // Keyboard must stay down in the grab — clear any accidental search focus.
            if (field && field.activeFocus)
                field.focus = false
            if ((annotationEditor.opened && box && box.height > 8 && ticks >= 8) || ticks > 40) {
                stop()
                frame.ready = true
            }
        }
    }
}
