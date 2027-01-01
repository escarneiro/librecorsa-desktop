import QtQuick
import QtQuick.Shapes
import "ui"

// The car seen from above (the web's TopDownCar), as large as fits here. With `damage` (HudModel's) its zones, and
// with `wheels` its wheels, take the colour of what is broken.
// A closed one, or with `open` a single-seater.
Item {
    id: above

    property var damage: ({})
    property bool wheels: false
    property bool open: false

    readonly property real frontBroken: damage.front ?? 0
    readonly property real rearBroken: damage.rear ?? 0
    readonly property real leftBroken: damage.left ?? 0
    readonly property real rightBroken: damage.right ?? 0

    function fillOf(level) {
        return level >= 0.4 ? Theme.loss : level >= 0.1 ? Theme.caution : Theme.titanium;
    }
    function edgeOf(level) {
        return level >= 0.4 ? Theme.alpha(Theme.loss, 0.9) : level >= 0.1 ? Theme.alpha(Theme.caution, 0.85) : Theme.alpha(Theme.chalk, 0.32);
    }

    component Zone: ShapePath {
        property alias path: svg.path
        property real broken: 0

        fillColor: above.fillOf(broken)
        strokeColor: above.edgeOf(broken)
        strokeWidth: 0.9

        PathSvg {
            id: svg
        }
    }
    // Its place in the drawing's own units
    component Wheel: Item {
        id: wheel

        required property int corner
        readonly property bool flat: (above.damage.flats ?? [])[corner] ?? false

        Shape {
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                fillColor: wheel.flat ? Theme.loss : above.fillOf((above.damage.corners ?? [])[wheel.corner] ?? 0)
                strokeColor: wheel.flat ? Theme.chalk : Theme.void_
                strokeWidth: wheel.flat ? 1.1 : 1.2
                strokeStyle: wheel.flat ? ShapePath.DashLine : ShapePath.SolidLine
                dashPattern: [2 / 1.1, 1.5 / 1.1]

                PathRectangle {
                    width: wheel.width
                    height: wheel.height
                    radius: 3
                }
            }
            ShapePath {
                fillColor: "transparent"
                strokeColor: Theme.alpha(Theme.void_, 0.22)
                strokeWidth: 1.2
                startX: wheel.width / 2
                startY: 3

                PathLine {
                    x: wheel.width / 2
                    y: wheel.height - 3
                }
            }
        }
    }

    // The web's box, 76 by 134 from (12, 4), fitted in this one
    Item {
        scale: Math.min(above.width / 76, above.height / 134)
        transformOrigin: Item.TopLeft
        x: (above.width - 76 * scale) / 2 - 12 * scale
        y: (above.height - 134 * scale) / 2 - 4 * scale

        OpenCarFromAbove { visible: above.open; damage: above.damage }
        Shape {
            visible: !above.open
            preferredRendererType: Shape.CurveRenderer

            Zone {
                fillColor: Theme.carbon
                path: "M30 14 Q50 7 70 14 Q77 20 78 34 L77 52 L75 94 L78 108 Q77 126 70 131 Q50 136 30 131 Q23 126 22 108 L25 94 L23 52 L22 34 Q23 20 30 14 Z"
            }
            Zone {
                broken: above.frontBroken
                path: "M27 16 Q50 8 73 16 L76 26 Q50 21 24 26 Z"
            }
            Zone {
                strokeWidth: -1
                fillColor: Theme.alpha(Theme.void_, 0.55)
                path: "M38 29 L45 29 L44 38 L37 38 Z M55 29 L62 29 L63 38 L56 38 Z"
            }
            Zone {
                broken: above.leftBroken
                path: "M23 50 L29 53 L29 91 L23 94 Z"
            }
            Zone {
                broken: above.leftBroken
                strokeWidth: 0.75
                path: "M24 47 L17 49 L17 52.5 L24 52 Z"
            }
            Zone {
                broken: above.rightBroken
                path: "M77 50 L71 53 L71 91 L77 94 Z"
            }
            Zone {
                broken: above.rightBroken
                strokeWidth: 0.75
                path: "M76 47 L83 49 L83 52.5 L76 52 Z"
            }
            Zone {
                strokeWidth: 0.7
                strokeColor: Theme.alpha(Theme.chalk, 0.22)
                fillColor: Theme.alpha(Theme.void_, 0.85)
                path: "M31 44 Q50 38 69 44 L64 58 Q50 55 36 58 Z"
            }
            Zone {
                strokeWidth: 0.7
                strokeColor: Theme.alpha(Theme.chalk, 0.22)
                path: "M36 58 Q50 56 64 58 L62 86 Q50 88 38 86 Z"
            }
            Zone {
                strokeWidth: 0.7
                strokeColor: Theme.alpha(Theme.chalk, 0.18)
                fillColor: Theme.alpha(Theme.void_, 0.78)
                path: "M38 86 Q50 88 62 86 L65 106 Q50 109 35 106 Z"
            }
            Zone {
                broken: above.rearBroken
                path: "M26 116 Q50 120 74 116 L71 130 Q50 135 29 130 Z M21 123 L79 123 L79 130 L21 130 Z"
            }
            Zone {
                broken: above.rearBroken
                strokeWidth: 0.75
                path: "M19 121 L21.5 121 L21.5 132 L19 132 Z M78.5 121 L81 121 L81 132 L78.5 132 Z"
            }
        }
        Item {
            visible: above.wheels

            Wheel { corner: 0; x: 17; y: above.open ? 25 : 26; width: above.open ? 11 : 9.5; height: 21 }
            Wheel { corner: 1; x: above.open ? 72 : 73.5; y: above.open ? 25 : 26; width: above.open ? 11 : 9.5; height: 21 }
            Wheel { corner: 2; x: above.open ? 15 : 17; y: 97; width: above.open ? 13 : 9.5; height: above.open ? 24 : 22 }
            Wheel { corner: 3; x: above.open ? 72 : 73.5; y: 97; width: above.open ? 13 : 9.5; height: above.open ? 24 : 22 }
        }
    }
}
