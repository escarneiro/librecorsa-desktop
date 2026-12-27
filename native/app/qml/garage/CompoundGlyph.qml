import QtQuick
import QtQuick.Shapes
import "../ui"

// The compound's ring and letter (the web's CompoundGlyph), drawn on the 24 grid
Item {
    id: glyph

    property string compound
    readonly property var rings: ({ supersoft: Theme.purple, soft: Theme.crimson, medium: Theme.amber,
                                    hard: Theme.chalk, intermediate: Theme.green, wet: Theme.cyan })
    readonly property var letters: ({
        supersoft: "M10.85 8.6A1.85 2.25 0 0 0 9.25 7.5 1.85 2.25 0 0 0 7.4 9.75 1.85 2.25 0 0 0 9.25 12a1.85 2.25 0 0 1 1.85 2.25 1.85 2.25 0 0 1-1.85 2.25 1.85 2.25 0 0 1-1.6-1.1M16.35 8.6A1.85 2.25 0 0 0 14.75 7.5 1.85 2.25 0 0 0 12.9 9.75 1.85 2.25 0 0 0 14.75 12a1.85 2.25 0 0 1 1.85 2.25 1.85 2.25 0 0 1-1.85 2.25 1.85 2.25 0 0 1-1.6-1.1",
        soft: "M14.6 8.6A3 2.25 0 0 0 12 7.5 3 2.25 0 0 0 9 9.75 3 2.25 0 0 0 12 12a3 2.25 0 0 1 3 2.25 3 2.25 0 0 1-3 2.25 3 2.25 0 0 1-2.6-1.1",
        medium: "M8.5 16.5v-9l3.5 5.5 3.5-5.5v9",
        hard: "M8.75 7.5v9M15.25 7.5v9M8.75 12h6.5",
        intermediate: "M12 7.5v9M9.75 7.5h4.5M9.75 16.5h4.5",
        wet: "M7.75 7.5l1.75 9 2.5-6 2.5 6 1.75-9"
    })

    visible: compound in rings
    implicitWidth: 18
    implicitHeight: 18

    Shape {
        width: 24
        height: 24
        scale: glyph.width / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: "transparent"
            fillColor: Theme.void_

            PathAngleArc { centerX: 12; centerY: 12; radiusX: 11.5; radiusY: 11.5; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: glyph.rings[glyph.compound] || "transparent"
            strokeWidth: 2.75
            fillColor: "transparent"

            PathAngleArc { centerX: 12; centerY: 12; radiusX: 9; radiusY: 9; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: Theme.chalk
            strokeWidth: 2.25
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg { path: glyph.letters[glyph.compound] || "" }
        }
    }
}
