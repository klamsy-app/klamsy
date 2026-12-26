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

    // The Back key is taken here: left to the window, it may send the app to the background
    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape) {
            event.accepted = true
            close()
        }
    }

    // What is chosen, under the name of what it is; a tap unfolds the choices
    component DropDownHeader: AbstractButton {
        id: header
        property string caption
        property string value
        property bool unfolded: false
        // The caption is a link to its page; the rest of the row unfolds the list
        signal captionTapped()
        implicitHeight: implicitContentHeight + topPadding + bottomPadding
        Accessible.name: caption + ", " + value
        contentItem: RowLayout {
            spacing: Theme.space2
            Column {
                Layout.fillWidth: true
                AbstractButton {
                    objectName: header.objectName + "Link"
                    implicitWidth: Math.max(Theme.tapTarget, contentItem.implicitWidth)
                    implicitHeight: Theme.tapTarget
                    padding: 0
                    Accessible.role: Accessible.Link
                    Accessible.name: header.caption
                    onClicked: header.captionTapped()
                    contentItem: Text {
                        text: header.caption
                        color: Theme.ink2
                        font.pixelSize: Theme.fontCaption
                        font.underline: true
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Text {
                    width: parent.width
                    text: value
                    textFormat: Text.PlainText
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.Bold
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                }
            }
            IconImage {
                source: "qrc:/icons/material/expand_more.svg"
                sourceSize.width: 24
                sourceSize.height: 24
                color: Theme.ink2
                rotation: unfolded ? 180 : 0
            }
        }
    }

    // The choices of one drop-down, set apart from the other
    component DropDownList: Rectangle {
        default property alias rows: inner.data
        implicitHeight: inner.implicitHeight
        radius: Theme.radiusSmall
        color: Theme.surface
        Column {
            id: inner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: Theme.space3
            anchors.rightMargin: Theme.space1
        }
    }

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
    property int openRotation: 0
    property var anchorItem: null
    // Captured host-space AABB of the anchor at open (survives anchor teardown).
    property real anchorX: 0
    property real anchorY: 0
    property real anchorW: 0
    property real anchorH: 0
    property bool hasAnchor: false

    readonly property bool opened: overlayOpen

    // Two drop-downs, one unfolded at a time; both folded each time the panel opens
    property bool projectsUnfolded: false
    property bool modelsUnfolded: false
    readonly property var otherChoices: openProject > 0 && overlayOpen && projectsUnfolded
                                        ? dataController.ownProjects() : []

    signal projectChosen(int projectId)
    signal projectsRequested()
    signal modelsRequested()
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
            return qsTr("No model")
        if (on.length === 1)
            return on[0].name
        return on.length === rows.length ? qsTr("All models (%1)").arg(on.length)
                                         : qsTr("%1 of %2 models").arg(on.length).arg(rows.length)
    }
    function toggle(packId) {
        if (dataController.projectLocked) {
            close()
            refusedWhileSending()
            return
        }
        dataController.setModelOfProject(openProject, packId, ticked.indexOf(packId) < 0)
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
        return panelTopPad + listColumn.implicitHeight + panelBottomPad
    }

    // Visual AABB of the drop-down in host coordinates.
    function visualRect() {
        return Qt.rect(visualBox.x, visualBox.y, visualBox.width, visualBox.height)
    }

    function findRow(objectName, within) {
        const item = within || listColumn
        for (let i = 0; item && i < item.children.length; ++i) {
            const child = item.children[i]
            if (child.objectName === objectName)
                return child
            const nested = findRow(objectName, child)
            if (nested)
                return nested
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
        modelsUnfolded = false
        overlayOpen = true
        forceActiveFocus()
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

                Item {
                    id: bodyColumn
                    anchors.fill: parent
                    anchors.leftMargin: sheet.panelPad
                    anchors.rightMargin: sheet.panelPad
                    anchors.topMargin: sheet.panelTopPad
                    anchors.bottomMargin: sheet.panelBottomPad
                    Flickable {
                        id: listFlick
                        anchors.fill: parent
                        clip: true
                        contentWidth: width
                        contentHeight: listColumn.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentHeight > height + 1
                        ScrollBar.vertical: KScrollBar {
                            id: panelBar
                            policy: listFlick.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                        }

                        Column {
                            id: listColumn
                            width: listFlick.width - panelBar.strip
                            spacing: Theme.space2
                            // The panel is as tall as what it holds, up to the edge of the screen
                            onImplicitHeightChanged: if (sheet.overlayOpen) Qt.callLater(sheet.layoutPanel)

                            Text {
                                width: listColumn.width
                                height: sheet.titleLineHeight
                                visible: sheet.openProject === 0
                                text: sheet.title
                                textFormat: Text.PlainText
                                color: Theme.ink
                                font.pixelSize: Theme.fontTitle
                                font.weight: Font.ExtraBold
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }

                            DropDownHeader {
                                objectName: "packPickerTitle"
                                width: listColumn.width
                                visible: sheet.openProject > 0
                                caption: qsTr("Project")
                                value: sheet.title
                                unfolded: sheet.projectsUnfolded
                                onCaptionTapped: {
                                    const panel = sheet
                                    panel.close()
                                    panel.projectsRequested()
                                }
                                onClicked: {
                                    sheet.modelsUnfolded = false
                                    sheet.projectsUnfolded = !sheet.projectsUnfolded
                                }
                            }

                            DropDownList {
                                visible: sheet.otherChoices.length > 0
                                width: listColumn.width

                                Repeater {
                                    model: sheet.otherChoices
                                    KListRow {
                                        required property var modelData
                                        objectName: "packPickerProject"
                                        width: parent.width
                                        text: modelData.name
                                        note: qsTr("Photos: %1").arg(modelData.photos || 0)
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
                            }

                            Rectangle {
                                width: listColumn.width
                                height: 1
                                visible: sheet.openProject > 0
                                color: Theme.outline
                            }

                            DropDownHeader {
                                objectName: "packPickerModel"
                                width: listColumn.width
                                visible: sheet.openProject > 0 && sheet.rows.length > 0
                                caption: qsTr("Model")
                                value: sheet.tickedLabel
                                unfolded: sheet.modelsUnfolded
                                onCaptionTapped: {
                                    const panel = sheet
                                    panel.close()
                                    panel.modelsRequested()
                                }
                                onClicked: {
                                    sheet.projectsUnfolded = false
                                    sheet.modelsUnfolded = !sheet.modelsUnfolded
                                }
                            }

                            Text {
                                objectName: "packPickerNoModel"
                                width: listColumn.width
                                height: sheet.rowHeight
                                visible: sheet.openProject > 0 && sheet.rows.length === 0
                                text: qsTr("No model: photos are not recognised")
                                color: Theme.ink2
                                font.pixelSize: Theme.fontBody
                                wrapMode: Text.WordWrap
                                verticalAlignment: Text.AlignVCenter
                            }

                            DropDownList {
                                id: modelList
                                width: listColumn.width
                                visible: sheet.openProject === 0 || (sheet.modelsUnfolded && sheet.rows.length > 0)

                                Column {
                                    id: modelRows
                                    width: parent.width

                                KListRow {
                                    objectName: "packPickerAll"
                                    boxed: sheet.openProject > 0
                                    width: modelRows.width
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
                                        boxed: sheet.openProject > 0
                                        width: modelRows.width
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
                                        width: modelRows.width
                                        height: sheet.rowHeight
                                        visible: sheet.hasCloudRow
                                        text: qsTr("A cloud model works alone")
                                        color: Theme.ink2
                                        font.pixelSize: Theme.fontBody
                                        wrapMode: Text.WordWrap
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
