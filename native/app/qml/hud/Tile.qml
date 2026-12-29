import QtQuick
import QtQuick.Shapes

// A box with its ends cut slanted, "/" both or either, within its own width: so many pixels at the top left and at the
// bottom right
Shape {
    id: tile

    property color fill: "transparent"
    property color edge: "transparent"
    property real lean: 0
    property real leanRight: lean

    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeWidth: tile.edge.a > 0 ? 1 : -1
        strokeColor: tile.edge
        fillColor: tile.fill
        startX: tile.lean
        startY: 0
        PathLine { x: tile.width; y: 0 }
        PathLine { x: tile.width - tile.leanRight; y: tile.height }
        PathLine { x: 0; y: tile.height }
        PathLine { x: tile.lean; y: 0 }
    }
}
