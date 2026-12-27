import QtQuick
import QtQuick.Shapes
import "../ui"
import "rows.js" as Defs
import "padplaces.js" as Places

// The steering stick's curve with a dot where the stick is, and the pedals before and after theirs (the web's
// StickCurve and PedalCurveBars)
Item {
    id: card

    required property QtObject bindings
    /// The settings' values
    required property var values
    required property string family

    readonly property var texts: Defs.texts.tuning
    readonly property var live: bindings.livePad
    readonly property bool there: live.name !== undefined
    readonly property real half: (width - 12) / 2

    implicitHeight: Math.max(curve.height, bars.height) + 8

    component Panel: Rectangle {
        radius: 12
        color: Theme.void_
        border.width: 1
        border.color: Theme.line
    }

    Panel {
        id: curve

        y: 8
        width: card.half
        height: title.height + plot.height + 36

        UiText {
            id: title

            x: 14
            y: 14
            role: "fieldLabel"
            text: card.texts.stickResponse
        }
        // The web's plot, 160 by 100: the stick from 10 to 150, what comes of it from 90 up to 10
        Item {
            id: plot

            readonly property real k: width / 160
            readonly property var ends: card.bindings.stickCurve(card.values["padTuning.deadzone"], card.values["padTuning.outerDeadzone"],
                                                                card.values["padTuning.linearity"], 40)

            function at(x, y) {
                return Qt.point((80 + x * 70) * k, (50 - y * 40) * k);
            }

            x: 14
            y: title.y + title.height + 8
            width: parent.width - 28
            height: width * 0.625

            Rectangle {
                x: 6 * plot.k
                y: 6 * plot.k
                width: 148 * plot.k
                height: 88 * plot.k
                radius: 10 * plot.k
                color: "transparent"
                border.width: 1
                border.color: Theme.line
            }
            Rectangle {
                x: 80 * plot.k
                y: 6 * plot.k
                width: 1
                height: 88 * plot.k
                color: Theme.line
            }
            Rectangle {
                x: 6 * plot.k
                y: 50 * plot.k
                width: 148 * plot.k
                height: 1
                color: Theme.line
            }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer

                ShapePath {
                    strokeColor: Theme.dim
                    strokeWidth: 1
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [3 * plot.k, 3 * plot.k]
                    fillColor: "transparent"

                    PathPolyline {
                        path: [plot.at(-1, -1), plot.at(1, 1)]
                    }
                }
                ShapePath {
                    strokeColor: Theme.chalk
                    strokeWidth: 2.6 * plot.k
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin

                    PathPolyline {
                        path: plot.ends.map((y, i) => plot.at(-1 + i / 20, y))
                    }
                }
            }
            Rectangle {
                objectName: "stick"
                readonly property point place: plot.at(card.live.stick || 0, card.live.steer || 0)

                visible: card.there
                x: place.x - width / 2
                y: place.y - height / 2
                width: 9 * plot.k
                height: width
                radius: width / 2
                color: Theme.info
            }
        }
    }
    Panel {
        id: bars

        x: card.half + 12
        y: 8
        width: card.half
        height: pedals.height + 28

        Column {
            id: pedals

            x: 14
            y: 14
            width: parent.width - 28
            spacing: 12

            Repeater {
                model: ["throttle", "brake"]

                Column {
                    id: pedal

                    required property string modelData
                    readonly property var source: card.bindings.pedals[modelData]
                    readonly property string called: Defs.texts.padPedals[modelData]
                    /// In the middle of a line a stick is no name
                    readonly property string place: {
                        const at = Places.placeOf(source, card.family);
                        return source.axis ? at.toLowerCase() : at;
                    }
                    readonly property real raw: card.live[modelData] || 0
                    readonly property real shaped: card.live[modelData + "Shaped"] || 0

                    objectName: "curve-" + modelData
                    width: pedals.width
                    spacing: 6

                    Item {
                        width: parent.width
                        height: Math.max(where.height, readout.height)

                        UiText {
                            id: where

                            width: parent.width - readout.width - 8
                            role: "fieldLabel"
                            elide: Text.ElideRight
                            text: pedal.source.axis === false && (pedal.source.number === 6 || pedal.source.number === 7)
                                ? card.texts.pedalTrigger.replace("{pedal}", pedal.called)
                                : card.texts.pedalSource.replace("{pedal}", pedal.called).replace("{source}", pedal.place)
                        }
                        UiText {
                            id: readout

                            anchors.right: parent.right
                            role: "data"
                            size: 12
                            color: Theme.chalk
                            text: card.texts.pedalReadout.replace("{raw}", Math.round(pedal.raw * 100)).replace("{shaped}", Math.round(pedal.shaped * 100))
                        }
                    }
                    Repeater {
                        model: [{ part: "raw", colour: Theme.dim }, { part: "shaped", colour: pedal.modelData === "throttle" ? Theme.throttle : Theme.brake }]

                        Rectangle {
                            id: bar

                            required property var modelData

                            width: pedal.width
                            height: 4
                            radius: 2
                            color: Theme.titanium

                            Rectangle {
                                width: parent.width * pedal[bar.modelData.part]
                                height: 4
                                radius: 2
                                color: bar.modelData.colour
                            }
                        }
                    }
                }
            }
        }
    }
}
