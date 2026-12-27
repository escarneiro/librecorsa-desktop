import QtQuick
import QtQuick.Shapes
import "icons.js" as Icons

// An icon of icons.js (tools/export-icons.ts): a concept of the web's icon registry ("reset", "add"), or a lucide icon
// the kit names as the web's kit does ("lucide/rotate-ccw"). Round strokes 2 wide on its 24 by 24 grid, scaled with
// it, and its filled parts.
Item {
    id: icon

    property string name
    property real size: 20
    property color colour: Theme.chalk

    readonly property var shapes: Icons.shapes[name] || ({})

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        scale: icon.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: icon.colour
            strokeWidth: 2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: icon.shapes.stroke || ""
            }
        }
        ShapePath {
            strokeColor: "transparent"
            fillColor: icon.colour

            PathSvg {
                path: icon.shapes.fill || ""
            }
        }
        ShapePath {
            strokeColor: icon.colour
            strokeWidth: 2
            fillColor: icon.colour
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: icon.shapes.both || ""
            }
        }
    }
}
