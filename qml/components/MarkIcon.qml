import QtQuick
import QtQuick.Shapes

// A tick, cross or pencil drawn as lines, so that no font has to have the character
Item {
    id: root
    property string mark: "check" // "check", "cross" or "pencil"
    property color color: "black"
    readonly property var strokes: ({
        check: [[[0.18, 0.55], [0.40, 0.76], [0.82, 0.28]]],
        cross: [[[0.24, 0.24], [0.76, 0.76]], [[0.76, 0.24], [0.24, 0.76]]],
        pencil: [[[0.20, 0.80], [0.26, 0.60], [0.66, 0.20], [0.80, 0.34], [0.40, 0.74], [0.20, 0.80]]]
    })

    implicitWidth: 24
    implicitHeight: 24

    // A shape sizes itself from its lines, which here follow the size: it fills an item instead
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: root.color
            strokeWidth: Math.max(2, Math.min(root.width, root.height) * 0.12)
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathMultiline {
                paths: (root.strokes[root.mark] || []).map(
                           line => line.map(at => Qt.point(at[0] * root.width, at[1] * root.height)))
            }
        }
    }
}
