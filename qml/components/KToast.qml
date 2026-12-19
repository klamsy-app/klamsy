import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Dark toast with optional action link (Main.dc.html)
Rectangle {
    id: root

    property alias text: message.text
    property string actionText: ""
    property int durationMs: 4000

    signal actionClicked()
    signal dismissed()

    radius: Theme.radiusControl
    color: Theme.ink
    implicitHeight: Math.max(Theme.tapTarget, row.implicitHeight + Theme.space3 * 2)
    implicitWidth: 320
    opacity: 0
    visible: opacity > 0

    function show(messageText, action) {
        message.text = messageText || ""
        actionText = action || ""
        opacity = 1
        if (durationMs > 0)
            hideTimer.restart()
    }

    function hide() {
        hideTimer.stop()
        opacity = 0
        dismissed()
    }

    Behavior on opacity { NumberAnimation { duration: 160 } }

    Timer {
        id: hideTimer
        interval: root.durationMs
        onTriggered: root.hide()
    }

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        Text {
            id: message
            Layout.fillWidth: true
            color: Theme.surface2
            font.pixelSize: Theme.fontLabel
            wrapMode: Text.WordWrap
        }

        AbstractButton {
            id: actionButton
            visible: root.actionText !== ""
            focusPolicy: Qt.StrongFocus
            onClicked: root.actionClicked()
            contentItem: Text {
                text: root.actionText
                color: Theme.bracket
                font.pixelSize: Theme.fontLabel
                font.weight: Font.ExtraBold
            }
            background: Item {}
            opacity: pressed ? 0.7 : 1
        }
    }
}
