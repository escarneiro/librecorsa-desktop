import QtQuick
import QtQuick.Shapes

// A hard plate with its corners cut at 45 degrees, so much of each
Shape {
    id: cut

    property color fill: "#e608090d"
    property color edge: "transparent"
    property real topLeft: 0
    property real topRight: 0
    property real bottomRight: 0
    property real bottomLeft: 0

    ShapePath {
        strokeWidth: cut.edge.a > 0 ? 1 : -1
        strokeColor: cut.edge
        fillColor: cut.fill
        startX: cut.topLeft
        startY: 0
        PathLine { x: cut.width - cut.topRight; y: 0 }
        PathLine { x: cut.width; y: cut.topRight }
        PathLine { x: cut.width; y: cut.height - cut.bottomRight }
        PathLine { x: cut.width - cut.bottomRight; y: cut.height }
        PathLine { x: cut.bottomLeft; y: cut.height }
        PathLine { x: 0; y: cut.height - cut.bottomLeft }
        PathLine { x: 0; y: cut.topLeft }
        PathLine { x: cut.topLeft; y: 0 }
    }
}
