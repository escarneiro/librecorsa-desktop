import QtQuick
import QtQuick.Shapes
import "../ui"

// The live tyres and brakes (the web's TyreBrakeGrid, dense, under "Tyres and brakes now"): the working window and
// the compound, then a card per corner in the car's layout, the right-hand ones mirrored. `readings` is
// GarageModel.liveTyres; the words come from the Garage's texts.
Column {
    id: card

    property var readings: ({})
    property var texts: ({})

    readonly property var corners: readings.corners || []
    readonly property var tones: ({ fog: Theme.fog, slate: Theme.slate, ideal: Theme.ideal, caution: Theme.caution,
                                    loss: Theme.loss })
    readonly property var cornerKeys: ["fl", "fr", "rl", "rr"]

    spacing: 6

    Item {
        width: parent.width
        height: 18

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            UiText {
                anchors.baseline: windowText.baseline
                role: "hudLbl"
                text: card.texts["tyres.window"] || ""
            }
            UiText {
                id: windowText

                role: "data"
                size: 10
                color: Theme.ideal
                text: card.readings.window || ""
            }
        }
        CompoundGlyph {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            compound: card.readings.compound || ""
        }
    }

    Grid {
        width: parent.width
        columns: 2
        columnSpacing: 6
        rowSpacing: 6

        // Four, and each reads its own: the readings change every frame, the corners stay
        Repeater {
            model: 4

            Corner {
                required property int index

                width: (card.width - 6) / 2
                c: card.corners[index] || ({})
                label: card.texts["tyres." + card.cornerKeys[index]] || ""
                mirrored: index % 2 === 1
            }
        }
    }

    // One corner: the tyre seen from above with its tread letters, the brake disc's bar, and the readings
    component Corner: Rectangle {
        id: corner

        property var c: ({})
        property string label
        property bool mirrored: false

        implicitHeight: Math.max(glyphColumn.height, readingsColumn.height) + 2 * 7
        radius: Theme.rowRadius
        color: Theme.well
        border.width: 1
        border.color: Theme.titanium

        Row {
            id: parts

            x: 7
            y: 7
            width: parent.width - 14
            spacing: 8
            layoutDirection: corner.mirrored ? Qt.RightToLeft : Qt.LeftToRight

            Column {
                id: glyphColumn

                spacing: 2

                // The tread: three strips filled to the tread left, each in its heat, in a ring in the overall heat
                Rectangle {
                    id: tyre

                    width: 30
                    height: 44
                    radius: Theme.nubRadius
                    color: "transparent"
                    border.width: 2.5
                    border.color: corner.c.edge || "transparent"

                    Row {
                        x: 2.5 + 3
                        y: 2.5 + 3
                        spacing: 2

                        Repeater {
                            model: 3

                            Rectangle {
                                required property int index

                                width: (tyre.width - 2 * 5.5 - 4) / 3
                                height: tyre.height - 2 * 5.5
                                radius: 2
                                color: Theme.carbon
                                clip: true

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: parent.height * (corner.c.treadFill || 0)
                                    color: (corner.c.bands || [])[parent.index] || "transparent"
                                }
                            }
                        }
                    }
                    // A flat spot's mark across it
                    Rectangle {
                        visible: (corner.c.flatSpot ?? -1) >= 0
                        x: 2.5 - 3
                        width: tyre.width - 2 * 2.5 + 6
                        y: 2.5 + (tyre.height - 5) * 0.38
                        height: 3
                        radius: 1.5
                        color: Theme.loss
                        opacity: corner.c.flatSpot ?? 0
                    }
                }
                Item {
                    width: tyre.width
                    height: letters.height

                    Row {
                        id: letters

                        x: 2
                        width: parent.width - 4
                        readonly property var names: corner.c.innerLeft ? ["inner", "middle", "outer"]
                                                                        : ["outer", "middle", "inner"]

                        Repeater {
                            model: letters.names

                            UiText {
                                required property string modelData
                                required property int index

                                width: letters.width / 3
                                horizontalAlignment: index === 0 ? Text.AlignLeft
                                                                 : index === 2 ? Text.AlignRight : Text.AlignHCenter
                                role: "hudLbl"
                                tracking: 0
                                text: card.texts["tyres." + modelData] || ""
                            }
                        }
                    }
                }
            }

            // The disc's glow, filled up to its heat, with the core's heat as a tick
            Rectangle {
                width: 6
                height: 44
                radius: 3
                color: Theme.carbon
                clip: true

                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height * (corner.c.brakeFill || 0)
                    radius: 3
                    color: corner.c.brakeColour || "transparent"
                }
                Rectangle {
                    visible: (corner.c.coreTick ?? -1) >= 0
                    width: parent.width
                    height: 2
                    y: parent.height * (1 - (corner.c.coreTick || 0)) - height
                    color: Qt.alpha(Theme.chalk, 0.7)
                }
            }

            Column {
                id: readingsColumn

                width: parts.width - glyphColumn.width - 6 - 2 * parts.spacing
                spacing: 1

                Item {
                    width: parent.width
                    height: lifeText.height

                    UiText {
                        anchors.baseline: lifeText.baseline
                        anchors.left: corner.mirrored ? undefined : parent.left
                        anchors.right: corner.mirrored ? parent.right : undefined
                        role: "hudLbl"
                        text: corner.label
                    }
                    UiText {
                        id: lifeText

                        anchors.left: corner.mirrored ? parent.left : undefined
                        anchors.right: corner.mirrored ? undefined : parent.right
                        role: "data"
                        size: 10
                        color: card.tones[corner.c.lifeTone] || Theme.fog
                        text: corner.c.life || ""
                    }
                }
                UiText {
                    anchors.right: corner.mirrored ? parent.right : undefined
                    role: "data"
                    size: 14
                    lineHeightFactor: 1.25
                    color: corner.c.temperatureColour || Theme.chalk
                    text: corner.c.temperature || ""
                }
                Row {
                    anchors.right: corner.mirrored ? parent.right : undefined
                    spacing: 4

                    UiText {
                        role: "data"
                        size: 10
                        color: Theme.fog
                        text: corner.c.pressure || ""
                    }
                    UiText {
                        role: "data"
                        size: 10
                        color: card.tones[corner.c.deltaTone] || Theme.slate
                        text: "(" + (corner.c.pressureDelta || "") + ")"
                    }
                }
                Row {
                    anchors.right: corner.mirrored ? parent.right : undefined
                    spacing: 4

                    UiText {
                        role: "data"
                        size: 10
                        color: corner.c.brakeColour || Theme.slate
                        text: corner.c.brake || ""
                    }
                    UiText {
                        visible: text !== ""
                        role: "data"
                        size: 10
                        color: Theme.caution
                        text: corner.c.padGrip || ""
                    }
                }
                Flow {
                    visible: (corner.c.conditions || []).length > 0
                    width: parent.width
                    topPadding: 2
                    spacing: 3
                    layoutDirection: corner.mirrored ? Qt.RightToLeft : Qt.LeftToRight

                    Repeater {
                        model: corner.c.conditions || []

                        Badge {
                            required property string modelData

                            size: "hud"
                            variant: "solid"
                            tone: ({ grain: "warn", blister: "bad", flat: "bad", dirt: "neutral" })[modelData]
                            text: card.texts["tyres." + modelData] || ""
                        }
                    }
                }
            }
        }
    }

    // The compound's ring and letter (the web's CompoundGlyph), drawn on the 24 grid
    component CompoundGlyph: Item {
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
}
