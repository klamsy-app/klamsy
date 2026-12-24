import QtQuick
import "../../../qml"

// The selected box on a zoomed photo: the outline, the knobs, the label and the checkmark keep
// their size on the screen, and the photo shows through the box.
Item {
    id: frame
    width: 412
    height: 915

    property int step: 0
    // Up to the maximum zoom of the photo (zoomSlider in Main.qml)
    readonly property var zooms: [1, 3, 6.5, 7.777]
    readonly property real zoom: zooms[step]

    readonly property real boxSide: 240 // on the screen, whatever the zoom
    readonly property real boxLeft: 80
    readonly property real boxTop: 300
    readonly property real strokePx: 3
    readonly property real knobPx: 22
    readonly property real labelPx: 22
    readonly property real checkmarkPx: 26.4
    readonly property color photoColor: "#c0b080"

    Rectangle {
        anchors.fill: parent
        color: frame.photoColor
    }

    Item {
        id: photo
        width: frame.width
        height: frame.height
        scale: frame.zoom
        transformOrigin: Item.TopLeft

        ResizableRectangle {
            id: box
            x: frame.boxLeft / frame.zoom
            y: frame.boxTop / frame.zoom
            width: frame.boxSide / frame.zoom
            height: frame.boxSide / frame.zoom
            mainImageScale: frame.zoom
            mainImageWidth: photo.width
            mainImageHeight: photo.height
            scaledImageWidth: photo.width
            scaledImageHeight: photo.height
            predictionClass: "0"
            classChosen: true
            names: ({ "0": "apple" })
        }
    }

    function part(name) {
        for (let i = 0; i < box.children.length; ++i) {
            if (box.children[i].objectName === name)
                return box.children[i]
        }
        return null
    }

    function onScreen(item) {
        return item.mapToItem(frame, 0, 0, item.width, item.height)
    }

    function problems() {
        const out = []
        const tolerance = 0.5
        const label = part("editClassLabel")
        const checkmark = part("editConfirmButton")
        if (!label || !checkmark)
            return ["the label or the checkmark is missing"]

        const pill = onScreen(label)
        if (Math.abs(pill.height - labelPx) > tolerance)
            out.push("label height on the screen: " + pill.height + " expected " + labelPx)
        if (Math.abs(pill.x - boxLeft) > tolerance || pill.y + pill.height > boxTop)
            out.push("label is not above the left corner: " + pill)
        const text = onScreen(label.children[0])
        if (text.x < pill.x || text.x + text.width > pill.x + pill.width
                || text.y < pill.y || text.y + text.height > pill.y + pill.height)
            out.push("label text " + text + " is outside its pill " + pill)
        const textPx = label.children[0].font.pixelSize * text.height / label.children[0].height
        if (Math.abs(textPx - Theme.fontCaption) > tolerance)
            out.push("label text size on the screen: " + textPx + " expected " + Theme.fontCaption)

        const mark = onScreen(checkmark)
        if (!checkmark.visible)
            out.push("checkmark is hidden on a large box")
        if (Math.abs(mark.width - checkmarkPx) > tolerance || Math.abs(mark.height - checkmarkPx) > tolerance)
            out.push("checkmark size on the screen: " + mark + " expected " + checkmarkPx)
        if (mark.x < boxLeft + boxSide / 2 || mark.x + mark.width > boxLeft + boxSide
                || mark.y < boxTop || mark.y + mark.height > boxTop + boxSide / 2)
            out.push("checkmark is not in the top right corner: " + mark)
        const cross = part("editRemoveButton")
        if (!cross || !cross.visible)
            out.push("the remove cross is missing on a large box")
        else {
            const across = onScreen(cross)
            if (across.x + across.width > boxLeft + boxSide / 2 || across.y < boxTop + boxSide / 2)
                out.push("remove cross is not in the bottom left corner: " + across)
        }
        return out
    }

    // Read by tst_uilayout from the window's picture.
    function pixelChecks() {
        const right = boxLeft + boxSide
        const bottom = boxTop + boxSide
        const middle = strokePx / 2
        const inside = strokePx + 2
        const quarter = boxSide / 4 // between two knobs
        const ring = knobPx / 2 - middle
        const label = onScreen(part("editClassLabel"))
        const checkmark = onScreen(part("editConfirmButton"))
        const line = box.classColor
        return [
            { what: "centre of the box", x: boxLeft + boxSide / 2, y: boxTop + boxSide / 2, color: photoColor },
            { what: "top line", x: boxLeft + quarter, y: boxTop + middle, color: line },
            { what: "bottom line", x: boxLeft + quarter, y: bottom - middle, color: line },
            { what: "left line", x: boxLeft + middle, y: boxTop + quarter, color: line },
            { what: "right line", x: right - middle, y: bottom - quarter, color: line },
            { what: "under the top line", x: boxLeft + quarter, y: boxTop + inside, color: photoColor },
            { what: "beside the left line", x: boxLeft + inside, y: boxTop + quarter, color: photoColor },
            { what: "corner knob", x: boxLeft, y: boxTop, color: Theme.background },
            { what: "corner knob outline", x: boxLeft - ring, y: boxTop, color: line },
            { what: "side knob", x: right, y: boxTop + boxSide / 2, color: Theme.background },
            { what: "side knob outline", x: right + ring, y: boxTop + boxSide / 2, color: line },
            { what: "label", x: label.x + 4, y: label.y + label.height / 2, color: line },
            // Above the drawn tick, inside the button
            { what: "checkmark", x: checkmark.x + checkmark.width / 2, y: checkmark.y + checkmark.height / 5,
              color: Theme.primary }
        ]
    }
}
