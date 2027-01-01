import QtQuick
import QtQuick.Shapes
import "ui"

// A single-seater from above without its wheels, its zones and wishbones in the colour of what is broken (the web's
// TopDownCar). Drawn in 100 x 144 units.
Shape {
    id: car

    /// HudModel::damage; the wheels front left first
    property var damage: ({})
    readonly property real frontBroken: damage.front ?? 0
    readonly property real rearBroken: damage.rear ?? 0
    readonly property var corners: damage.corners ?? [0, 0, 0, 0]

    width: 100
    height: 144
    preferredRendererType: Shape.CurveRenderer

    function fillOf(level) {
        return level >= 0.4 ? Theme.loss : level >= 0.1 ? Theme.caution : Theme.titanium;
    }
    function edgeOf(level) {
        return level >= 0.4 ? Theme.alpha(Theme.loss, 0.9) : level >= 0.1 ? Theme.alpha(Theme.caution, 0.85) : Theme.alpha(Theme.chalk, 0.32);
    }

    component Zone: ShapePath {
        property alias path: svg.path
        property real broken: 0

        fillColor: car.fillOf(broken)
        strokeColor: car.edgeOf(broken)
        strokeWidth: 0.9

        PathSvg { id: svg }
    }
    component Line: Zone {
        fillColor: "transparent"
        strokeColor: Theme.alpha(Theme.void_, 0.45)
    }
    component Arms: Line {
        strokeColor: broken >= 0.1 ? Theme.alpha(broken >= 0.4 ? Theme.loss : Theme.caution, 0.95) : Theme.alpha(Theme.chalk, 0.42)
        strokeWidth: 1.5
        capStyle: ShapePath.RoundCap
    }

    Arms { broken: car.corners[0]; path: "M44 30 L28 33 M43 41 L28 38" }
    Arms { broken: car.corners[1]; path: "M56 30 L72 33 M57 41 L72 38" }
    Arms { broken: car.corners[2]; path: "M40 105 L28 106 M42 114 L28 113" }
    Arms { broken: car.corners[3]; path: "M60 105 L72 106 M58 114 L72 113" }
    // The front wing
    Zone { broken: car.frontBroken; strokeWidth: 0.95; path: "M21 15 Q50 6 79 15 L81 21 Q50 15 19 21 Z" }
    Line { path: "M24 18.5 Q50 12.5 76 18.5" }
    Zone { broken: car.frontBroken; strokeWidth: 0.8; path: "M18 13 L21 13 L21 23 L18 23 Z M79 13 L82 13 L82 23 L79 23 Z" }
    // The floor, the sidepods and the nose
    Zone { fillColor: Theme.carbon; path: "M42 46 L58 46 L68 56 L70 92 L62 113 L56 121 L44 121 L38 113 L30 92 L32 56 Z" }
    Zone { broken: car.damage.left ?? 0; path: "M32 56 Q37 51 43 56 L42 97 Q36 99 31 89 Z" }
    Zone { broken: car.damage.right ?? 0; path: "M68 56 Q63 51 57 56 L58 97 Q64 99 69 89 Z" }
    Zone { broken: car.frontBroken * 0.75; path: "M46.5 11 Q50 8.5 53.5 11 L57 50 L43 50 Z" }
    // The cockpit, the halo and the engine's cover
    Zone { fillColor: Theme.void_; strokeColor: Theme.alpha(Theme.chalk, 0.25); strokeWidth: 0.8; path: "M44 53 Q50 50 56 53 L55 75 Q50 78 45 75 Z" }
    Line { strokeColor: Theme.alpha(Theme.chalk, 0.75); strokeWidth: 1.6; capStyle: ShapePath.RoundCap; path: "M45.5 69 Q45.5 55.5 50 53.5 Q54.5 55.5 54.5 69 M50 53.5 L50 47.5" }
    Zone { path: "M46 77 L54 77 L52 116 L48 116 Z" }
    Line { strokeColor: Theme.alpha(Theme.chalk, 0.28); strokeWidth: 0.8; path: "M50 79 L50 116" }
    // The rear wing
    Zone { broken: car.rearBroken; strokeWidth: 0.95; path: "M26 124 L74 124 L74 134 L26 134 Z" }
    Line { path: "M28 129 L72 129" }
    Zone { broken: car.rearBroken; strokeWidth: 0.8; path: "M23 121 L26 121 L26 136 L23 136 Z M74 121 L77 121 L77 136 L74 136 Z" }
}
