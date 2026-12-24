import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: rootObject
    property var lastSelectedPrediction: null
    property int indexInAnnotations: -1
    property real widthScaleFactor: 1.0
    property real heightScaleFactor: 1.0
    property var names: ({})
    property var pack: ({}) // the photo's model pack, as PackManager::packInfo()
    property Image mainImage
    // True while another box is being edited (selectedRectangle != null)
    property bool dimmed: false
    // When false, the label shows the class name without the confidence percent.
    property bool showConfidence: true

    readonly property int labelFontPx: Theme.fontCaption
    readonly property int labelPaddingPx: 8
    readonly property int labelHeightPx: 22
    readonly property int labelRadiusPx: Theme.radiusSmall
    readonly property int infoButtonPx: 20
    readonly property int infoFontPx: 13
    readonly property int gapPx: 4
    readonly property int boxBorderPx: 3
    readonly property int haloPx: 1
    readonly property real unscale: 1 / mainImage.scale
    readonly property real selectedOpacity: 0.6

    property real scaledImageWidth: mainImage.paintedWidth
    property real scaledImageHeight: mainImage.paintedHeight

    readonly property color classColor: Theme.detectionColor(lastSelectedPrediction.class)
    readonly property bool dashed: Theme.detectionDashed(lastSelectedPrediction.class)

    readonly property real photoLeft: (mainImage.width - scaledImageWidth) / 2
    readonly property real photoTop: (mainImage.height - scaledImageHeight) / 2
    readonly property real photoRight: photoLeft + scaledImageWidth
    readonly property real photoBottom: photoTop + scaledImageHeight

    // above | below | inside — flips when the preferred place would leave the photo
    readonly property string labelPlacement: {
        const boxY = rectangle.y
        const boxH = rectangle.height
        const labelH = label.height * rootObject.unscale
        const aboveY = boxY - labelH
        if (aboveY >= rootObject.photoTop)
            return "above"
        const belowY = boxY + boxH
        if (belowY + labelH <= rootObject.photoBottom)
            return "below"
        return "inside"
    }

    function labelYForPlacement() {
        const boxY = rectangle.y
        const boxH = rectangle.height
        const labelH = label.height * rootObject.unscale
        if (labelPlacement === "above")
            return boxY - labelH
        if (labelPlacement === "below")
            return boxY + boxH
        return boxY + Theme.space1 * rootObject.unscale
    }

    function labelXClamped() {
        const raw = rectangle.x
        const w = label.width * rootObject.unscale
        const maxX = rootObject.photoRight - w
        return Math.max(rootObject.photoLeft, Math.min(raw, maxX))
    }

    // annotationIndex stays in the annotations list while the resizable overlay edits it.
    signal createResizableRectangle(var rectangleX, var rectangleY, var rectangleW, var rectangleH,
                                    var classId, int annotationIndex, bool openClassEditor)

    function beginEdit(openClassEditor) {
        createResizableRectangle(rectangle.x, rectangle.y, rectangle.width, rectangle.height,
                                 lastSelectedPrediction.class, indexInAnnotations, openClassEditor)
        // Visual only: the prediction stays in annotations / DB until an explicit delete.
        rootObject.destroy()
    }

    opacity: dimmed ? selectedOpacity : 1.0

    Rectangle {
        id: label
        objectName: "predictionClassLabel"
        parent: mainImage
        x: rootObject.labelXClamped()
        y: rootObject.labelYForPlacement()
        scale: rootObject.unscale
        transformOrigin: Item.TopLeft
        // Below the draw gesture layer; Main routes label taps after tap-vs-drag.
        z: 1
        property int annotationIndex: rootObject.indexInAnnotations

        readonly property string className: {
            const id = lastSelectedPrediction.class
            // names are the project's; a pack label is found by the model's number
            const mapped = names[id]
            if (mapped !== undefined && mapped !== null && mapped !== "")
                return mapped
            const fromPack = pack.labels && pack.labels[id] ? pack.labels[id].name : ""
            return fromPack || "#" + id
        }
        width: text.implicitWidth + 2 * rootObject.labelPaddingPx
        height: rootObject.labelHeightPx

        color: rootObject.classColor
        radius: rootObject.labelRadiusPx
        border.width: rootObject.haloPx
        border.color: Theme.detectionHalo

        Text {
            id: text
            anchors.centerIn: parent
            text: {
                const name = label.className
                if (!rootObject.showConfidence)
                    return name
                return name + " (" + Math.round(lastSelectedPrediction.confidence * 100) + "%)"
            }
            textFormat: Text.PlainText
            color: Theme.detectionLabelInk
            font.pixelSize: rootObject.labelFontPx
            font.weight: Font.Bold
        }

        MouseArea {
            anchors.fill: parent
            // Draw / select layer (z 50) owns tap-vs-drag; keep these for fallback only.
            enabled: !rootObject.dimmed
            onClicked: rootObject.beginEdit(true)
        }
    }

    Rectangle {
        id: referenceButton
        parent: mainImage
        visible: infoUrl !== ""
        readonly property string infoUrl: {
            const labelInfo = pack.labels ? pack.labels[lastSelectedPrediction.class] : undefined;
            return (labelInfo && labelInfo.infoUrl) ? labelInfo.infoUrl : (pack.infoUrl || "");
        }
        x: label.x + (label.width + rootObject.gapPx) * rootObject.unscale
        y: label.y
        scale: rootObject.unscale
        transformOrigin: Item.TopLeft
        width: rootObject.infoButtonPx
        height: width
        radius: width / 2
        color: Theme.primary

        Text {
            anchors.centerIn: parent
            text: "i"
            color: Theme.inkOnPrimary
            font.bold: true
            font.pixelSize: rootObject.infoFontPx
        }

        MouseArea {
            anchors.fill: parent
            onClicked: Qt.openUrlExternally(referenceButton.infoUrl)
        }
    }

    Rectangle {
        id: rectangle
        objectName: "predictionStroke"
        parent: mainImage

        x: lastSelectedPrediction.x * widthScaleFactor + (mainImage.width - scaledImageWidth) / 2 - lastSelectedPrediction.width * widthScaleFactor / 2
        y: lastSelectedPrediction.y * heightScaleFactor + (mainImage.height - scaledImageHeight) / 2 - lastSelectedPrediction.height * heightScaleFactor / 2
        width: lastSelectedPrediction.width * widthScaleFactor
        height: lastSelectedPrediction.height * heightScaleFactor

        color: "transparent"

        // Outer halo, stroke, inner halo — strips so zoom never collapses the line
        readonly property real outer: (rootObject.boxBorderPx + rootObject.haloPx) * rootObject.unscale
        readonly property real stroke: rootObject.boxBorderPx * rootObject.unscale
        readonly property real inner: rootObject.haloPx * rootObject.unscale

        // Outer dark halo
        Rectangle { color: Theme.detectionHalo; width: parent.width + 2 * parent.outer; height: parent.outer; x: -parent.outer; y: -parent.outer }
        Rectangle { color: Theme.detectionHalo; width: parent.width + 2 * parent.outer; height: parent.outer; x: -parent.outer; y: parent.height }
        Rectangle { color: Theme.detectionHalo; width: parent.outer; height: parent.height; x: -parent.outer; y: 0 }
        Rectangle { color: Theme.detectionHalo; width: parent.outer; height: parent.height; x: parent.width; y: 0 }

        // Class-colour stroke (solid). Dashed classes draw a second patterned pass via Canvas.
        Rectangle { color: rootObject.classColor; width: parent.width; height: parent.stroke; visible: !rootObject.dashed }
        Rectangle { color: rootObject.classColor; width: parent.width; height: parent.stroke; y: parent.height - height; visible: !rootObject.dashed }
        Rectangle { color: rootObject.classColor; width: parent.stroke; height: parent.height; visible: !rootObject.dashed }
        Rectangle { color: rootObject.classColor; width: parent.stroke; height: parent.height; x: parent.width - width; visible: !rootObject.dashed }

        Canvas {
            id: dashStroke
            anchors.fill: parent
            visible: rootObject.dashed
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const w = rootObject.boxBorderPx * rootObject.unscale
                ctx.strokeStyle = rootObject.classColor
                ctx.lineWidth = w
                ctx.setLineDash([6 * rootObject.unscale, 4 * rootObject.unscale])
                ctx.strokeRect(w / 2, w / 2, width - w, height - w)
            }
            onVisibleChanged: if (visible) requestPaint()
            Connections {
                target: rectangle
                function onWidthChanged() { dashStroke.requestPaint() }
                function onHeightChanged() { dashStroke.requestPaint() }
            }
        }

        // Inner dark halo
        Rectangle { color: Theme.detectionHalo; width: parent.width - 2 * parent.stroke; height: parent.inner; x: parent.stroke; y: parent.stroke }
        Rectangle { color: Theme.detectionHalo; width: parent.width - 2 * parent.stroke; height: parent.inner; x: parent.stroke; y: parent.height - parent.stroke - height }
        Rectangle { color: Theme.detectionHalo; width: parent.inner; height: parent.height - 2 * parent.stroke; x: parent.stroke; y: parent.stroke }
        Rectangle { color: Theme.detectionHalo; width: parent.inner; height: parent.height - 2 * parent.stroke; x: parent.width - parent.stroke - width; y: parent.stroke }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            enabled: !rootObject.dimmed
            onClicked: rootObject.beginEdit(false)
        }
    }
}
