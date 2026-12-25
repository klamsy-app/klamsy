import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components/RotatedAnchor.js" as RotatedAnchor

// Model packs list as a drop-down from the control that opened it (pack chip or
// photo pack line). At rotation 0 it sits below the control; when the phone is
// turned it is drawn upright for the holder and drops from the holder's top edge.
Item {
    id: sheet
    objectName: "packPickerSheet"
    anchors.fill: parent
    visible: overlayOpen
    z: 10000

    readonly property string title: qsTr("Model packs")
    readonly property int preferredWidth: 360
    readonly property int animMs: 150
    readonly property int titleLineHeight: Theme.fontTitle + Theme.space3
    readonly property int rowHeight: 52
    readonly property int panelPad: Theme.space4
    readonly property int panelTopPad: Theme.space4
    readonly property int panelBottomPad: Theme.space5

    property bool overlayOpen: false
    property int openRotation: 0
    property var anchorItem: null
    // Captured host-space AABB of the anchor at open (survives anchor teardown).
    property real anchorX: 0
    property real anchorY: 0
    property real anchorW: 0
    property real anchorH: 0
    property bool hasAnchor: false

    readonly property bool opened: overlayOpen

    signal addPackRequested()
    signal editClassesRequested()
    signal projectsRequested()
    // A model was tapped that would leave the project while its photos are being sent
    signal refusedWhileSending()
    // While a project of one's own is open no pack row is the current work
    readonly property int openProject: (typeof dataController !== "undefined" && dataController)
                                       ? (dataController.currentProject || 0) : 0

    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    onLiveDeviceRotationChanged: {
        if (!overlayOpen)
            return
        if (liveDeviceRotation === openRotation)
            return
        openRotation = liveDeviceRotation
        if (anchorItem)
            captureAnchor(anchorItem)
        layoutPanel()
        Qt.callLater(function() {
            if (overlayOpen && openRotation === liveDeviceRotation)
                layoutPanel()
        })
    }

    function popupHost() {
        return sheet
    }

    function itemVisualRect(item, host) {
        const r = RotatedAnchor.itemVisualRect(item, host)
        return Qt.rect(r.x, r.y, r.width, r.height)
    }

    function captureAnchor(item) {
        if (!item) {
            hasAnchor = false
            anchorItem = null
            return
        }
        anchorItem = item
        const r = itemVisualRect(item, sheet)
        anchorX = r.x
        anchorY = r.y
        anchorW = r.width
        anchorH = r.height
        hasAnchor = r.width > 0 || r.height > 0
    }

    function safeBounds(host) {
        return RotatedAnchor.safeBounds(host.width, host.height,
                                        (typeof systemBarsInsets !== "undefined")
                                        ? systemBarsInsets : null, Theme.space2)
    }

    function holderReadingSize(host, rot) {
        return RotatedAnchor.readingSize(host.width, host.height, rot, preferredWidth,
                                         (typeof systemBarsInsets !== "undefined")
                                         ? systemBarsInsets : null, Theme.space2)
    }

    function contentHeightFor(packCount) {
        let rows = packCount
        if (packManager && packManager.activeId)
            rows += 1
        if (typeof AppFeatures !== "undefined" && AppFeatures && AppFeatures.packAdding)
            rows += 1
        return panelTopPad + titleLineHeight + rows * rowHeight + panelBottomPad
    }

    function measuredContentHeight() {
        const n = (packManager && packManager.packs) ? packManager.packs.length : 0
        return contentHeightFor(n)
    }

    // Visual AABB of the drop-down in host coordinates.
    function visualRect() {
        return Qt.rect(visualBox.x, visualBox.y, visualBox.width, visualBox.height)
    }

    function findRow(objectName) {
        if (!listColumn)
            return null
        for (let i = 0; i < listColumn.children.length; ++i) {
            const child = listColumn.children[i]
            if (!child)
                continue
            if (child.objectName === objectName)
                return child
            if (child.children) {
                for (let j = 0; j < child.children.length; ++j) {
                    const nested = child.children[j]
                    if (nested && nested.objectName === objectName)
                        return nested
                }
            }
        }
        return null
    }

    function layoutPanel() {
        const host = sheet
        if (!host || host.width <= 0 || host.height <= 0)
            return
        const rot = openRotation
        const reading = holderReadingSize(host, rot)
        const contentW = reading.width
        let contentH = Math.min(measuredContentHeight(), reading.maxHeight)
        const minH = panelTopPad + titleLineHeight + rowHeight + panelBottomPad
        if (contentH < minH)
            contentH = Math.min(reading.maxHeight, minH)

        const insetT = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets.top : 0
        let chip = null
        if (hasAnchor) {
            chip = { x: anchorX, y: anchorY, width: anchorW, height: anchorH }
        } else {
            chip = {
                x: host.width * 0.5 - Theme.tapTarget,
                y: insetT + Theme.space2,
                width: Theme.tapTarget * 2,
                height: Theme.tapTarget
            }
        }

        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const placed = RotatedAnchor.layout(host.width, host.height, rot, contentW, contentH,
                                            insets, Theme.space2, "edge", chip)
        visualBox.x = placed.box.x
        visualBox.y = placed.box.y
        visualBox.width = placed.box.width
        visualBox.height = placed.box.height
        rotatedPanel.width = placed.panel.width
        rotatedPanel.height = placed.panel.height
        rotatedPanel.rotation = placed.rotation
    }

    function openFrom(anchor) {
        openRotation = liveDeviceRotation
        captureAnchor(anchor)
        overlayOpen = true
        layoutPanel()
        panelOpacity = 0
        slideOffset = -Theme.space3
        openAnim.restart()
        Qt.callLater(function() {
            if (overlayOpen)
                layoutPanel()
        })
    }

    function open() {
        openFrom(null)
    }

    function close() {
        if (!overlayOpen)
            return
        overlayOpen = false
        anchorItem = null
        hasAnchor = false
        panelOpacity = 1
        slideOffset = 0
    }

    function dismiss() {
        close()
    }

    property real panelOpacity: 1
    property real slideOffset: 0

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: sheet
            property: "panelOpacity"
            from: 0
            to: 1
            duration: sheet.animMs
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: sheet
            property: "slideOffset"
            from: -Theme.space3
            to: 0
            duration: sheet.animMs
            easing.type: Easing.OutCubic
        }
    }

    opacity: panelOpacity

    MouseArea {
        anchors.fill: parent
        onClicked: sheet.close()
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoScrim
        opacity: 0.35
    }

    Item {
        id: visualBox
        objectName: "packPickerVisualBox"

        Item {
            id: rotatedPanel
            objectName: "packPickerPanel"
            anchors.centerIn: parent
            transformOrigin: Item.Center

            // Hit-test follows the rotated panel (not the AABB).
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: { }
            }

            // Slide in reading-frame coordinates (before the panel's rotation).
            Item {
                id: slideLayer
                width: parent.width
                height: parent.height
                y: sheet.slideOffset

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSmall
                    color: Theme.background
                    border.color: Theme.outline
                    border.width: 1
                }

                Column {
                    id: bodyColumn
                    anchors.fill: parent
                    anchors.leftMargin: sheet.panelPad
                    anchors.rightMargin: sheet.panelPad
                    anchors.topMargin: sheet.panelTopPad
                    anchors.bottomMargin: sheet.panelBottomPad
                    spacing: 0

                    // The projects sit in the title line, so that the list keeps its height when turned
                    RowLayout {
                        width: parent.width
                        height: sheet.titleLineHeight
                        spacing: Theme.space2

                        Text {
                            Layout.fillWidth: true
                            text: sheet.title
                            color: Theme.ink
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.ExtraBold
                            elide: Text.ElideRight
                        }

                        AbstractButton {
                            id: projectsButton
                            objectName: "packPickerProjects"
                            Layout.fillHeight: true
                            Layout.maximumWidth: parent.width / 2
                            Accessible.name: projectsText.text
                            onClicked: {
                                sheet.close()
                                sheet.projectsRequested()
                            }
                            contentItem: Text {
                                id: projectsText
                                text: sheet.openProject > 0
                                      ? qsTr("Project: %1").arg(dataController.currentProjectName)
                                      : qsTr("Projects")
                                textFormat: Text.PlainText
                                color: Theme.primary
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.Bold
                                horizontalAlignment: Text.AlignRight
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }
                        }
                    }

                    Flickable {
                        id: listFlick
                        width: parent.width
                        height: Math.max(0, parent.height - sheet.titleLineHeight)
                        clip: true
                        contentWidth: width
                        contentHeight: listColumn.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentHeight > height + 1

                        Column {
                            id: listColumn
                            width: parent.width
                            spacing: 0

                            Repeater {
                                model: packManager ? packManager.packs : []
                                KListRow {
                                    required property var modelData
                                    objectName: "packPickerRow"
                                    width: listColumn.width
                                    enabled: !(packManager && packManager.importing)
                                    text: modelData.name
                                          + (modelData.version ? " " + modelData.version : "")
                                    note: {
                                        if (!packManager)
                                            return ""
                                        const n = packManager.classList(modelData.id).length
                                        return n === 1 ? qsTr("1 class")
                                                       : qsTr("%1 classes").arg(n)
                                    }
                                    marked: sheet.openProject === 0 && packManager
                                            && modelData.id === packManager.activeId
                                    onClicked: {
                                        // Choosing a model leaves one's own project for the model's work
                                        if (sheet.openProject > 0 && dataController.projectLocked) {
                                            sheet.close()
                                            sheet.refusedWhileSending()
                                            return
                                        }
                                        if (sheet.openProject > 0)
                                            dataController.closeProject()
                                        if (packManager && modelData.id !== packManager.activeId)
                                            packManager.activate(modelData.id)
                                        sheet.close()
                                    }
                                }
                            }

                            KListRow {
                                objectName: "packPickerEditClasses"
                                width: listColumn.width
                                visible: !!(packManager && packManager.activeId)
                                text: qsTr("Edit classes")
                                onClicked: {
                                    sheet.close()
                                    sheet.editClassesRequested()
                                }
                            }

                            KListRow {
                                objectName: "packPickerAdd"
                                width: listColumn.width
                                visible: !!(typeof AppFeatures !== "undefined"
                                            && AppFeatures && AppFeatures.packAdding)
                                text: qsTr("Add a pack")
                                onClicked: {
                                    sheet.close()
                                    sheet.addPackRequested()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
