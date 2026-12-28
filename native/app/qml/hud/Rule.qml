import QtQuick
import QtQuick.Shapes

// The slanted hairline between two cells: top-3 bottom-3, skewed -12°
Shape {
    width: 1
    height: parent.height
    ShapePath {
        strokeColor: "#1fffffff"
        strokeWidth: 1
        fillColor: "transparent"
        startX: (parent.height - 24) / 2 * Math.tan(12 * Math.PI / 180)
        startY: 12
        PathLine {
            x: -(parent.height - 24) / 2 * Math.tan(12 * Math.PI / 180)
            y: parent.height - 12
        }
    }
}
