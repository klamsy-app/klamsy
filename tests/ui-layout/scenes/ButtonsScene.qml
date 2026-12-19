import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// The row of buttons under the photo in Main.qml, whose size follows the window
Item {
    id: frame
    readonly property real wantedShare: 0.15

    // The big round buttons must be about the same size on a tall and on a wide screen,
    // and big enough to tap
    function problems() {
        const out = []
        const side = Math.min(width, height)
        const minTap = 40
        if (openFeatureButton.width > side * 0.2)
            out.push("the open button is " + Math.round(openFeatureButton.width) + " wide on a window whose short side is "
                     + Math.round(side))
        if (openFeatureButton.width < minTap)
            out.push("the open button is smaller than " + minTap + ": " + Math.round(openFeatureButton.width))
        if (openFeatureButton.height > height * 0.3)
            out.push("the open button takes " + Math.round(100 * openFeatureButton.height / height) + "% of the height")
        return out
    }

    RowLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        OpenFileButton { id: openFeatureButton }
        Item { Layout.fillWidth: true }
    }
}
