import QtQuick
import QtQuick.Shapes
import "../ui"

// A tyre from the side, in its compound's colour (the web's TyreArt)
Item {
    id: tyre

    property string compound: "soft"
    readonly property bool grooved: compound === "intermediate" || compound === "wet"
    readonly property color band: ({ supersoft: Theme.purple, soft: Theme.crimson, medium: Theme.amber,
                                     hard: Theme.chalk, intermediate: Theme.green, wet: Theme.cyan })[compound] ?? Theme.chalk

    implicitWidth: 120
    implicitHeight: 120

    component Ring: ShapePath {
        property real radius
        property real from: 0
        property real sweep: 360

        fillColor: "transparent"
        capStyle: ShapePath.FlatCap

        PathAngleArc { centerX: 60; centerY: 60; radiusX: radius; radiusY: radius; startAngle: from; sweepAngle: sweep }
    }
    /// Lines outward from the middle, turned by `lean` at their ends
    function spokes(count, from, to, lean) {
        let path = "";
        for (let i = 0; i < count; i++) {
            const a = i / count * 2 * Math.PI;
            path += "M" + (60 + Math.cos(a) * from) + " " + (60 + Math.sin(a) * from)
                    + "L" + (60 + Math.cos(a + lean) * to) + " " + (60 + Math.sin(a + lean) * to);
        }
        return path;
    }

    Shape {
        width: 120
        height: 120
        scale: tyre.width / 120
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        Ring { radius: 57; fillColor: Theme.void_; strokeColor: Theme.titanium; strokeWidth: 2.5 }
        Ring { radius: 51; strokeColor: Theme.carbon; strokeWidth: 4 }
        ShapePath {
            strokeColor: tyre.grooved ? Theme.keyline : "transparent"
            strokeWidth: 1.8
            fillColor: "transparent"
            PathSvg { path: tyre.spokes(24, 52, 57, 0.08) }
        }
        // The web's dashes 106 32 106 26 from 16 on, on a round of 270
        Ring { radius: 43; from: -68.7; sweep: 141.2; strokeColor: tyre.band; strokeWidth: 5.2; capStyle: ShapePath.RoundCap }
        Ring { radius: 43; from: 115.2; sweep: 141.2; strokeColor: tyre.band; strokeWidth: 5.2; capStyle: ShapePath.RoundCap }
        Ring { radius: 33; fillColor: Theme.well; strokeColor: Theme.keyline; strokeWidth: 2 }
        ShapePath {
            strokeColor: Theme.alpha(Theme.line, 0.65)
            strokeWidth: 5
            strokeStyle: ShapePath.DashLine
            dashPattern: [0.6, 0.6]
            fillColor: "transparent"
            capStyle: ShapePath.FlatCap
            PathAngleArc { centerX: 60; centerY: 60; radiusX: 24; radiusY: 24; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: Theme.titanium
            strokeWidth: 3.6
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathSvg { path: tyre.spokes(10, 11, 30.5, 0) }
        }
        Ring { radius: 10; fillColor: Theme.carbon; strokeColor: tyre.band; strokeWidth: 2.2 }
        Ring { radius: 4.5; fillColor: Theme.void_; strokeColor: Theme.keyline; strokeWidth: 1.2 }
    }
    UiText {
        x: (tyre.width - width) / 2
        y: 17.5 * tyre.width / 120 - height / 2
        role: "disp"
        size: 13 * tyre.width / 120
        lineHeightFactor: 1
        color: tyre.band
        text: ({ supersoft: "SS", soft: "S", medium: "M", hard: "H", intermediate: "I", wet: "W" })[tyre.compound] ?? ""
    }
}
