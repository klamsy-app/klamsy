import "../.."
import ".."
import "../components"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import AppTypes 1.0

// Class list for "What is it?": yellow bracket frame, rows ≥ 48 dp, tap chooses a class.
Frame {
    id: root
    property alias currentIndex: listView.currentIndex
    property alias model: listView.model
    property alias listView: listView
    property var namesMap: ({})
    property string filterText: ""
    signal classChosen(int classId)

    clip: true
    Layout.fillWidth: true
    Layout.fillHeight: true
    padding: 0
    leftPadding: 0
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0

    background: Rectangle {
        color: "transparent"
        border.color: Theme.bracket
        radius: 2
    }

    function rowMatchesFilter(name, classId) {
        const needle = (filterText || "").trim().toLowerCase()
        if (needle.length === 0)
            return true
        if (String(name).toLowerCase().indexOf(needle) >= 0)
            return true
        return String(classId).indexOf(needle) >= 0
    }

    ListView {
        id: listView
        objectName: "classListView"
        anchors.fill: parent
        anchors.margins: Theme.space2
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: -1
        highlightMoveDuration: 80

        model: ClassListModel {
            names: root.namesMap
        }

        delegate: Item {
            id: row
            // model.name / model.class come from ClassListModel roleNames.
            readonly property string rowName: model.name
            readonly property int classId: model.class

            width: ListView.view ? ListView.view.width : 0
            height: visible ? Theme.tapTarget : 0
            visible: root.rowMatchesFilter(rowName, classId)
            property bool isCurrent: listView.currentIndex === index

            Rectangle {
                anchors.fill: parent
                color: row.isCurrent ? Theme.primary : "transparent"
                opacity: row.isCurrent ? 0.18 : 0
                radius: Theme.radiusSmall
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.space2
                anchors.rightMargin: Theme.space2
                spacing: Theme.space3

                Rectangle {
                    width: Theme.space5
                    height: Theme.space5
                    radius: 2
                    color: Theme.background
                    border.color: Theme.outline
                    border.width: 1
                    Layout.alignment: Qt.AlignVCenter
                    Text {
                        anchors.centerIn: parent
                        color: Theme.ink
                        text: (index + 1) + "."
                        font.pixelSize: Theme.fontCaption
                    }
                }
                Text {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    color: Theme.ink
                    text: row.rowName
                    textFormat: Text.PlainText
                    font.pixelSize: Theme.fontBody
                    font.weight: row.isCurrent ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                }
                MarkIcon {
                    visible: row.isCurrent
                    color: Theme.primary
                    Layout.preferredWidth: Theme.fontTitle
                    Layout.preferredHeight: Theme.fontTitle
                    Layout.alignment: Qt.AlignVCenter
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    listView.currentIndex = index
                    root.classChosen(row.classId)
                }
            }
        }

        highlight: null
    }
}
