import QtQuick
import QtQuick.Shapes

// A piece of a ring, from one angle to another: in degrees, 0 at the top and on as a clock's
ShapePath {
    id: arc

    property real cx
    property real cy
    property real r
    property real from
    property real to

    fillColor: "transparent"
    capStyle: ShapePath.FlatCap

    PathAngleArc {
        centerX: arc.cx
        centerY: arc.cy
        radiusX: arc.r
        radiusY: arc.r
        startAngle: arc.from - 90
        sweepAngle: arc.to - arc.from
    }
}
