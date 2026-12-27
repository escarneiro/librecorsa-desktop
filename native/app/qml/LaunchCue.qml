pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "ui"

// What to do before a start by the clutch, at the right edge under the lights (the web's LaunchCue.tsx): hold the
// clutch, get the revs up, each with a ring that fills and is ticked. Moving too soon turns it into the penalty.
Rectangle {
    id: cue

    /// RaceModel
    required property QtObject race
    /// ControlBindings
    required property QtObject bindings

    readonly property bool lit: race.phase === "lights"
    readonly property bool jumped: race.jumpPenalty > 0
    readonly property bool steps: race.launch.clutch !== undefined && !jumped

    onJumpedChanged: said.restart()
    onLitChanged: said.restart()

    // The penalty stays a while after the lights
    Timer {
        id: said

        interval: 5000
    }

    visible: steps || (jumped && (lit || said.running))
    width: rows.width + 32
    height: rows.height + 24
    radius: Theme.rowRadius
    color: Theme.alpha(Theme.void_, 0.84)
    border.width: 1
    border.color: Theme.alpha(Theme.chalk, 0.1)

    component Arc: ShapePath {
        id: arc

        property real share: 1

        strokeWidth: 3.4
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap

        PathAngleArc {
            centerX: 15
            centerY: 15
            radiusX: 11.25
            radiusY: 11.25
            startAngle: -90
            sweepAngle: 360 * arc.share
        }
    }
    component Step: Row {
        id: step

        property real progress: 0
        property color colour: Theme.chalk
        property color ink: Theme.chalk
        property bool done: false
        property string key
        property string label

        spacing: 12

        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 30
            height: 30

            Shape {
                anchors.fill: parent
                layer.enabled: true
                layer.samples: 4

                Arc {
                    strokeColor: Theme.alpha(Theme.slate, 0.55)
                }
                Arc {
                    strokeColor: step.progress > 0.01 ? step.colour : "transparent"
                    share: Math.min(1, Math.max(0, step.progress))
                }
            }
            Icon {
                anchors.centerIn: parent
                visible: step.done
                name: "check"
                size: 14
                colour: step.colour
            }
        }
        KeyCap {
            anchors.verticalCenter: parent.verticalCenter
            visible: step.key !== ""
            text: step.key
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "title"
            size: 18
            color: step.ink
            text: step.label
        }
    }

    Column {
        id: rows

        x: 12
        y: 12
        spacing: 10

        Step {
            objectName: "launchClutch"
            visible: cue.steps
            progress: cue.race.launch.clutch ?? 0
            done: cue.race.launch.clutchIn === true
            colour: done ? Theme.gain : Theme.chalk
            key: Navigation.prompts === "keyboard" ? (cue.bindings.keys["clutch"] ?? [])[0] ?? "" : ""
            label: "Hold clutch"
        }
        Step {
            objectName: "launchRevs"
            visible: cue.steps
            progress: cue.race.launch.revs ?? 0
            done: cue.race.launch.revsUp === true
            colour: done ? Theme.gain : Theme.chalk
            label: "Revs up"
        }
        Step {
            objectName: "jumpStart"
            visible: cue.jumped
            progress: 1
            colour: Theme.loss
            ink: Theme.loss
            label: "Jump start \u00b7 +" + cue.race.jumpPenalty + " s"
        }
    }
}
