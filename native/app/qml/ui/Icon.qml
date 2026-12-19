import QtQuick
import QtQuick.Shapes
import "icons.js" as Icons

// One of the lucide icons in icons.js (tools/export-icons.ts), by the web's name: round strokes, 2 wide on its 24 by 24
// grid, scaled with it
Item {
    id: icon

    property string name
    property real size: 20
    property color colour: Theme.chalk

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
                path: (Icons.shapes[icon.name] || []).join(" ")
            }
        }
    }
}
