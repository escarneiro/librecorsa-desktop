import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui
import "power.js" as Power

// The race as a single-seater game lays it out, on rounded glass (the web's F1LikeHud.tsx). Top left the running order, two
// cars either side of the player; top right the sectors, the lap's clock and the delta; bottom left the circuit in its
// sectors' colours; bottom centre two round dials with the gear between; bottom right the car from above with its tyres'
// tread. The left dial has a hybrid's battery, or the fuel.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject tables: model.tables
    readonly property QtObject games: model.games
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool mapShown: width >= 768
    readonly property bool carShown: width >= 1024

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: 128
    bottomWidth: 386
    bottomRest: 136
    leftTaken: mapShown ? circuit.height : 0
    rightTaken: carShown ? carStatus.height : 0
    menuOver: "right"
    extraX: edge
    extraY: edge + (tower.height + 8) * fit
    extraWidth: 264
    ownDamage: true

    component Word: TightLabel {}
    component Hair: Rectangle { width: parent ? parent.width : 0; height: 1; color: "#0fffffff" }
    component Invalid: Ui.Badge { tone: "bad"; variant: "solid"; size: "hud"; icon: "trackLimits"; text: "Invalid" }
    component Hoop: Arc { capStyle: ShapePath.RoundCap }

    // ---- Top left: the running order ----
    Corner {
        id: tower

        objectName: "f1Tower"
        sheet: hud
        part: "top-left"
        width: hud.racing ? 264 : session.width
        height: hud.racing ? towerRows.height : 40

        Glass { anchors.fill: parent }
        Row {
            id: session

            visible: !hud.racing
            leftPadding: 14
            rightPadding: 14
            height: 40
            spacing: 10

            Heading {
                objectName: "f1Session"
                anchors.verticalCenter: parent.verticalCenter
                text: hud.model.lapWord.startsWith("Out") ? "Out lap" : hud.model.session + " · " + hud.model.lapWord
                size: 16
            }
            Invalid { visible: hud.model.lapInvalid; anchors.verticalCenter: parent.verticalCenter }
        }
        Column {
            id: towerRows

            readonly property bool caution: hud.racing && (hud.race.safetyCar.badge !== undefined || (hud.race.flag.flag ?? "").toLowerCase().includes("yellow"))
            readonly property bool last: hud.racing && hud.race.header.lastLap === true

            visible: hud.racing
            width: 264

            Item {
                width: 264
                height: 40.5

                // The rule along the rounded top
                Shape {
                    width: 264
                    height: 3
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeWidth: -1
                        fillColor: towerRows.caution ? Ui.Theme.caution : "#bff5f7fa"
                        PathSvg { path: "M7.41 2.5 A16 16 0 0 1 16 0 H248 A16 16 0 0 1 256.59 2.5 Z" }
                    }
                }
                Heading {
                    objectName: "f1Lap"
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 13
                    text: hud.games.timeLeft !== "" ? hud.games.timeLeft
                          : "Lap " + hud.games.lap + (hud.games.lapsLeft >= 0 ? "/" + (hud.games.lap + hud.games.lapsLeft - 1) : "")
                    size: 17
                    font.letterSpacing: 0.68
                    color: towerRows.last ? Ui.Theme.caution : hud.chalk
                }
                Rectangle {
                    visible: hud.games.done >= 0
                    y: 38.5
                    width: 264
                    height: 2
                    color: hud.hair
                    Rectangle { width: parent.width * Math.max(0, hud.games.done); height: 2; color: "#a6f5f7fa" }
                }
            }
            // What the race is under
            Rectangle {
                id: strip

                readonly property bool finished: hud.racing && hud.race.phase === "finished"
                readonly property string outWord: finished ? hud.race.out.title ?? "" : ""
                readonly property bool safety: hud.racing && hud.race.safetyCar.badge !== undefined
                readonly property string says: !hud.racing ? "" : finished ? (outWord !== "" ? outWord : "Chequered flag")
                                               : safety ? hud.race.safetyCar.badge : towerRows.caution ? "Yellow flag" : towerRows.last ? "Final lap" : ""
                readonly property bool plain: !finished && !towerRows.caution
                readonly property color ink: plain ? hud.chalk : hud.voidInk

                objectName: "f1State"
                visible: says !== ""
                width: 264
                height: plain ? 28 : 32
                color: finished ? (outWord !== "" ? hud.loss : hud.chalk) : towerRows.caution ? Ui.Theme.caution : hud.hair

                Row {
                    x: 12
                    height: parent.height
                    spacing: 8
                    Ui.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: strip.outWord !== "" ? "damage" : strip.finished || strip.plain ? "chequered" : "warning"
                        size: strip.plain ? 14 : 16
                        colour: strip.ink
                    }
                    Heading { anchors.verticalCenter: parent.verticalCenter; text: strip.says; size: strip.plain ? 12 : 13; font.letterSpacing: 0.8; color: strip.ink }
                }
                Tight {
                    visible: strip.safety && !strip.finished
                    x: 252 - width
                    anchors.verticalCenter: parent.verticalCenter
                    text: strip.safety ? hud.race.safetyCar.spare ?? "" : ""
                    size: 12
                    color: hud.voidInk
                }
            }
            Repeater {
                model: hud.racing && !hud.lights ? (hud.tables.rows, hud.tables.around(5)) : []

                Rectangle {
                    id: line

                    required property var modelData
                    required property int index
                    readonly property var car: hud.tables.rows[modelData] ?? ({})
                    readonly property bool mine: car.player === true
                    readonly property color ink: mine ? hud.voidInk : hud.chalk
                    readonly property bool end: index === Math.min(5, hud.tables.rows.length) - 1

                    objectName: "f1Row"
                    width: 264
                    height: 30
                    bottomLeftRadius: end ? 16 : 0
                    bottomRightRadius: end ? 16 : 0
                    opacity: car.out ? 0.45 : 1
                    color: mine ? hud.volt : car.fastest ? Ui.Theme.alpha(Ui.Theme.best, 0.18) : "transparent"

                    Hair { visible: line.index > 0 && !line.mine }
                    Tight { x: 28 - width; anchors.verticalCenter: parent.verticalCenter; text: line.car.position ?? ""; size: 12; color: line.mine ? hud.voidInk : hud.fog }
                    Rectangle { x: 36; y: 7; width: 3; height: 16; radius: 1.5; color: line.mine ? hud.voidInk : line.car.colour ?? "transparent" }
                    Heading { x: 47; anchors.verticalCenter: parent.verticalCenter; text: line.car.code ?? ""; size: 13; font.letterSpacing: 0.52; color: line.ink }
                    Row {
                        x: 190 - width
                        height: 30
                        spacing: 8

                        Ui.Icon { visible: line.car.fastest === true; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 14; colour: line.mine ? hud.voidInk : Ui.Theme.bestInk }
                        Rectangle {
                            visible: (line.car.penalty ?? 0) > 0
                            anchors.verticalCenter: parent.verticalCenter
                            width: penalty.width + 12
                            height: 16
                            radius: Ui.Theme.nubRadius
                            color: line.mine ? hud.loss : Ui.Theme.alpha(hud.loss, 0.18)
                            Tight { id: penalty; anchors.centerIn: parent; text: "+" + (line.car.penalty ?? 0) + " s"; size: 9; weight: 700; color: line.mine ? hud.voidInk : Ui.Theme.lossInk }
                        }
                        Garage.CompoundGlyph { anchors.verticalCenter: parent.verticalCenter; width: 15; height: 15; compound: line.car.compound ?? "" }
                    }
                    Tight {
                        visible: !line.car.finished || line.car.out === true
                        x: 254 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: line.car.out ? "Out" : line.car.inPits ? "Pit" : line.mine ? "-.---" : (line.car.gap ?? "") === "" ? "" : (line.car.ahead ? "\u2212" : "+") + line.car.gap
                        size: 12
                        color: line.mine ? "#7308090d" : hud.chalk
                    }
                    Ui.Icon { visible: line.car.finished === true && !line.car.out; x: 240; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: line.ink }
                }
            }
        }
    }

    // ---- Top right: the sectors, the lap and the delta ----
    Corner {
        id: timing

        readonly property bool wrong: hud.model.lapInvalid
        readonly property bool bestIsAll: !hud.model.best.startsWith("-") && (!hud.racing || hud.tables.rows.some(r => r.player && r.fastest))
        readonly property bool gapShown: (hud.settings["hud.deltaBar"] ?? true) && !hud.model.delta.startsWith("--")

        objectName: "f1Timing"
        sheet: hud
        part: "top-right"
        width: 258
        height: timingRows.height

        Glass { anchors.fill: parent }
        Column {
            id: timingRows

            width: 258

            Rectangle {
                width: 258
                height: 21
                topLeftRadius: 16
                topRightRadius: 16
                color: "#8c050608"

                Repeater {
                    model: 3

                    Item {
                        id: third

                        required property int index
                        readonly property var now: hud.model.sectors[index] ?? ({})

                        x: index * 86
                        width: 86
                        height: 21

                        Rectangle { visible: third.index > 0; width: 1; height: 21; color: hud.hair }
                        Word { anchors.horizontalCenter: parent.horizontalCenter; y: 4; text: "S" + (third.index + 1); color: third.now.done || third.now.lit ? hud.chalk : hud.slate }
                        Rectangle { y: 18; width: 86; height: 3; color: third.now.done ? third.now.colour : third.now.lit ? hud.chalk : Ui.Theme.line }
                    }
                }
            }
            Item {
                width: 258
                height: 48

                Heading {
                    id: place
                    objectName: "f1Place"
                    visible: hud.racing
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.racing ? hud.race.position : ""
                    size: 32
                }
                Tight { visible: hud.racing; x: place.x + place.width + 2; y: 25; text: "/" + (hud.racing ? hud.race.field : ""); size: 13; color: hud.slate }
                Invalid { visible: !hud.racing && timing.wrong; x: 12; anchors.verticalCenter: parent.verticalCenter }
                Word { visible: !hud.racing && !timing.wrong; x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Timing" }
                Tight { objectName: "f1Clock"; x: 246 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.lapClock; size: 24; tracking: -0.01; color: timing.wrong ? hud.loss : hud.chalk }
            }
            Rectangle {
                visible: hud.racing && timing.wrong
                width: 258
                height: 24
                color: Ui.Theme.alpha(hud.loss, 0.18)
                Invalid { x: 246 - width; anchors.verticalCenter: parent.verticalCenter }
            }
            Rectangle { width: 258; height: 2; color: timing.wrong ? hud.loss : "#24ffffff" }

            component Time: Item {
                id: time

                property string word
                property string value
                property string icon
                property color ink: hud.chalk

                width: 258
                height: 32
                Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: time.word }
                Row {
                    x: 246 - width
                    height: 32
                    spacing: 6
                    Ui.Icon { visible: time.icon !== ""; anchors.verticalCenter: parent.verticalCenter; name: time.icon; size: 14; colour: time.ink }
                    Tight { anchors.verticalCenter: parent.verticalCenter; text: time.value; size: 14; color: time.ink }
                }
            }
            Time { word: "Best"; value: hud.model.best; icon: timing.bestIsAll ? "time" : ""; ink: timing.bestIsAll ? Ui.Theme.best : hud.chalk }
            Hair { visible: !hud.racing }
            Time { visible: !hud.racing; word: "Last"; value: hud.model.last; ink: hud.model.lastInvalid ? hud.loss : hud.chalk }
            Rectangle {
                readonly property bool faster: hud.model.deltaSeconds <= 0

                objectName: "f1Delta"
                visible: timing.gapShown
                width: 258
                height: 36
                bottomLeftRadius: 16
                bottomRightRadius: 16
                color: faster ? Ui.Theme.gain : hud.loss

                Ui.Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 14; colour: "#cc08090d" }
                Word { x: 32; anchors.verticalCenter: parent.verticalCenter; text: "Delta"; color: "#cc08090d" }
                Race.Trend { x: gap.x - 13; anchors.verticalCenter: parent.verticalCenter; size: 9; up: parent.faster; colour: hud.voidInk }
                Tight { id: gap; x: 246 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.delta; size: 16; tracking: -0.01; color: hud.voidInk }
            }
        }
    }

    // ---- Bottom left: the circuit ----
    Corner {
        id: circuit

        objectName: "f1Map"
        sheet: hud
        part: "bottom-left"
        visible: hud.mapShown
        width: 228
        height: (hud.model.mapLocal ? 168 : 132) + 16

        Glass { anchors.fill: parent }
        TrackMap {
            anchors.centerIn: parent
            model: hud.model
            boxWidth: 204
            boxHeight: 132
            padUnits: 60
            localSize: 168
            lineWidth: 22 * haloUnit
            roadWidth: 38 * haloUnit
            roadShade: 0.6
            startWidth: 12 * haloUnit
            startReach: 26 * haloUnit
            startRim: false
            plainDot: 16.5 * haloUnit
            rim: 7 * haloUnit
            ownDot: 26 * haloUnit
            halo: true
            numbered: () => false
            // The sector under way in its full colour
            lineColour: "transparent"
            sectorColours: [Ui.Theme.cyan, hud.volt, Ui.Theme.pink].map((c, i) => Ui.Theme.alpha(c, hud.model.sectors[i]?.lit && !hud.model.sectors[i].done ? 1 : 0.45))
        }
    }

    // ---- Bottom centre: two dials and the gear between them ----
    Corner {
        id: dial

        readonly property bool shift: hud.model.shift
        // The left dial: the battery's charge, or the fuel; and how hard the motor drives or brakes
        readonly property real fuel: hud.powered ? hud.power.charge / 100 : Math.max(0, Math.min(1, hud.tables.fuel.share ?? 0))
        readonly property bool low: !hud.powered && fuel < 0.12
        readonly property color fuelInk: hud.powered ? Ui.Theme[Power.tone(hud.power.charge)] : low ? hud.loss : hud.chalk
        readonly property real flow: hud.powered ? Math.max(-1, Math.min(1, hud.power.kw / 350)) : 0
        readonly property color flowInk: flow > 0.02 ? Ui.Theme.info : flow < -0.02 ? Ui.Theme.gain : "transparent"
        readonly property real revs: Math.max(0, Math.min(1, hud.model.engineRpm / Math.max(1, hud.model.fullRevs)))
        readonly property color revInk: shift ? hud.cyan : revs >= 0.92 ? Ui.Theme.crimson : revs >= 0.82 ? Ui.Theme.caution : hud.chalk
        readonly property var lit: (hud.model.rpm, hud.model.revLights(15))
        readonly property string hint: hud.games.hint > 0 ? hud.games.hint : ""

        objectName: "f1Dial"
        sheet: hud
        part: "bottom-center"
        width: 386
        height: 128

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: "#24f5f7fa"
                strokeWidth: 1.1
                fillColor: "#db08090d"
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: "M 91.94 18 Q 108 5 124 5 L 262 5 Q 278 5 294.06 18 A 56 56 0 1 1 294.06 110 Q 278 123 262 123 L 124 123 Q 108 123 91.94 110 A 56 56 0 1 1 91.94 18 Z" }
            }
            Hoop { cx: 60; cy: 64; r: 53; from: 0; to: 360; strokeWidth: 1; strokeColor: "#12f5f7fa" }
            Hoop { cx: 326; cy: 64; r: 53; from: 0; to: 360; strokeWidth: 1; strokeColor: "#12f5f7fa" }
            Hoop { cx: 60; cy: 64; r: 46; from: -140; to: 140; strokeWidth: 7; strokeColor: "#1af5f7fa" }
            Hoop { cx: 60; cy: 64; r: 46; from: -140; to: -140 + 280 * dial.fuel; strokeWidth: 7; strokeColor: dial.fuel <= 0.005 ? "transparent" : dial.fuelInk }
            Hoop { cx: 60; cy: 64; r: 37; from: -140; to: 140; strokeWidth: 2.5; strokeColor: hud.powered ? "#14f5f7fa" : "transparent" }
            Hoop { cx: 60; cy: 64; r: 37; from: Math.min(0, dial.flow) * 140; to: Math.max(0, dial.flow) * 140; strokeWidth: 2.8; strokeColor: dial.flowInk }
            Hoop { cx: 326; cy: 64; r: 46; from: -140; to: 140; strokeWidth: 6.5; strokeColor: "#1af5f7fa" }
            Hoop { cx: 326; cy: 64; r: 46; from: -140; to: -140 + 280 * dial.revs; strokeWidth: 6.5; strokeColor: dial.revs <= 0.005 ? "transparent" : dial.revInk }
        }
        component Tick: Rectangle {
            property real cx
            property real outer
            property real turn
            x: cx - width / 2
            y: 64 - outer
            antialiasing: true
            transform: Rotation { origin.x: width / 2; origin.y: outer; angle: turn }
        }
        Repeater {
            model: 3
            Tick { required property int index; cx: 60; outer: 49.8; turn: -70 + 70 * index; width: 1.6; height: 7.6; color: hud.voidInk }
        }
        Repeater {
            model: 9
            Tick { required property int index; cx: 326; outer: 41.2; turn: -140 + 35 * index; width: 1.1; height: 2.7; color: Ui.Theme.alpha(hud.chalk, index >= 7 ? 0.5 : 0.22) }
        }
        component Bar: Rectangle {
            id: bar
            property real part: 0
            property bool fromRight: false
            property color ink
            y: 106
            width: 22
            height: 4
            radius: 2
            color: "#1af5f7fa"
            Rectangle { visible: bar.part > 0.01; x: bar.fromRight ? 22 - width : 0; width: 22 * bar.part; height: 4; radius: 2; color: bar.ink }
        }
        Bar { x: 302; fromRight: true; part: hud.model.pedals.brakeOut ?? 0; ink: Ui.Theme.brake }
        Bar { x: 328; part: hud.model.pedals.throttleOut ?? 0; ink: Ui.Theme.throttle }

        Column {
            x: 60 - width / 2
            y: 64 - height / 2
            spacing: 5
            Word { anchors.horizontalCenter: parent.horizontalCenter; text: hud.powered ? "Batt" : "Fuel" }
            Tight { objectName: "f1Fuel"; anchors.horizontalCenter: parent.horizontalCenter; text: hud.powered ? Math.round(hud.power.charge) + "%" : (hud.tables.fuel.fuel ?? 0).toFixed(1); size: hud.powered ? 24 : 21; tracking: -0.02 }
            Word { visible: !hud.powered; anchors.horizontalCenter: parent.horizontalCenter; text: hud.tables.fuel.laps !== undefined ? hud.tables.fuel.laps.toFixed(1) + " laps" : "kg" }
        }
        Rectangle {
            x: 50
            y: 100
            width: 20
            height: 20
            radius: 10
            antialiasing: true
            color: Ui.Theme.well
            border.width: 1
            border.color: dial.low ? Ui.Theme.alpha(hud.loss, 0.8) : dial.flowInk.a > 0 ? Ui.Theme.alpha(dial.flowInk, 0.7) : "#24ffffff"
            Ui.Icon { anchors.centerIn: parent; name: hud.powered ? "ers" : "fuel"; size: 12; colour: dial.low ? hud.loss : dial.flowInk.a > 0 ? dial.flowInk : hud.powered ? Ui.Theme.dim : hud.slate }
        }
        Column {
            x: 326 - width / 2
            y: 63 - height / 2
            spacing: 4
            Word { anchors.horizontalCenter: parent.horizontalCenter; text: hud.model.speedUnit }
            Tight { objectName: "f1Speed"; anchors.horizontalCenter: parent.horizontalCenter; text: hud.model.speed; size: 29; tracking: -0.03 }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 5
                Tight { text: Math.round(hud.model.engineRpm); size: 10; color: hud.fog }
                Tight { text: "rpm"; size: 10; color: hud.slate }
            }
        }

        // Rev lights, the gear with the one for the corner ahead, and the aids
        Rectangle {
            x: 193 - width / 2
            y: 12
            width: pips.width + 18
            height: 15
            radius: 7.5
            color: "#cc050608"
            border.width: 1
            border.color: "#0fffffff"
            Row {
                id: pips
                anchors.centerIn: parent
                spacing: 3.5
                Repeater {
                    model: 15
                    Rectangle {
                        required property int index
                        readonly property color lamp: dial.lit[index] ?? "transparent"
                        width: 5
                        height: 5
                        radius: 2.5
                        antialiasing: true
                        color: lamp.a > 0 ? lamp : "#24f5f7fa"
                    }
                }
            }
        }
        Rectangle {
            x: 171
            y: 36
            width: 44
            height: 44
            radius: Ui.Theme.rowRadius
            color: dial.shift ? hud.cyan : hud.volt
            Heading { objectName: "f1Gear"; anchors.centerIn: parent; text: hud.model.gear; size: 34; color: hud.voidInk }
        }
        Column {
            objectName: "f1Hint"
            visible: dial.hint !== ""
            x: 163 - width
            y: 58 - height / 2
            Ui.Icon { anchors.horizontalCenter: parent.horizontalCenter; name: "shiftDown"; size: 12; colour: hud.loss }
            Heading { anchors.horizontalCenter: parent.horizontalCenter; text: dial.hint; size: 15; color: hud.loss }
        }
        Ui.Icon { visible: dial.shift; x: 223; y: 49; name: "shiftUp"; size: 18; colour: hud.cyan }
        // What the battery does, with the boost and the wing under it; the aids of a car without one
        Column {
            readonly property var said: Power.formula(hud.power)
            objectName: "f1Energy"
            visible: hud.powered
            x: 131
            y: 84
            width: 124
            spacing: 4
            Ui.UiText { anchors.horizontalCenter: parent.horizontalCenter; role: "title"; size: 10; lineHeightFactor: 1; tracking: 0.08; text: parent.said[0]; color: Ui.Theme[parent.said[1]] }
            Rectangle {
                width: 124
                height: 3
                radius: 1.5
                color: "#1affffff"
                Rectangle { x: 61.5; width: 1; height: 3; color: "#4dffffff" }
                Rectangle { x: 62 + Math.min(0, dial.flow) * 62; width: Math.abs(dial.flow) * 62; height: 3; radius: 1.5; color: dial.flowInk }
            }
        }
        Row {
            readonly property var pill: Power.formulaPill(hud.power)
            visible: hud.powered || hud.model.flaps.label !== undefined
            x: 193 - width / 2
            y: 103
            spacing: 6
            Ui.Badge { objectName: "f1Push"; visible: hud.power.mode !== undefined && hud.power.mode !== ""; size: "hud"; icon: "overtake"; text: parent.pill.word; tone: parent.pill.tone; variant: parent.pill.variant }
            Ui.Badge {
                readonly property var flaps: hud.model.flaps
                objectName: "f1Flaps"
                visible: flaps.label !== undefined
                size: "hud"
                icon: flaps.open ? "drsOpen" : "drsClosed"
                text: flaps.label ?? ""
                tone: flaps.open || flaps.armed ? "info" : "neutral"
                variant: flaps.open ? "solid" : flaps.armed ? "outline" : "soft"
            }
        }
        Row {
            visible: !hud.powered
            x: 193 - width / 2
            y: 92
            spacing: 12
            Ui.Icon { name: "tractionControl"; size: 14; colour: hud.model.pedals.tc ? Ui.Theme.caution : Ui.Theme.dim }
            Ui.Icon { name: "abs"; size: 14; colour: hud.model.pedals.abs ? Ui.Theme.caution : Ui.Theme.dim }
        }
    }

    // ---- Bottom right: the car and its tyres ----
    Corner {
        id: carStatus

        readonly property var hurt: hud.tables.damage
        readonly property int overall: Math.round((hurt.overall ?? 0) * 100)

        objectName: "f1Car"
        sheet: hud
        part: "bottom-right"
        visible: hud.carShown
        width: 228
        height: 186

        Glass { anchors.fill: parent }
        Item {
            x: 10
            y: 8
            width: 216
            height: 146
            scale: 208 / 216
            transformOrigin: Item.TopLeft

            TopDownCar {
                x: 108 - 47.5
                y: 73 - 68.4
                scale: 0.95
                transformOrigin: Item.TopLeft
                damage: carStatus.hurt
                open: hud.model.openCar
                tyreColours: hud.model.tyres.map(t => t.heat ?? "transparent")
            }
            Repeater {
                model: 4

                Item {
                    id: ring

                    required property int index
                    readonly property bool flat: carStatus.hurt.flats?.[index] === true
                    readonly property real tread: Math.max(0, Math.min(100, hud.tables.tyres[index]?.life ?? 100))
                    readonly property bool onLeft: index % 2 === 0

                    x: onLeft ? 8 : 164
                    y: index < 2 ? 16 : 86
                    width: 44
                    height: 44

                    Rectangle { x: ring.onLeft ? 47 : -15 + (ring.index === 3 ? 2 : 0); y: 21.5; width: 12; height: 1; color: "#2ef5f7fa" }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        Arc {
                            cx: 22; cy: 22; r: 22; from: 0; to: 360
                            strokeWidth: 3.5
                            strokeColor: ring.flat ? Ui.Theme.alpha(hud.loss, 0.8) : "#1ff5f7fa"
                            fillColor: "#b808090d"
                            strokeStyle: ring.flat ? ShapePath.DashLine : ShapePath.SolidLine
                            dashPattern: [4 / 3.5, 3 / 3.5]
                        }
                        Hoop {
                            cx: 22; cy: 22; r: 22; from: 0; to: Math.min(359.9, ring.tread * 3.6)
                            strokeWidth: 3.5
                            strokeColor: ring.flat || ring.tread <= 0.5 ? "transparent" : ring.tread < 25 ? hud.loss : ring.tread < 55 ? Ui.Theme.caution : hud.chalk
                        }
                    }
                    Tight { anchors.centerIn: parent; text: (ring.flat ? 0 : Math.round(ring.tread)) + "%"; size: 11.5; color: ring.flat ? hud.loss : hud.chalk }
                }
            }
        }
        Hair { x: 10; y: 153; width: 208; color: hud.hair }
        Garage.CompoundGlyph { x: 12; y: 160; width: 18; height: 18; compound: hud.model.tyreSet.compound ?? "" }
        Ui.Badge { visible: carStatus.overall > 0; x: 216 - width; y: 161; tone: carStatus.overall >= 40 ? "bad" : "warn"; variant: "solid"; size: "hud"; icon: "damage"; text: "Damage " + carStatus.overall + " %" }
        Word { visible: carStatus.overall <= 0; x: 216 - width; y: 164; text: "No damage" }
    }
}
