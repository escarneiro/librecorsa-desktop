import QtQuick
import QtQuick.Shapes
import "../ui"

// The lit edge along a card's top and down its right side, round its corner
Shape {
    id: edge

    property color colour: Theme.volt
    property real thick: 3
    property real corner: Theme.cardRadius

    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeColor: edge.colour
        strokeWidth: edge.thick
        fillColor: "transparent"
        capStyle: ShapePath.FlatCap
        startX: 0
        startY: edge.thick / 2

        PathLine {
            x: edge.width - edge.corner
            y: edge.thick / 2
        }
        PathArc {
            x: edge.width - edge.thick / 2
            y: edge.corner
            radiusX: edge.corner - edge.thick / 2
            radiusY: edge.corner - edge.thick / 2
        }
        PathLine {
            x: edge.width - edge.thick / 2
            y: edge.height
        }
    }
}
