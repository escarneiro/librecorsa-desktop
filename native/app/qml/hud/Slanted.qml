import QtQuick
import QtQuick.Shapes

// A box skewed -12° about its centre, as CSS's -skew-x-12
Shape {
    id: slanted
    property color fill: "transparent"
    ShapePath {
        strokeWidth: -1
        fillColor: slanted.fill
        startX: slanted.height / 2 * Math.tan(12 * Math.PI / 180)
        startY: 0
        PathLine { x: slanted.width + slanted.height / 2 * Math.tan(12 * Math.PI / 180); y: 0 }
        PathLine { x: slanted.width - slanted.height / 2 * Math.tan(12 * Math.PI / 180); y: slanted.height }
        PathLine { x: -slanted.height / 2 * Math.tan(12 * Math.PI / 180); y: slanted.height }
        PathLine { x: slanted.height / 2 * Math.tan(12 * Math.PI / 180); y: 0 }
    }
}
