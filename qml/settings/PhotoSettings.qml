import "../.."
import ".."
import "../components"
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// How photos of a model or a project are sent and which boxes are kept, for whichever of them
// uploadManager edits. Takes effect at once.
ColumnLayout {
    id: root

    property string modelId // whose duplicate boxes these are; empty without a model

    spacing: Theme.space3
    onModelIdChanged: duplicateBoxesSlider.syncFromManager()

    // The sizes photos are sent in, for the pack in use
    ColumnLayout {
        visible: AppFeatures.sending
        Layout.fillWidth: true
        spacing: 6

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Photo size")
        }
        ComboBox {
            id: photoSizeBox
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            readonly property var sizeIds: ["original", "2048", "1024"]
            model: [qsTr("Original"), qsTr("2048 px"), qsTr("1024 px")]
            function syncFromManager() {
                const i = sizeIds.indexOf(uploadManager.photoSize)
                currentIndex = i >= 0 ? i : 0
            }
            Component.onCompleted: syncFromManager()
            onActivated: (index) => { uploadManager.photoSize = sizeIds[index] }
        }

        // Original sends the file's own bytes; quality only applies to resized copies.
        Label {
            objectName: "imageQualityLabel"
            visible: uploadManager && uploadManager.photoSize !== "original"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Image Quality: ") + (uploadManager ? uploadManager.imageQuality + "%" : "100%")
        }
        Slider {
            objectName: "imageQualitySlider"
            visible: uploadManager && uploadManager.photoSize !== "original"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            from: 10
            to: 100
            stepSize: 1
            value: uploadManager ? uploadManager.imageQuality : 100
            onMoved: if (uploadManager) uploadManager.imageQuality = Math.round(value)
        }
    }

    ColumnLayout {
        visible: root.modelId !== ""
        Layout.fillWidth: true
        spacing: 6

        Label {
            visible: duplicateBoxesSlider.mergesDuplicates
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Duplicate boxes")
        }
        Label {
            visible: duplicateBoxesSlider.mergesDuplicates
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.ink2
            font.pixelSize: Theme.fontCaption
            text: duplicateBoxesSlider.packInfo && duplicateBoxesSlider.packInfo.classAgnostic === true
                  ? qsTr("Boxes that overlap more than this are merged into the strongest one, whatever their class. Lower merges more.")
                  : qsTr("Boxes of the same class that overlap more than this are merged into the strongest one. Lower merges more.")
        }
        Label {
            objectName: "duplicateBoxesIouLabel"
            visible: duplicateBoxesSlider.mergesDuplicates
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Overlap: %1%").arg(Math.round(duplicateBoxesSlider.effectiveIou * 100))
        }
        Slider {
            id: duplicateBoxesSlider
            objectName: "duplicateBoxesIouSlider"
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.tapTarget
            readonly property var packInfo: uploadManager && packManager
                                            ? packManager.packInfo(root.modelId) : null
            // Packs that keep every box (no overlap merge) ignore this setting. The labels
            // bind to this, not to visible: on a hidden page visible reads false, which
            // would drop them from the page's height.
            readonly property bool mergesDuplicates: !packInfo || packInfo.mergesDuplicates !== false
            visible: mergesDuplicates
            readonly property bool usesPackIou: !uploadManager
                                                || !iouInRange(uploadManager.duplicateBoxesIou)
            // What the detector uses: the pack's own value until the slider is moved
            readonly property real effectiveIou: usesPackIou && packInfo
                                                 && packInfo.defaultIou !== undefined
                                                 ? Number(packInfo.defaultIou) : value
            from: uploadManager ? uploadManager.duplicateBoxesMinIou : 0
            to: uploadManager ? uploadManager.duplicateBoxesMaxIou : 1
            stepSize: uploadManager ? uploadManager.duplicateBoxesIouStep : 0
            function iouInRange(v) {
                return v >= from && v <= to
            }
            function packDefaultIou() {
                if (!uploadManager || !packManager)
                    return from
                const fallback = uploadManager.duplicateBoxesFallbackIou
                const info = packManager.packInfo(root.modelId)
                const v = info && info.defaultIou !== undefined ? Number(info.defaultIou)
                                                               : fallback
                if (!iouInRange(v))
                    return fallback
                return Math.round(v / stepSize) * stepSize
            }
            function syncFromManager() {
                if (!uploadManager)
                    return
                const stored = uploadManager.duplicateBoxesIou
                value = iouInRange(stored) ? stored : packDefaultIou()
            }
            Component.onCompleted: syncFromManager()
            onMoved: {
                if (uploadManager)
                    uploadManager.duplicateBoxesIou = value
            }
        }


    }

    Connections {
        target: uploadManager
        function onEditingPackChanged() {
            photoSizeBox.syncFromManager()
            duplicateBoxesSlider.syncFromManager()
        }
        function onDestinationChanged() {
            photoSizeBox.syncFromManager()
            duplicateBoxesSlider.syncFromManager()
        }
    }
}
