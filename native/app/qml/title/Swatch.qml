import QtQuick
import QtQuick.Shapes
import "../ui"

// A livery's swatch: its colours in hard bands across a pill (the web's carSkinSwatchBackground)
Shape {
    id: swatch

    property var colours: []

    readonly property bool three: colours.length === 3
    /// CSS's gradient line for 130 or 135 degrees across a 28 by 12 box
    readonly property real angle: (three ? 130 : 135) * Math.PI / 180
    readonly property real half: (28 * Math.abs(Math.sin(angle)) + 12 * Math.abs(Math.cos(angle))) / 2

    width: 28
    height: 12
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeColor: "transparent"
        fillGradient: LinearGradient {
            x1: 14 - Math.sin(swatch.angle) * swatch.half
            y1: 6 + Math.cos(swatch.angle) * swatch.half
            x2: 14 + Math.sin(swatch.angle) * swatch.half
            y2: 6 - Math.cos(swatch.angle) * swatch.half
            GradientStop { position: 0; color: swatch.colours[0] || Theme.chalk }
            GradientStop { position: swatch.three ? 0.52 : 0.6; color: swatch.colours[0] || Theme.chalk }
            GradientStop { position: swatch.three ? 0.52001 : 0.60001; color: (swatch.three ? swatch.colours[2] : swatch.colours[1]) || Theme.chalk }
            GradientStop { position: swatch.three ? 0.64 : 1; color: (swatch.three ? swatch.colours[2] : swatch.colours[1]) || Theme.chalk }
            GradientStop { position: swatch.three ? 0.64001 : 1; color: swatch.colours[1] || Theme.chalk }
            GradientStop { position: 1; color: swatch.colours[1] || Theme.chalk }
        }

        PathRectangle {
            width: 28
            height: 12
            radius: 6
        }
    }
}
