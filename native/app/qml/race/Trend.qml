import QtQuick
import QtQuick.Shapes

// A filled triangle, up or down (the web's Trend)
Shape {
    id: trend

    property bool up: true
    property real size: 9
    property color colour: "white"

    width: size
    height: size
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeWidth: -1
        fillColor: trend.colour
        startX: 0
        startY: trend.up ? trend.size * 0.85 : trend.size * 0.15
        PathLine { x: trend.size; y: trend.up ? trend.size * 0.85 : trend.size * 0.15 }
        PathLine { x: trend.size / 2; y: trend.up ? trend.size * 0.15 : trend.size * 0.85 }
        PathLine { x: 0; y: trend.up ? trend.size * 0.85 : trend.size * 0.15 }
    }
}
