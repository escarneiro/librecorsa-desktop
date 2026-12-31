import QtQuick
import QtQuick.Shapes
import "../ui"

// A career's circuit as a line, fitted in its box: known without the circuit's files (career_pages.hpp)
Item {
    id: sketch

    /// {w, h, d}: an SVG path and its box; none for a circuit without one
    property var outline: null
    property color colour: Theme.chalk
    property real thickness: 2.5

    readonly property real k: outline ? Math.min((width - thickness) / outline.w, (height - thickness) / outline.h) : 0

    Shape {
        visible: sketch.k > 0
        width: sketch.outline ? sketch.outline.w : 0
        height: sketch.outline ? sketch.outline.h : 0
        x: (sketch.width - width * sketch.k) / 2
        y: (sketch.height - height * sketch.k) / 2
        scale: sketch.k
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: sketch.colour
            strokeWidth: sketch.k > 0 ? sketch.thickness / sketch.k : 1
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap

            PathSvg {
                path: sketch.outline ? sketch.outline.d : ""
            }
        }
    }
}
