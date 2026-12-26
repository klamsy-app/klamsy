import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl

// primary | outline | tonal | icon — 48 dp minimum tap target (Main.dc.html).
// An icon button has no fill; overPhoto switches text, icon and the tonal fill to the photo-chrome
// colours. A danger primary button is filled with the danger colour.
Button {
    id: control

    property string variant: "primary" // primary | outline | tonal | icon
    property url iconSource
    property bool danger: false
    property bool overPhoto: false
    readonly property color contentColor: {
        if (danger)
            return variant === "primary" ? Theme.inkOnDanger : Theme.dangerText
        if (variant === "primary")
            return Theme.inkOnPrimary
        if (variant === "outline")
            return Theme.primary
        return overPhoto ? Theme.photoInk : Theme.ink
    }

    flat: true
    focusPolicy: Qt.StrongFocus
    padding: variant === "icon" ? 0 : Theme.space3
    leftPadding: variant === "icon" ? 0 : Theme.space4
    rightPadding: variant === "icon" ? 0 : Theme.space4
    topPadding: 0
    bottomPadding: 0

    font.pixelSize: Theme.fontBody
    font.weight: variant === "tonal" ? Font.DemiBold : Font.ExtraBold

    implicitWidth: variant === "icon" ? Theme.tapTarget
                                      : Math.max(Theme.tapTarget, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: Theme.tapTarget
    opacity: enabled ? 1 : 0.4

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: Math.max(label.implicitHeight, 24)
        Row {
            id: row
            anchors.centerIn: parent
            spacing: Theme.space2
            IconImage {
                id: glyph
                visible: control.iconSource.toString() !== ""
                anchors.verticalCenter: parent.verticalCenter
                source: control.iconSource
                sourceSize.width: 24
                sourceSize.height: 24
                color: control.contentColor
            }
            Text {
                id: label
                visible: control.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: control.text
                color: control.contentColor
                font: control.font
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    background: Rectangle {
        radius: control.variant === "icon" ? height / 2 : Theme.radiusControl
        border.width: control.variant === "outline" ? 2 : 0
        border.color: control.danger ? Theme.dangerText : Theme.primary
        color: {
            if (control.variant === "primary")
                return control.danger ? Theme.danger : Theme.primary
            if (control.variant === "tonal")
                return control.overPhoto ? Theme.photoSurface : Theme.surface2
            return "transparent"
        }
        opacity: control.pressed ? 0.85 : 1

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: control.contentColor
            opacity: control.pressed ? 0.16 : (control.visualFocus ? 0.08 : 0)
        }
    }
}
