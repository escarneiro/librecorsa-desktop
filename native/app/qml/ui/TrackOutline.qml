import QtQuick
import QtQuick.Shapes

// A circuit's outline as a thumbnail (the web's TrackOutline, `thin`): the road in titanium with the centreline in
// fog over it and the start line in chalk, the whole fitted in the box with the web's margin round it. `map` is what
// circuitOutline (title_content.hpp) gives: points, closed, w, h, start.
Item {
    id: outline

    property var map: ({})

    readonly property real pad: 60
    readonly property real boxW: (map.w || 0) + 2 * pad
    readonly property real boxH: (map.h || 0) + 2 * pad
    /// As an SVG's viewBox is fitted: whole, in the middle
    readonly property real k: boxW > 0 && boxH > 0 ? Math.min(width / boxW, height / boxH) : 0
    readonly property var start: map.start || Qt.point(0, 0)

    function path(points, closed) {
        const list = (points || []).map(p => Qt.point(p.x, p.y));
        if (closed && list.length > 0)
            list.push(list[0]);
        return list;
    }

    Item {
        width: outline.boxW
        height: outline.boxH
        x: (outline.width - width * outline.k) / 2
        y: (outline.height - height * outline.k) / 2
        scale: outline.k
        transformOrigin: Item.TopLeft
        visible: outline.k > 0

        Shape {
            x: outline.pad
            y: outline.pad
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Theme.titanium
                strokeWidth: 44
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.FlatCap

                PathPolyline {
                    path: outline.path(outline.map.points, outline.map.closed)
                }
            }
            ShapePath {
                strokeColor: Theme.fog
                strokeWidth: 16
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.FlatCap

                PathPolyline {
                    path: outline.path(outline.map.points, outline.map.closed)
                }
            }
        }
        Rectangle {
            x: outline.pad + outline.start.x - 6
            y: outline.pad + outline.start.y - 28
            width: 12
            height: 56
            radius: 3
            color: Theme.chalk
        }
    }
}
