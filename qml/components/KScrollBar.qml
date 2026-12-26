import "../.."
import ".."
import QtQuick
import QtQuick.Templates as T

// A thin bar that is there only while the list moves or the bar is held
T.ScrollBar {
    id: bar

    // For a bar that stands beside its Flickable rather than being attached to it
    property bool moving: false
    readonly property int thickness: 4
    readonly property int touchWidth: 12
    // What the content beside the bar leaves free at its right, so that the bar never lies on it
    readonly property int strip: touchWidth
    readonly property int fadeDelay: 600
    readonly property int fadeTime: 300

    implicitWidth: touchWidth
    implicitHeight: touchWidth
    padding: (touchWidth - thickness) / 2
    minimumSize: orientation === Qt.Vertical ? touchWidth * 3 / Math.max(height, 1) : 0.1
    visible: policy !== T.ScrollBar.AlwaysOff

    contentItem: Rectangle {
        implicitWidth: bar.thickness
        implicitHeight: bar.thickness
        radius: bar.thickness / 2
        color: Theme.ink2
        opacity: 0

        states: State {
            name: "shown"
            when: bar.size < 1 && (bar.active || bar.pressed || bar.moving)
            PropertyChanges { bar.contentItem.opacity: 0.6 }
        }
        transitions: Transition {
            from: "shown"
            SequentialAnimation {
                PauseAnimation { duration: bar.fadeDelay }
                NumberAnimation { property: "opacity"; duration: bar.fadeTime }
            }
        }
    }
}
