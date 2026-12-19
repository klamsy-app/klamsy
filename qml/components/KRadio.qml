import "../.."
import ".."
import QtQuick
import QtQuick.Controls

// Radio whose circle is drawn here. Material's indicator stays uncreated on the software
// renderer, so a stock RadioButton paints no circle and can report height 0.
RadioButton {
    id: control

    readonly property int markSize: 20
    readonly property int dotSize: 10

    // Grow past the tap target when the label wraps.
    implicitHeight: Math.max(Theme.tapTarget,
                             (contentItem ? contentItem.implicitHeight : 0)
                             + topPadding + bottomPadding)

    indicator: Rectangle {
        implicitWidth: control.markSize
        implicitHeight: control.markSize
        x: control.leftPadding
        y: (control.height - height) / 2
        radius: width / 2
        color: "transparent"
        border.width: 2
        border.color: control.enabled ? Theme.ink : Theme.ink2
        Rectangle {
            anchors.centerIn: parent
            width: control.dotSize
            height: control.dotSize
            radius: width / 2
            color: Theme.primary
            visible: control.checked
        }
    }

    contentItem: Label {
        text: control.text
        color: Theme.ink
        textFormat: Text.PlainText
        // A word wider than the space breaks instead of running under the controls beside it.
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        verticalAlignment: Text.AlignVCenter
        leftPadding: control.markSize + control.spacing
    }
}
