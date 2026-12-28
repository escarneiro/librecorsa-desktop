import QtQuick
import QtQuick.Shapes
import "../ui"

// The start as a ring, of the GT-Like layout (the web's GtCountdown): the wait's last ten seconds, then the lights as they
// come on, or a rolling start's 3, 2, 1; and "Go"
Item {
    id: ring

    /// HudGames::countdown
    property var turn: ({})
    readonly property bool go: turn.kind === "go"
    readonly property int ticks: turn.ticks ?? 0

    visible: turn.kind !== undefined
    width: 140
    height: 140

    Rectangle { anchors.fill: parent; radius: 70; antialiasing: true; color: "#d108090d" }
    Repeater {
        model: ring.ticks

        Shape {
            id: tick

            required property int index
            readonly property bool full: index < (ring.turn.full ?? 0)

            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            Arc {
                cx: 70
                cy: 70
                r: 58
                from: 360 / ring.ticks * (tick.index - 0.36)
                to: 360 / ring.ticks * (tick.index + 0.36)
                strokeWidth: 9
                strokeColor: !tick.full ? "#24f5f7fa" : ring.turn.kind === "lights" ? Theme.loss : Theme.volt
            }
        }
    }
    Rectangle { visible: ring.go; x: 7.5; y: 7.5; width: 125; height: 125; radius: 62.5; antialiasing: true; color: "transparent"; border.width: 9; border.color: Theme.gain }
    Heading {
        objectName: "startRingText"
        anchors.horizontalCenter: parent.horizontalCenter
        // Its line lies under the middle, as the web's
        y: 70 + (ring.go ? 14 : 20) - baselineOffset
        text: ring.go ? "Go" : (ring.turn.number ?? -1) >= 0 ? ring.turn.number : ""
        size: ring.go ? 40 : 58
        color: ring.go ? Theme.gain : Theme.chalk
    }
}
