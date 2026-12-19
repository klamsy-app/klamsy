import QtQuick 2.15
import QtQuick.Controls 2.15

// A CheckBox whose text wraps onto more lines instead of being cut off
CheckBox {
    id: box

    contentItem: Label {
        text: box.text
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere // a host or file name has no spaces
        verticalAlignment: Text.AlignVCenter
        leftPadding: box.indicator.width + box.spacing
    }
}
