import QtQuick
import QtQuick.Shapes
import "../ui"
import ".." as App

// The car from above, a closed one or a single-seater, with its damage by zone, and its tyres in their heat's colour (the web's TopDownCar). Drawn in
// 100 x 144 units.
Item {
    id: car

    /// HudTables::damage; the wheels front left first
    property var damage: ({})
    property var tyreColours: []
    property bool open: false
    readonly property real frontHurt: damage.front ?? 0
    readonly property real rearHurt: damage.rear ?? 0

    width: 100
    height: 144

    function zone(level) {
        return level >= 0.4 ? Theme.loss : level >= 0.1 ? Theme.caution : Theme.titanium;
    }
    function rim(level) {
        return level >= 0.4 ? Theme.alpha(Theme.loss, 0.9) : level >= 0.1 ? Theme.alpha(Theme.caution, 0.85) : Theme.alpha(Theme.chalk, 0.32);
    }

    component Zone: ShapePath {
        property real level: 0
        property string outline
        strokeColor: car.rim(level)
        strokeWidth: 0.9
        fillColor: car.zone(level)
        PathSvg { path: outline }
    }
    component Pane: ShapePath {
        property string outline
        strokeColor: Theme.alpha(Theme.chalk, 0.22)
        strokeWidth: 0.7
        fillColor: Theme.alpha(Theme.void_, 0.85)
        PathSvg { path: outline }
    }

    App.OpenCarFromAbove { visible: car.open; damage: car.damage }
    Shape {
        visible: !car.open
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        Pane { outline: "M30 14 Q50 7 70 14 Q77 20 78 34 L77 52 L75 94 L78 108 Q77 126 70 131 Q50 136 30 131 Q23 126 22 108 L25 94 L23 52 L22 34 Q23 20 30 14 Z"; fillColor: Theme.carbon; strokeColor: Theme.alpha(Theme.chalk, 0.32); strokeWidth: 0.9 }
        Zone { level: car.frontHurt; outline: "M27 16 Q50 8 73 16 L76 26 Q50 21 24 26 Z" }
        Pane { outline: "M38 29 L45 29 L44 38 L37 38 Z M55 29 L62 29 L63 38 L56 38 Z"; strokeColor: "transparent"; fillColor: Theme.alpha(Theme.void_, 0.55) }
        Zone { level: car.damage.left ?? 0; outline: "M23 50 L29 53 L29 91 L23 94 Z M24 47 L17 49 L17 52.5 L24 52 Z" }
        Zone { level: car.damage.right ?? 0; outline: "M77 50 L71 53 L71 91 L77 94 Z M76 47 L83 49 L83 52.5 L76 52 Z" }
        Pane { outline: "M31 44 Q50 38 69 44 L64 58 Q50 55 36 58 Z" }
        Pane { outline: "M36 58 Q50 56 64 58 L62 86 Q50 88 38 86 Z"; fillColor: Theme.titanium }
        Pane { outline: "M38 86 Q50 88 62 86 L65 106 Q50 109 35 106 Z"; fillColor: Theme.alpha(Theme.void_, 0.78) }
        Zone { level: car.rearHurt; outline: "M26 116 Q50 120 74 116 L71 130 Q50 135 29 130 Z" }
    }
    component Wing: Rectangle {
        visible: !car.open
        radius: 1
        antialiasing: true
        color: car.zone(car.rearHurt)
        border.width: 0.9
        border.color: car.rim(car.rearHurt)
    }
    Wing { x: 21; y: 123; width: 58; height: 7 }
    Wing { x: 19; y: 121; width: 2.5; height: 11 }
    Wing { x: 78.5; y: 121; width: 2.5; height: 11 }
    Repeater {
        model: 4

        Rectangle {
            id: wheel

            required property int index
            readonly property bool flat: car.damage.flats?.[index] === true

            x: car.open ? [17, 72, 15, 72][index] : index % 2 === 0 ? 17 : 73.5
            y: index > 1 ? 97 : car.open ? 25 : 26
            width: car.open ? (index < 2 ? 11 : 13) : 9.5
            height: index < 2 ? 21 : car.open ? 24 : 22
            radius: 3
            antialiasing: true
            color: flat ? Theme.loss : car.tyreColours[index] ?? Theme.titanium
            border.width: 1.2
            border.color: flat ? Theme.chalk : Theme.void_

            Rectangle { x: parent.width / 2 - 0.6; y: 3; width: 1.2; height: parent.height - 6; color: Theme.alpha(Theme.void_, 0.22) }
        }
    }
}
