import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import "../components/RotatedAnchor.js" as RotatedAnchor

// The open project and its models, or the model packs while no project is open, as a
// drop-down from the control that opened it (pack chip or photo pack line). At rotation 0 it sits below the control; when the phone is
// turned it is drawn upright for the holder and drops from the holder's top edge.
Item {
    id: sheet
    objectName: "packPickerSheet"
    anchors.fill: parent
    visible: overlayOpen
    z: 10000

    readonly property string title: openProject > 0 ? dataController.currentProjectName
                                                    : qsTr("Models")
    // An open project lists only its own models; a tap says which of them recognises
    readonly property var rows: {
        const all = packManager && packManager.packs ? packManager.packs : []
        if (openProject === 0 || !overlayOpen)
            return all
        return all.filter(pack => dataController.isModelOfProject(pack.id))
    }
    readonly property int preferredWidth: 360
    readonly property int animMs: 150
    readonly property int titleLineHeight: Theme.fontTitle + Theme.space3
    readonly property int rowHeight: 52
    readonly property int panelPad: Theme.space4
    readonly property int panelTopPad: Theme.space4
    readonly property int panelBottomPad: Theme.space5

    property bool overlayOpen: false
    readonly property alias projectsControl: projectsButton
    property int openRotation: 0
    property var anchorItem: null
    // Captured host-space AABB of the anchor at open (survives anchor teardown).
    property real anchorX: 0
    property real anchorY: 0
    property real anchorW: 0
    property real anchorH: 0
    property bool hasAnchor: false

    readonly property bool opened: overlayOpen

    // The other projects, unfolded from the title; folded again each time the panel opens
    property bool projectsUnfolded: false
    readonly property var otherChoices: openProject > 0 && overlayOpen && projectsUnfolded
                                        ? dataController.ownProjects() : []
    onProjectsUnfoldedChanged: {
        if (overlayOpen)
            layoutPanel()
    }

    signal projectChosen(int projectId)
    signal projectPageRequested()
    signal projectsRequested()
    // A model was tapped that would leave the project while its photos are being sent
    signal refusedWhileSending()
    // A model was tapped that the open project does not use
    signal modelTappedInProject(string packId, string name)
    // What recognises in the open project
    readonly property var ticked: openProject > 0 && overlayOpen ? dataController.recognisingModels : []
    readonly property bool hasCloudRow: openProject > 0 && rows.length > 1
                                        && rows.some(pack => dataController.isCloudModel(pack.id))
    readonly property string tickedLabel: {
        const on = rows.filter(pack => ticked.indexOf(pack.id) >= 0)
        if (on.length === 0)
            return qsTr("No model ticked")
        if (on.length === 1)
            return on[0].name
        return on.length === rows.length ? qsTr("All models (%1)").arg(on.length)
                                         : qsTr("%1 of %2 models").arg(on.length).arg(rows.length)
    }
    onTickedChanged: {
        if (overlayOpen)
            layoutPanel()
    }

    function toggle(packId) {
        if (dataController.projectLocked) {
            close()
            refusedWhileSending()
            return
        }
        dataController.setModelTicked(openProject, packId, ticked.indexOf(packId) < 0)
    }

    // While a project of one's own is open no pack row is the current work
    readonly property int openProject: (typeof dataController !== "undefined" && dataController)
                                       ? (dataController.currentProject || 0) : 0

    // Never takes the app out of a project in silence
    function choose(packId, name) {
        const inProject = openProject > 0
        if (inProject && dataController.projectLocked) {
            close()
            refusedWhileSending()
            return
        }
        close()
        if (inProject && !dataController.isModelOfProject(packId))
            modelTappedInProject(packId, name)
        else if (packId !== packManager.activeId)
            packManager.activate(packId)
    }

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

    function measuredContentHeight() {
        // A project adds the row of its page, and one that says so when it has no model
        // With several models: what is ticked, a row for all, and the word on a cloud one
        const count = otherChoices.length
                      + rows.length + (openProject > 0 ? (rows.length === 0 ? 2 : 1) : 0)
                      + (openProject > 0 && rows.length > 1 ? 2 : 0) + (hasCloudRow ? 1 : 0)
        return panelTopPad + titleLineHeight + count * rowHeight + panelBottomPad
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
        projectsUnfolded = false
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
                    border.color: Theme.edge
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

                        AbstractButton {
                            objectName: "packPickerTitle"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            enabled: sheet.openProject > 0
                            Accessible.name: sheet.title
                            onClicked: sheet.projectsUnfolded = !sheet.projectsUnfolded
                            contentItem: RowLayout {
                                spacing: Theme.space1
                                Text {
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: implicitWidth
                                    text: sheet.title
                                    textFormat: Text.PlainText
                                    color: Theme.ink
                                    font.pixelSize: Theme.fontTitle
                                    font.weight: Font.ExtraBold
                                    elide: Text.ElideRight
                                }
                                IconImage {
                                    visible: sheet.openProject > 0
                                    source: "qrc:/icons/material/expand_more.svg"
                                    sourceSize.width: 20
                                    sourceSize.height: 20
                                    color: Theme.ink2
                                    rotation: sheet.projectsUnfolded ? 180 : 0
                                }
                                Item { Layout.fillWidth: true }
                            }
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
                                text: qsTr("Projects")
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
                                model: sheet.otherChoices
                                KListRow {
                                    required property var modelData
                                    objectName: "packPickerProject"
                                    width: listColumn.width
                                    text: modelData.name
                                    marked: modelData.projectId === sheet.openProject
                                    onClicked: {
                                        // Closing takes this row down, and what it knows with it
                                        const chosen = modelData.projectId
                                        const panel = sheet
                                        panel.close()
                                        if (chosen !== panel.openProject)
                                            panel.projectChosen(chosen)
                                    }
                                }
                            }

                            Text {
                                objectName: "packPickerTicked"
                                width: listColumn.width
                                height: sheet.rowHeight
                                visible: sheet.openProject > 0 && sheet.rows.length > 1
                                text: sheet.tickedLabel
                                textFormat: Text.PlainText
                                color: Theme.ink2
                                font.pixelSize: Theme.fontBody
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                            }

                            KListRow {
                                objectName: "packPickerAll"
                                width: listColumn.width
                                visible: sheet.openProject > 0 && sheet.rows.length > 1
                                text: qsTr("All models")
                                // All that can work together: a cloud model is left out
                                marked: sheet.rows.length > 1 && sheet.rows.every(
                                            pack => sheet.ticked.indexOf(pack.id) >= 0
                                                    || dataController.isCloudModel(pack.id))
                                        && sheet.ticked.length > 0
                                onClicked: {
                                    if (dataController.projectLocked) {
                                        sheet.close()
                                        sheet.refusedWhileSending()
                                    } else {
                                        dataController.setAllModelsTicked(sheet.openProject, !marked)
                                    }
                                }
                            }

                            Repeater {
                                model: sheet.rows
                                KListRow {
                                    required property var modelData
                                    objectName: "packPickerRow"
                                    width: listColumn.width
                                    enabled: !(packManager && packManager.importing)
                                    text: modelData.name
                                    note: {
                                        if (!packManager)
                                            return ""
                                        const n = packManager.classList(modelData.id).length
                                        return n === 1 ? qsTr("1 class")
                                                       : qsTr("%1 classes").arg(n)
                                    }
                                    marked: sheet.openProject > 0
                                            ? sheet.ticked.indexOf(modelData.id) >= 0
                                            : !!packManager && modelData.id === packManager.activeId
                                    onClicked: {
                                        if (sheet.openProject > 0)
                                            sheet.toggle(modelData.id)
                                        else
                                            sheet.choose(modelData.id, modelData.name)
                                    }
                                }
                            }

                            Text {
                                width: listColumn.width
                                height: sheet.rowHeight
                                visible: sheet.hasCloudRow
                                text: qsTr("A cloud model works alone")
                                color: Theme.ink2
                                font.pixelSize: Theme.fontBody
                                wrapMode: Text.WordWrap
                                verticalAlignment: Text.AlignVCenter
                            }

                            Text {
                                width: listColumn.width
                                height: sheet.rowHeight
                                visible: sheet.openProject > 0 && sheet.rows.length === 0
                                text: qsTr("No model: photos are not recognised")
                                color: Theme.ink2
                                font.pixelSize: Theme.fontBody
                                wrapMode: Text.WordWrap
                                verticalAlignment: Text.AlignVCenter
                            }

                            KListRow {
                                objectName: "packPickerProjectPage"
                                width: listColumn.width
                                visible: sheet.openProject > 0
                                text: qsTr("Open project page")
                                note: "›"
                                onClicked: {
                                    sheet.close()
                                    sheet.projectPageRequested()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
