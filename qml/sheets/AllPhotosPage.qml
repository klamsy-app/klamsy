import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// All photos of the open project: filters, then the days with their photos in rows. Only the
// rows on screen ask the database for their photos and load them.
Popup {
    id: page
    objectName: "allPhotosPage"

    property string projectName: ""
    // The photo open in the main view, which is outlined
    property string currentPath: ""
    property int filter: 0
    property var counts: [0, 0, 0, 0]
    property var rows: []
    // Three on a phone held upright, more where there is room
    readonly property int columns: Math.max(3, Math.floor(width / 130))
    onColumnsChanged: if (opened) reload()
    readonly property int insetTop: typeof systemBarsInsets !== "undefined" && systemBarsInsets ? systemBarsInsets.top : 0
    readonly property int insetBottom: typeof systemBarsInsets !== "undefined" && systemBarsInsets ? systemBarsInsets.bottom : 0

    property bool selecting: false
    property var ticked: ({}) // path -> true
    readonly property var tickedPaths: Object.keys(ticked)
    property bool canCopy: false

    signal photoChosen(string path, int filter)
    signal copyRequested(var paths)
    signal sendRequested(var paths)
    signal removeRequested(var paths)

    modal: true
    focus: true
    padding: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    closePolicy: Popup.CloseOnEscape

    function show(shownFilter) {
        filter = shownFilter || 0
        stopSelecting()
        canCopy = dataController.ownProjects().length > 1
        reload()
        open()
        list.positionViewAtBeginning()
    }

    function toggle(path) {
        const next = Object.assign({}, ticked)
        if (next[path])
            delete next[path]
        else
            next[path] = true
        ticked = next
    }

    // Everything the filter lists, on screen or not
    function selectAll() {
        const next = {}
        for (const path of dataController.photosOfFilter(filter))
            next[path] = true
        ticked = next
    }

    function stopSelecting() {
        selecting = false
        ticked = ({})
    }

    function goBack() {
        if (selecting)
            stopSelecting()
        else
            close()
    }

    function act(request) {
        const paths = tickedPaths
        close()
        request(paths)
    }

    function reload() {
        counts = dataController.photoFilterCounts()
        const next = []
        for (const entry of dataController.photoDays(filter)) {
            next.push({ title: dayTitle(entry.day), day: "", offset: 0 })
            for (let offset = 0; offset < entry.count; offset += columns)
                next.push({ title: "", day: entry.day, offset: offset })
        }
        rows = next
    }

    function dayTitle(day) {
        const now = new Date()
        if (day === Qt.formatDate(now, "yyyy-MM-dd"))
            return qsTr("Today")
        now.setDate(now.getDate() - 1)
        if (day === Qt.formatDate(now, "yyyy-MM-dd"))
            return qsTr("Yesterday")
        const parts = day.split("-")
        if (parts.length !== 3)
            return ""
        const date = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
        return date.toLocaleDateString(Qt.locale(),
                                       Number(parts[0]) === new Date().getFullYear() ? "d MMMM" : "d MMMM yyyy")
    }

    background: Rectangle { color: Theme.background }

    onOpened: contentItem.forceActiveFocus()
    contentItem: ColumnLayout {
        spacing: Theme.space3
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape) {
                event.accepted = true
                page.goBack()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: page.insetTop + Theme.space4 + Theme.space3
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4
            spacing: Theme.space2

            KButton {
                objectName: "allPhotosBack"
                variant: "icon"
                iconSource: page.selecting ? "qrc:/icons/material/close.svg" : "qrc:/icons/material/arrow_back.svg"
                Accessible.name: page.selecting ? qsTr("Stop selecting") : qsTr("Back")
                onClicked: page.goBack()
            }
            Column {
                Layout.fillWidth: true
                Label {
                    width: parent.width
                    text: page.selecting ? qsTr("%1 selected").arg(page.tickedPaths.length) : qsTr("All photos")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    visible: !page.selecting
                    text: page.projectName
                    color: Theme.ink2
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
                }
            }
            KButton {
                objectName: "allPhotosSelect"
                variant: "tonal"
                text: page.selecting ? qsTr("Select all") : qsTr("Select")
                onClicked: {
                    if (page.selecting)
                        page.selectAll()
                    else
                        page.selecting = true
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4
            spacing: Theme.space2

            Repeater {
                model: [qsTr("All %1"), qsTr("No boxes %1"), qsTr("With boxes %1"), qsTr("Not sent %1")]
                delegate: KChip {
                    required property string modelData
                    required property int index
                    objectName: "allPhotosFilter"
                    text: modelData.arg(Number(page.counts[index] || 0).toLocaleString(Qt.locale(), "f", 0))
                    checkable: false
                    selected: page.filter === index
                    onClicked: {
                        page.filter = index
                        page.ticked = ({})
                        page.reload()
                        list.positionViewAtBeginning()
                    }
                }
            }
        }

        ListView {
            id: list
            objectName: "allPhotosList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4 - listBar.strip
            Layout.bottomMargin: page.selecting ? 0 : page.insetBottom
            clip: true
            spacing: Theme.space2
            boundsBehavior: Flickable.StopAtBounds
            model: page.rows
            ScrollBar.vertical: KScrollBar { id: listBar }

            readonly property real cell: (width - listBar.strip - Theme.space2 * (page.columns - 1)) / page.columns

            delegate: Item {
                id: line
                required property var modelData
                readonly property bool isTitle: modelData.day === "" && modelData.title !== ""
                // The controller is gone first when the app closes
                readonly property var photos: isTitle || !dataController ? []
                                                      : dataController.photosOfDay(page.filter, modelData.day,
                                                                                   modelData.offset, page.columns)
                width: list.width
                height: isTitle ? heading.implicitHeight + Theme.space2 : list.cell

                Label {
                    id: heading
                    visible: line.isTitle
                    anchors.bottom: parent.bottom
                    text: line.modelData.title
                    color: Theme.ink
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.Bold
                }

                Row {
                    spacing: Theme.space2
                    Repeater {
                        model: line.photos
                        delegate: AbstractButton {
                            id: tile
                            required property var modelData
                            objectName: "allPhotosTile"
                            width: list.cell
                            height: list.cell
                            focusPolicy: Qt.StrongFocus
                            Accessible.name: modelData.path.substring(modelData.path.lastIndexOf("/") + 1)
                            onClicked: {
                                if (page.selecting)
                                    page.toggle(modelData.path)
                                else
                                    page.photoChosen(modelData.path, page.filter)
                            }
                            onPressAndHold: {
                                page.selecting = true
                                page.toggle(modelData.path)
                            }

                            // The marks over the photo take z: 1, or the content item covers them
                            contentItem: Image {
                                source: tile.modelData.path
                                sourceSize.width: 2 * Math.ceil(list.cell)
                                fillMode: Image.PreserveAspectCrop
                                autoTransform: true
                                asynchronous: true
                                clip: true
                            }
                            background: Rectangle { color: Theme.surface }

                            Rectangle {
                                z: 1
                                anchors.fill: parent
                                color: "transparent"
                                border.width: tile.modelData.path === page.currentPath ? 3 : 0
                                border.color: Theme.bracket
                            }
                            Rectangle {
                                z: 1
                                visible: page.selecting
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.margins: Theme.space1
                                width: 24
                                height: 24
                                radius: Theme.radiusSmall
                                color: page.ticked[tile.modelData.path] ? Theme.primary : Theme.surface
                                border.width: 2
                                border.color: Theme.primary
                                // A tick drawn from two bars: the font has no such sign
                                Item {
                                    objectName: "tileTick"
                                    anchors.centerIn: parent
                                    anchors.verticalCenterOffset: -1
                                    visible: !!page.ticked[tile.modelData.path]
                                    width: 13
                                    height: 7
                                    rotation: -45
                                    Rectangle {
                                        width: 2
                                        height: parent.height
                                        color: Theme.inkOnPrimary
                                    }
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 2
                                        color: Theme.inkOnPrimary
                                    }
                                }
                            }
                            Rectangle {
                                z: 1
                                visible: tile.modelData.boxes > 0
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: Theme.space1
                                width: Math.max(height, count.implicitWidth + Theme.space2)
                                height: count.implicitHeight + Theme.space1
                                radius: Theme.radiusSmall
                                color: Theme.photoChrome
                                Label {
                                    id: count
                                    anchors.centerIn: parent
                                    text: tile.modelData.boxes
                                    color: Theme.photoInk
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            objectName: "allPhotosActions"
            visible: page.selecting
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4
            Layout.bottomMargin: page.insetBottom + Theme.space2
            spacing: Theme.space2

            KButton {
                objectName: "allPhotosCopy"
                Layout.fillWidth: true
                visible: page.canCopy
                variant: "tonal"
                enabled: page.tickedPaths.length > 0
                text: qsTr("Copy")
                onClicked: page.act(paths => page.copyRequested(paths))
            }
            KButton {
                objectName: "allPhotosSend"
                Layout.fillWidth: true
                visible: typeof AppFeatures !== "undefined" && !!AppFeatures && AppFeatures.sending
                variant: "tonal"
                enabled: page.tickedPaths.length > 0
                text: qsTr("Send")
                onClicked: page.act(paths => page.sendRequested(paths))
            }
            KButton {
                objectName: "allPhotosRemove"
                Layout.fillWidth: true
                variant: "primary"
                danger: true
                enabled: page.tickedPaths.length > 0
                text: qsTr("Remove")
                onClicked: page.act(paths => page.removeRequested(paths))
            }
        }
    }
}
