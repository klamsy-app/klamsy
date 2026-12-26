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
    readonly property int columns: 3
    readonly property int insetTop: typeof systemBarsInsets !== "undefined" && systemBarsInsets ? systemBarsInsets.top : 0
    readonly property int insetBottom: typeof systemBarsInsets !== "undefined" && systemBarsInsets ? systemBarsInsets.bottom : 0

    signal photoChosen(string path, int filter)

    modal: true
    focus: true
    padding: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    closePolicy: Popup.CloseOnEscape

    function show(shownFilter) {
        filter = shownFilter || 0
        reload()
        open()
        list.positionViewAtBeginning()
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

    contentItem: ColumnLayout {
        spacing: Theme.space3

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: page.insetTop + Theme.space2
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space4
            spacing: Theme.space2

            KButton {
                objectName: "allPhotosBack"
                variant: "icon"
                iconSource: "qrc:/icons/material/left.svg"
                Accessible.name: qsTr("Back")
                onClicked: page.close()
            }
            Column {
                Layout.fillWidth: true
                Label {
                    width: parent.width
                    text: qsTr("All photos")
                    color: Theme.ink
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    text: page.projectName
                    color: Theme.ink2
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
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
            Layout.rightMargin: Theme.space4
            Layout.bottomMargin: page.insetBottom
            clip: true
            spacing: Theme.space2
            boundsBehavior: Flickable.StopAtBounds
            model: page.rows
            ScrollBar.vertical: KScrollBar {}

            readonly property real cell: (width - Theme.space2 * (page.columns - 1)) / page.columns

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
                            onClicked: page.photoChosen(modelData.path, page.filter)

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
                                anchors.fill: parent
                                color: "transparent"
                                border.width: tile.modelData.path === page.currentPath ? 3 : 0
                                border.color: Theme.bracket
                            }
                            Rectangle {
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
    }
}
