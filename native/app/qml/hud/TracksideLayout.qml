import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui
import "power.js" as Power

// Almost no panels (the web's TracksideHud.tsx): the readouts stand on the scene in the four corners, on a slanted tag only
// where they need a surface. Top left the place, the lap's clock, the delta, the times, the sectors and the bare circuit;
// top centre the session; top right the track limits and the weather; bottom left the cars near on the road; bottom centre
// the radar; bottom right the tyres, the fuel and an open rev dial over the electronics.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property color powerInk: Ui.Theme[Power.tone(power.charge ?? 0)]
    readonly property real shrink: Math.round(Math.max(0.8, Math.min(1, frameW / 1600, height / 900)) * 100) / 100
    readonly property real canvas: frameW / (size * shrink)
    /// Room at the bottom for the fuel beside the tyres; none at the top for the delta beside the clock
    readonly property bool wide: canvas >= 1800
    readonly property bool narrow: canvas < 1500
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool showsDelta: settings["hud.deltaBar"] && model.predictedTrend !== 0
    readonly property color crimson: Ui.Theme.loss

    fit: shrink * size
    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: 150
    bottomWidth: 150
    leftTaken: road.visible ? road.height : 0
    rightTaken: 362
    topEnd: lights ? 0 : strip.y + 42 * fit
    extraX: edge
    extraY: edge + (corner.height + 12) * fit
    extraWidth: 240
    menuTop: edge + (conditions.height + 12) * fit
    ownRadar: true

    // Bare type over the scene, with a dark edge
    component Bare: Tight {
        style: Text.Outline
        styleColor: "#a6000000"
    }
    // A soft ellipse behind a corner
    component Scrim: Shape {
        id: scrim

        property real across
        property real down

        width: 200
        height: 200
        transform: Scale {
            xScale: scrim.across / 200
            yScale: scrim.down / 200
        }

        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: 100
                centerY: 100
                focalX: 100
                focalY: 100
                centerRadius: 100
                GradientStop { position: 0; color: Ui.Theme.alpha(hud.voidInk, 0.58) }
                GradientStop { position: 0.7; color: Ui.Theme.alpha(hud.voidInk, 0) }
                GradientStop { position: 1; color: Ui.Theme.alpha(hud.voidInk, 0) }
            }
            PathAngleArc { centerX: 100; centerY: 100; radiusX: 100; radiusY: 100; startAngle: 0; sweepAngle: 360 }
        }
    }
    // Upright words on a slanted plate
    component Tag: Slanted {
        id: tag

        property string text
        property string icon
        property color ink: hud.chalk
        property real size: 11

        width: tagRow.width + 18
        height: size + 8
        fill: Ui.Theme.alpha(hud.voidInk, 0.86)

        Row {
            id: tagRow

            anchors.centerIn: parent
            spacing: 4

            Ui.Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: tag.icon !== ""
                name: tag.icon
                size: tag.size + 1
                colour: tag.ink
            }
            Tight {
                anchors.verticalCenter: parent.verticalCenter
                visible: tag.text !== ""
                text: tag.text
                size: tag.size
                weight: 800
                tracking: 0.12
                font.capitalization: Font.AllUppercase
                color: tag.ink
            }
        }
    }
    component Chip: Slanted {
        id: chip

        property real size: 22

        width: chipText.implicitWidth + 26
        height: size + 14
        fill: hud.model.deltaColor

        Tight {
            id: chipText

            anchors.centerIn: parent
            text: hud.model.delta
            size: chip.size
            weight: 800
            color: hud.voidInk
        }
    }
    // A lap's time: chalk as it is, a coloured one on the dark plate, joined to its tag
    component Time: Item {
        id: time

        property string text
        property color ink: hud.chalk
        property int trend: 0
        readonly property bool plain: Qt.colorEqual(ink, hud.chalk)

        width: timeRow.width + (plain ? 0 : 6)
        height: 25

        Slanted {
            visible: !time.plain
            x: -10
            width: timeRow.width + 16
            height: parent.height
            fill: Ui.Theme.alpha(hud.voidInk, 0.86)
        }
        Row {
            id: timeRow

            x: time.plain ? 0 : -2
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Bare {
                text: time.text
                size: 19
                color: time.ink
            }
            Race.Trend {
                visible: time.trend !== 0
                anchors.verticalCenter: parent.verticalCenter
                size: 10
                up: time.trend > 0
                colour: time.ink
            }
        }
    }

    // ---- Top left ----
    Item {
        id: corner

        x: hud.edge
        y: hud.edge
        width: cornerColumn.width
        height: cornerColumn.height
        transform: [
            Scale {
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: corner; part: "top-left" }
        ]

        Scrim { x: -800; y: -340; across: 1520; down: 600 }

        Column {
            id: cornerColumn

            Row {
                height: 62

                Item {
                    visible: hud.racing
                    width: 90
                    height: 62

                    Slanted {
                        x: 6
                        width: 84
                        height: 62
                        fill: hud.volt
                    }
                    Text {
                        objectName: "tracksidePlace"
                        x: 6 + (84 - width) / 2
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.race.position
                        font.family: Ui.Theme.display
                        font.pixelSize: 50
                        font.bold: true
                        font.italic: true
                        color: hud.voidInk
                    }
                }
                Bare {
                    visible: hud.racing
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 10
                    rightPadding: 30
                    text: "/ " + hud.race.field
                    size: 22
                    color: hud.fog
                }
                Bare {
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: hud.racing ? 0 : 4
                    rightPadding: 18
                    text: hud.model.lapClock
                    size: 54
                    tracking: -0.03
                    color: hud.model.lapInvalid ? hud.loss : hud.chalk
                }
                Tag {
                    objectName: "tracksideInvalid"
                    visible: hud.model.lapInvalid
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Invalid"
                    icon: "trackLimits"
                    size: 15
                    fill: hud.loss
                    ink: hud.voidInk
                }
                Chip {
                    objectName: "hudDeltaBar"
                    visible: hud.showsDelta && !hud.narrow && !hud.model.lapInvalid
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                topPadding: 14
                leftPadding: 8
                spacing: 10

                Tag { anchors.verticalCenter: bestTime.verticalCenter; text: "Best"; fill: hud.chalk; ink: hud.voidInk }
                Time {
                    id: bestTime

                    text: hud.model.best
                    ink: text.indexOf("-") === 0 ? hud.chalk : hud.model.bestColor
                    trend: plain ? 0 : 1
                }
                Item { width: 6; height: 1 }
                Tag { anchors.verticalCenter: bestTime.verticalCenter; text: "Last" }
                Time {
                    text: hud.model.last
                    ink: hud.model.lastInvalid ? hud.loss : hud.chalk
                }
                Item { width: 6; height: 1 }
                Chip {
                    visible: hud.showsDelta && hud.narrow && !hud.model.lapInvalid
                    anchors.verticalCenter: bestTime.verticalCenter
                    size: 19
                    height: 27
                }
                Tag {
                    visible: predicted.visible
                    anchors.verticalCenter: bestTime.verticalCenter
                    text: "Pred"
                }
                Time {
                    id: predicted

                    visible: hud.model.predictedTrend !== 0 && !(hud.showsDelta && hud.narrow && !hud.model.lapInvalid)
                    text: hud.model.predicted
                    ink: hud.model.predictedColor
                    trend: hud.model.predictedTrend
                }
            }
            Row {
                topPadding: 14
                leftPadding: 4
                spacing: 4

                Repeater {
                    model: 3

                    Item {
                        id: sector

                        required property int index
                        readonly property var now: hud.model.sectors[index] ?? ({ time: "", fill: 0 })
                        readonly property color ink: now.done ? now.colour : now.lit ? hud.chalk : hud.slate

                        width: 150
                        height: 33

                        Slanted {
                            anchors.fill: parent
                            fill: Ui.Theme.alpha(hud.voidInk, 0.82)
                        }
                        // Along the top edge, which the slant has moved to the right
                        Rectangle {
                            x: 14 * hud.slant
                            width: parent.width
                            height: 5
                            color: sector.now.done ? sector.now.colour : hud.titanium

                            Rectangle {
                                visible: !sector.now.done
                                width: parent.width * sector.now.fill
                                height: parent.height
                                color: hud.chalk
                            }
                        }
                        Row {
                            x: 12
                            y: 11
                            spacing: 9

                            Tight {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "S" + (sector.index + 1)
                                size: 11
                                tracking: 0.14
                                color: sector.ink
                            }
                            Tight {
                                visible: sector.now.lit === true
                                text: sector.now.time
                                size: 15
                                color: sector.ink
                            }
                            // Up for a best, down for slower
                            Race.Trend {
                                visible: sector.now.done === true
                                anchors.verticalCenter: parent.verticalCenter
                                size: 9
                                up: !(sector.now.tag ?? "").includes("+")
                                colour: sector.ink
                            }
                        }
                    }
                }
            }
            Item {
                width: 1
                height: 20
            }
            Item {
                width: 270
                height: 184

                CircuitMap {
                    id: circuit

                    model: hud.model
                    x: -6
                    transformOrigin: Item.TopLeft
                    scale: width > 0 && height > 0 ? Math.min((local ? 184 : 270) / width, 184 / height) : 1
                }
            }
        }
    }

    // ---- Top centre: the session ----
    Rectangle {
        id: strip

        readonly property var now: hud.model.sessionLine
        readonly property color ink: now.colour ?? hud.slate

        objectName: "tracksideSession"
        visible: !hud.lights
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(hud.edge, hud.mirrorEnd)
        width: stripRow.width + 36
        height: 32
        color: Ui.Theme.alpha(hud.voidInk, 0.82)
        transformOrigin: Item.Top
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: strip; part: "top-center" }

        Row {
            id: stripRow

            x: 18
            height: parent.height
            spacing: 14

            Mono {
                anchors.verticalCenter: parent.verticalCenter
                text: strip.now.clock ?? ""
                size: 15
            }
            Slanted {
                anchors.verticalCenter: parent.verticalCenter
                width: 5
                height: 18
                fill: strip.ink
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: hud.racing ? "Race" : hud.model.session
                font.family: Ui.Theme.display
                font.pixelSize: 16
                font.bold: true
                font.italic: true
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 0.64
                color: hud.chalk
            }
            Row {
                visible: (strip.now.flag ?? "") !== ""
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Race.Flag {
                    visible: strip.now.chequered ?? false
                    anchors.verticalCenter: parent.verticalCenter
                    kind: "chequered"
                    size: 14
                }
                Tight {
                    anchors.verticalCenter: parent.verticalCenter
                    text: strip.now.flag ?? ""
                    size: 11
                    weight: 800
                    tracking: 0.14
                    font.capitalization: Font.AllUppercase
                    color: strip.ink
                }
            }
            Slanted {
                anchors.verticalCenter: parent.verticalCenter
                width: 5
                height: 18
                fill: strip.ink
            }
            Mono {
                objectName: "tracksideLap"
                anchors.verticalCenter: parent.verticalCenter
                text: strip.now.lap ?? ""
                size: 15
                font.capitalization: Font.AllUppercase
                color: strip.now.lastLap ? Ui.Theme.caution : hud.chalk
            }
        }
    }

    // ---- Top right: track limits, the weather ----
    Item {
        id: conditions

        x: hud.width - hud.edge - width
        y: hud.edge
        width: conditionsColumn.width
        height: conditionsColumn.height
        transform: [
            Scale {
                origin.x: conditions.width
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: conditions; part: "top-right" }
        ]

        Scrim { x: conditions.width + 660 - across; y: -260; across: 1240; down: 440 }

        Column {
            id: conditionsColumn

            spacing: 11

            Row {
                id: strikes

                readonly property var foot: hud.model.limitsFoot

                anchors.right: parent.right
                spacing: 10

                Tag { text: "Track limits" }
                Bare {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (strikes.foot.count ?? "").replace("/", " / ")
                    size: 18
                    color: strikes.foot.any ? hud.chalk : hud.fog
                }
                Row {
                    visible: strikes.foot.squares > 0
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Repeater {
                        model: strikes.foot.squares

                        Slanted {
                            id: pip

                            required property int index
                            readonly property bool struck: index < strikes.foot.filled

                            width: 12
                            height: 12
                            fill: struck ? Ui.Theme.caution : hud.fog

                            Slanted {
                                visible: !pip.struck
                                anchors.centerIn: parent
                                width: 9
                                height: 9
                                fill: hud.voidInk
                            }
                        }
                    }
                }
                Tag {
                    visible: text !== ""
                    text: strikes.foot.penalty ?? ""
                    fill: hud.loss
                    ink: hud.voidInk
                }
            }
            Row {
                anchors.right: parent.right
                spacing: 10

                Bare {
                    visible: hud.day.timePasses
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.clock(hud.day.hour)
                    size: 15
                }
                Tag {
                    visible: hud.day.headlights
                    icon: "headlights"
                    ink: Ui.Theme.gain
                }
                Tag {
                    visible: hud.day.raining
                    icon: hud.day.rainingHard ? "weatherStorm" : "weatherRain"
                    text: hud.day.rainingHard ? "Heavy rain" : "Rain"
                    fill: hud.day.rainingHard ? hud.cyan : Ui.Theme.alpha(hud.voidInk, 0.86)
                    ink: hud.day.rainingHard ? hud.voidInk : hud.cyan
                }
                Tag { text: hud.day.roadSurface }
                Repeater {
                    model: [[hud.day.airTemperature, "Air"], [hud.day.roadTemperature, "Track"]]

                    Row {
                        required property var modelData

                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 5

                        Bare {
                            text: hud.warmth(parent.modelData[0])
                            size: 18
                        }
                        Bare {
                            y: 6
                            text: parent.modelData[1]
                            size: 11
                            weight: 700
                            tracking: 0.18
                            font.capitalization: Font.AllUppercase
                            color: hud.fog
                        }
                    }
                }
            }
        }
    }

    // ---- Bottom left: the cars near on the road ----
    Item {
        id: road

        objectName: "tracksideRoad"
        visible: hud.racing && hud.model.road.length > 0
        x: hud.edge
        y: hud.height - hud.edge - height
        width: 470
        height: hud.model.road.length * 37
        transform: [
            Scale {
                origin.y: road.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: road; part: "bottom-left" }
        ]

        Scrim { x: -740; y: road.height + 420 - down; across: 1400; down: 760 }

        Repeater {
            // Three a side and the player, so that none is made anew
            model: 7

            Item {
                id: near

                required property int index
                readonly property var car: hud.model.road[index] ?? null
                readonly property color moved: car === null || car.trend === 0 ? hud.slate : car.trend > 0 ? Ui.Theme.gain : Ui.Theme.loss

                objectName: "tracksideRow"
                visible: car !== null
                y: index * 37 + 3
                width: 470
                height: 34

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: Ui.Theme.alpha(hud.voidInk, 0.88) }
                        GradientStop { position: 0.78; color: Ui.Theme.alpha(hud.voidInk, 0.75) }
                        GradientStop { position: 1; color: Ui.Theme.alpha(hud.voidInk, 0) }
                    }
                }
                Slanted {
                    x: 3
                    width: 34
                    height: 34
                    fill: near.car?.player ? hud.volt : hud.chalk

                    Tight {
                        anchors.centerIn: parent
                        text: near.car?.position ?? ""
                        size: 16
                        weight: 800
                        color: hud.voidInk
                    }
                }
                Ui.UiText {
                    x: 50
                    anchors.verticalCenter: parent.verticalCenter
                    width: 236
                    elide: Text.ElideRight
                    size: 17
                    weight: 600
                    color: near.car?.player ? hud.volt : hud.chalk
                    text: near.car?.code ?? ""
                }
                Rectangle {
                    x: 292
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 24
                    color: near.car?.colour ?? "transparent"
                }
                Tight {
                    x: 300
                    width: 96
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    text: near.car?.gap ?? ""
                    size: 17
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5

                    Race.Trend {
                        visible: (near.car?.trend ?? 0) !== 0 && near.car?.laps === ""
                        anchors.verticalCenter: parent.verticalCenter
                        size: 10
                        up: (near.car?.trend ?? 0) > 0
                        colour: near.moved
                    }
                    Rectangle {
                        visible: near.car?.trend === 0 && near.car?.change !== "" && near.car?.laps === ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 2
                        color: near.moved
                    }
                    Tight {
                        text: near.car?.laps || (near.car?.change ?? "")
                        size: 14
                        color: near.car?.laps ? hud.cyan : near.moved
                    }
                }
            }
        }
    }

    // ---- Bottom centre: the radar ----
    RadarItem {
        id: radar

        objectName: "tracksideRadar"
        anchors.horizontalCenter: parent.horizontalCenter
        y: hud.height - hud.edge - height
        width: 150
        height: 150
        transformOrigin: Item.Bottom
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: radar; part: "bottom-center" }
        detail: hud.fit * Screen.devicePixelRatio
        bare: true
        model: hud.model
        opacity: hud.editor.editing ? 1 : hud.model.radarOpacity
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation {
                duration: 150
                easing.type: Easing.OutQuad
            }
        }
    }

    // ---- Bottom right: tyres, fuel, the dial, the electronics ----
    Row {
        id: cluster

        x: hud.width - hud.edge - width
        y: hud.height - hud.edge - height
        height: 362
        spacing: hud.wide ? 28 : 16
        transform: [
            Scale {
                origin.x: cluster.width
                origin.y: cluster.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: cluster; part: "bottom-right" }
        ]

        Item {
            // Tyres and fuel: beside each other, or one over the other
            anchors.bottom: parent.bottom
            width: hud.wide ? 228 + 24 + fuel.width : 228
            height: hud.wide ? 196 : 196 + 20 + fuel.height

            Scrim { x: -parent.width; y: -80; across: parent.width * 3; down: parent.height + 160 }

            Item {
                id: tyres

                objectName: "tracksideTyres"
                width: 228
                height: 196

                Repeater {
                    model: 4

                    Item {
                        id: corner4

                        required property int index
                        readonly property var tyre: hud.model.tyreBlocks[index] ?? null
                        readonly property bool onRight: index % 2 === 1
                        readonly property real blockTop: index < 2 ? 22 : 112

                        /// From the box's own side
                        function at(from, size) {
                            return onRight ? 228 - from - size : from;
                        }

                        visible: tyre !== null

                        Row {
                            x: corner4.at(8, 74) + (74 - width) / 2
                            y: corner4.index < 2 ? 0 : 179
                            spacing: 2

                            Bare {
                                text: corner4.tyre?.pressure ?? ""
                                size: 14
                            }
                            Bare {
                                y: 4
                                text: hud.model.pressureUnit
                                size: 10
                                font.capitalization: Font.AllUppercase
                                color: hud.fog
                            }
                        }
                        Rectangle {
                            x: corner4.at(26, 38)
                            y: corner4.blockTop
                            width: 38
                            height: 62
                            color: corner4.tyre?.fill ?? "transparent"

                            Tight {
                                visible: !corner4.tyre?.flat
                                anchors.centerIn: parent
                                text: corner4.tyre?.temp ?? ""
                                size: 14
                                weight: 800
                                color: corner4.tyre?.light ? hud.chalk : hud.voidInk
                            }
                            Ui.Icon {
                                visible: corner4.tyre?.flat ?? false
                                anchors.centerIn: parent
                                name: "warning"
                                size: 16
                                colour: hud.chalk
                            }
                        }
                        Rectangle {
                            x: corner4.at(72, 6)
                            y: corner4.blockTop + 11
                            width: 6
                            height: 40
                            color: corner4.tyre?.brake ?? "transparent"
                        }
                        Bare {
                            x: corner4.at(83, width)
                            y: corner4.blockTop + 22
                            text: corner4.tyre?.brakeTemp ?? ""
                            size: 11
                            color: hud.fog
                        }
                    }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 85
                    spacing: 7

                    Garage.CompoundGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        compound: hud.model.tyreSet.compound ?? "soft"
                        width: 18
                        height: 18
                    }
                    Bare {
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.model.tyreSet.word ?? ""
                        size: 12
                        weight: 800
                        tracking: 0.1
                        font.capitalization: Font.AllUppercase
                    }
                    Bare {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (hud.model.tyreSet.life ?? "").replace("Life ", "")
                        size: 12
                        weight: 800
                        color: hud.fog
                    }
                }
            }
            Column {
                id: fuel

                readonly property var now: hud.model.fuel

                objectName: "tracksideFuel"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                visible: Number(now.kg) > 0
                width: Math.max(fuelTag.width, fuelMass.width, fuelLaps.visible ? fuelLaps.width : 0)
                spacing: 7

                Tag {
                    id: fuelTag

                    anchors.right: parent.right
                    text: "Fuel"
                }
                Row {
                    id: fuelMass

                    anchors.right: parent.right
                    spacing: 4

                    Bare {
                        text: fuel.now.kg ?? ""
                        size: 26
                    }
                    Bare {
                        y: 12
                        text: "kg"
                        size: 12
                        font.capitalization: Font.AllUppercase
                        color: hud.fog
                    }
                }
                Row {
                    id: fuelLaps

                    visible: fuel.now.known ?? false
                    anchors.right: parent.right
                    spacing: 8

                    Bare {
                        text: fuel.now.laps ?? ""
                        size: 17
                    }
                    Bare {
                        visible: text !== ""
                        text: fuel.now.margin ?? ""
                        size: 17
                        color: fuel.now.marginShort ? hud.loss : Ui.Theme.gain
                    }
                }
            }
        }

        Item {
            width: 320
            height: 362

            Scrim { x: 320 + 940 - across; y: 362 + 500 - down; across: 1800; down: 920 }

            Shape {
                id: dial

                // The shift point is at 90 %, past it the red
                component Arc: ShapePath {
                    id: arc

                    property real r: 140
                    property real from: 0
                    property real share: 1

                    strokeWidth: 10
                    fillColor: "transparent"
                    capStyle: ShapePath.FlatCap

                    PathAngleArc {
                        centerX: 160
                        centerY: 160
                        radiusX: arc.r
                        radiusY: arc.r
                        startAngle: 135 + 270 * arc.from
                        sweepAngle: 270 * arc.share
                    }
                }

                width: 320
                height: 320
                preferredRendererType: Shape.CurveRenderer

                Arc { strokeWidth: 16; strokeColor: Ui.Theme.alpha(hud.voidInk, 0.72) }
                Arc { strokeColor: Ui.Theme.alpha(hud.chalk, 0.28) }
                Arc { from: 0.9; share: 0.1; strokeColor: hud.loss }
                Arc { share: hud.model.revDial; strokeColor: hud.model.shift ? hud.cyan : hud.chalk }
                // A battery's charge inside it
                Arc { r: 124; strokeWidth: 5; strokeColor: hud.powered ? Ui.Theme.alpha(hud.voidInk, 0.6) : "transparent" }
                Arc { r: 124; strokeWidth: 5; share: (hud.power.charge ?? 0) / 100; strokeColor: hud.powered && share > 0 ? hud.powerInk : "transparent" }
            }
            Column {
                id: battery

                readonly property var said: Power.trackside(hud.power)

                objectName: "tracksideBattery"
                visible: hud.powered
                x: 160 - width / 2
                y: 67
                spacing: 6

                Bare {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "ERS " + Math.round(hud.power.charge ?? 0) + "%"
                    size: 14
                    color: hud.powerInk
                }
                Bare {
                    visible: text !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: battery.said[0]
                    size: 11
                    tracking: 0.16
                    font.capitalization: Font.AllUppercase
                    color: Ui.Theme[battery.said[1]]
                }
            }
            Tag {
                readonly property var flaps: hud.model.flaps
                objectName: "tracksideFlaps"
                visible: flaps.label !== undefined
                x: 160 - width / 2
                y: 242
                text: flaps.label ?? ""
                fill: flaps.open ? Ui.Theme.info : Ui.Theme.alpha(hud.voidInk, 0.86)
                ink: flaps.open ? hud.voidInk : flaps.armed || flaps.queued ? Ui.Theme.info : hud.slate
            }
            Slanted {
                x: 70
                y: 106
                width: 96
                height: 110
                fill: hud.model.shift ? hud.cyan : hud.volt

                Text {
                    objectName: "tracksideGear"
                    anchors.centerIn: parent
                    anchors.verticalCenterOffset: -3
                    text: hud.model.gear
                    font.family: Ui.Theme.display
                    font.pixelSize: 108
                    font.bold: true
                    font.italic: true
                    color: hud.voidInk
                }
            }
            Bare {
                x: 180
                y: 114
                text: hud.model.speedUnit
                size: 11
                weight: 700
                tracking: 0.18
                font.capitalization: Font.AllUppercase
                color: hud.fog
            }
            Bare {
                objectName: "tracksideSpeed"
                x: 180
                y: 126
                text: hud.model.speed
                size: 58
                tracking: -0.04
            }
            Row {
                x: 182
                y: 202
                spacing: 6

                Bare {
                    text: hud.model.revs
                    size: 17
                }
                Bare {
                    y: 5
                    text: "rpm"
                    size: 11
                    weight: 700
                    tracking: 0.18
                    font.capitalization: Font.AllUppercase
                    color: hud.fog
                }
            }
            Repeater {
                model: [[hud.model.pedals.throttleOut ?? 0, "#00e676"], [hud.model.pedals.brakeOut ?? 0, hud.loss]]

                Slanted {
                    required property int index
                    required property var modelData

                    x: 92
                    y: 276 + index * 10
                    width: 136
                    height: 6
                    fill: Ui.Theme.alpha(hud.voidInk, 0.8)

                    Slanted {
                        visible: parent.modelData[0] > 0
                        width: parent.width * parent.modelData[0]
                        height: 6
                        fill: parent.modelData[1]
                    }
                }
            }

            Slanted {
                y: 328
                width: 320
                height: 34
                fill: Ui.Theme.alpha(hud.voidInk, 0.86)

                Row {
                    anchors.centerIn: parent
                    spacing: 16

                    Repeater {
                        // The live dials' last steps: TC and ABS stop at 12, the engine's map at 5
                        model: [[0, "TC", "/12"], [1, "ABS", "/12"], [3, "Map", "/5"], [2, "BB", "%"]]

                        Row {
                            id: level

                            required property var modelData
                            readonly property var now: hud.model.electronics[modelData[0]] ?? ({ value: "" })

                            spacing: 5

                            Tight {
                                y: 4
                                text: level.modelData[1]
                                size: 11
                                font.capitalization: Font.AllUppercase
                                color: level.now.working ? Ui.Theme.caution : hud.slate
                            }
                            Tight {
                                text: level.now.value.replace("%", "")
                                size: 16
                                font.capitalization: Font.AllUppercase
                                color: level.now.working ? Ui.Theme.caution : hud.chalk
                            }
                            Tight {
                                visible: !level.now.off
                                y: 4
                                text: level.modelData[2]
                                size: 11
                                color: hud.slate
                            }
                        }
                    }
                }
            }
        }
    }
}
