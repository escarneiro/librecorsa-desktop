// After Rennsport HUD by C1XTZ (https://github.com/C1XTZ/ac-rennsporthud), under the GPL-3.0 licence, by way of the web
// version's BlocksHud.tsx; see THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui

// Flat black blocks with square corners and bold white figures. Top left the order; top centre the sectors, a row for the
// flags and the delta; top right place, laps, clock and weather; bottom left the lap's times and those before; bottom centre
// speed, gear and revs; bottom right the pedals, the fuel and the tyres.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property QtObject tables: model.tables
    readonly property bool low: height <= 600
    readonly property bool middling: width >= 768
    readonly property bool roomy: width >= 1024
    readonly property bool wide: width >= 1280
    readonly property bool strip: settings["hud.deltaBar"] ?? true

    readonly property color block: "#80000000"
    readonly property color soft: "#66000000"
    readonly property color deep: "#99000000"
    readonly property color head: "#d1000000"
    readonly property color dim: "#bfbfbf"
    readonly property color works: "#05a666"
    readonly property color own: "#d93333"

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: centre.height
    bottomWidth: centre.width
    leftTaken: middling ? times.height : 0
    rightTaken: roomy ? instruments.height : 0
    menuOver: roomy ? "right" : ""
    topEnd: middle.y + (strip ? 116 : middle.height + 8) * fit
    extraY: racing ? edge + (order.height + 8) * fit : edge
    extraWidth: 264
    ownRadar: true
    ownInputs: true

    Binding {
        target: hud.others
        property: "orderLines"
        value: hud.low ? 9 : 12
    }

    component Word: Text {
        id: word

        property real size: 13
        property int weight: 700

        height: size
        verticalAlignment: Text.AlignVCenter
        color: "white"
        font.family: Ui.Theme.sans
        font.pixelSize: size
        font.weight: weight
        font.variableAxes: ({ "wght": weight })
        font.features: ({ "tnum": 1 })
    }
    component Tag: Word { weight: 900; font.capitalization: Font.AllUppercase }
    /// So far down a row, in its middle
    component Mid: Word { anchors.verticalCenter: parent.verticalCenter }
    component MidTag: Tag { anchors.verticalCenter: parent.verticalCenter }

    // ---- Top left: the order ----
    Corner {
        id: order

        objectName: "blocksOrder"
        sheet: hud
        part: "top-left"
        visible: hud.racing
        width: hud.wide ? 399 : 247
        height: 20 * (hud.others.order.length + 1)

        // Where each column ends
        readonly property real lap: 176
        readonly property real last: 252
        readonly property real best: 328

        Rectangle {
            width: parent.width
            height: 20
            color: hud.head
            Mid { x: 10; text: "Pos." }
            Mid { x: 46; text: "Name" }
            Mid { x: order.lap - width; text: "Lap" }
            Mid { visible: hud.wide; x: order.last - width; text: "Last" }
            Mid { visible: hud.wide; x: order.best - width; text: "Best" }
            Mid { x: order.width - 8 - width; text: hud.settings["hud.towerGaps"] === "leader" ? "Gap" : "Interval" }
        }
        Repeater {
            model: hud.others.order.length

            Rectangle {
                id: row

                required property int index
                readonly property var car: hud.others.order[index] ?? ({})

                objectName: "blocksRow"
                y: 20 * (index + 1)
                width: order.width
                height: 20
                color: hud.block
                Rectangle { visible: row.car.player === true; width: 6; height: 20; color: hud.own }
                Mid { x: 10; text: row.car.position ?? "" }
                Rectangle { x: 36; y: 4; width: 4; height: 12; color: row.car.colour ?? "transparent" }
                Mid { x: 46; text: row.car.code ?? "" }
                Mid { x: order.lap - width; text: row.car.lap ?? "" }
                Mid { visible: hud.wide; x: order.last - width; text: row.car.last ?? "" }
                Mid { visible: hud.wide; x: order.best - width; text: row.car.best ?? ""; color: row.car.fastest ? Ui.Theme.best : "white" }
                Mid { x: order.width - 8 - width; text: row.car.gap ?? "" }
            }
        }
    }

    // ---- Top centre: the sectors, the flags, the delta ----
    Corner {
        id: middle

        sheet: hud
        part: "top-center"
        width: hud.wide ? 450 : 330
        height: delta.visible ? delta.y + delta.height : flag.visible ? 40 : 20

        Repeater {
            model: 3

            Rectangle {
                id: sector

                required property int index
                readonly property var read: hud.others.sectors[index] ?? ({ time: "" })
                readonly property bool done: read.time !== ""

                objectName: "blocksSector"
                x: index * width
                width: middle.width / 3
                height: 20
                color: done ? read.colour : hud.block
                Row {
                    anchors.centerIn: parent
                    spacing: 8
                    Tag { text: "S" + (sector.index + 1); color: sector.done ? hud.voidInk : "white" }
                    Word { visible: sector.done; text: sector.read.time; color: hud.voidInk }
                }
                Rectangle { visible: sector.read.now === true; y: 18; width: parent.width; height: 2; color: "white" }
            }
        }
        Rectangle {
            id: flag

            readonly property string kind: hud.others.flag.kind ?? ""
            objectName: "blocksFlag"
            visible: kind !== ""
            y: 20
            width: parent.width
            height: 20
            color: ({ wrong: hud.own, finished: "black", yellow: "yellow", blue: hud.cyan, lastLap: "white" })[kind] ?? "transparent"
            Tag { objectName: "blocksFlagText"; anchors.centerIn: parent; text: hud.others.flag.text ?? ""; color: flag.kind === "wrong" || flag.kind === "finished" ? "white" : "black" }
        }
        Item {
            id: delta

            readonly property var bar: hud.others.bar
            readonly property color ink: !bar.known || Math.abs(hud.model.deltaSeconds) <= 0.0005 ? "white" : bar.gain ? Ui.Theme.gain : Ui.Theme.loss

            objectName: "blocksDelta"
            visible: hud.strip
            anchors.horizontalCenter: parent.horizontalCenter
            y: (flag.visible ? 40 : 20) + 6
            width: hud.roomy ? 250 : 190
            height: 62
            component Said: Word { size: 14; weight: 900 }
            Rectangle { width: parent.width; height: 46; color: hud.soft }
            Said { x: 14; y: 5; text: "Delta Best" }
            Said { objectName: "blocksDeltaText"; x: parent.width - 14 - width; y: 5; text: hud.model.delta; color: delta.ink }
            Said { x: 14; y: 28; text: "Predicted" }
            Said { x: parent.width - 14 - width; y: 28; text: hud.others.predicted }
            Rectangle { y: 46; width: parent.width; height: 16; color: hud.deep }
            Rectangle {
                readonly property real part: (delta.bar.width ?? 0) / 100 * delta.width / 2
                visible: part > 0
                x: delta.width / 2 - (delta.bar.gain ? part : 0)
                y: 46
                width: part
                height: 16
                color: delta.ink
            }
        }
    }

    // ---- Top right: the session and the weather ----
    component Session: Rectangle {
        id: session

        property string word
        property string value
        property string of
        property real least: 60

        width: Math.max(least, Math.max(name.width, figure.width + (of !== "" ? rest.width : 0)) + 16)
        height: 64
        color: hud.block
        Tag { id: name; x: 8; y: 6; text: session.word }
        Word { id: figure; x: 8; y: 26; text: session.value; size: 34 }
        Word { id: rest; visible: session.of !== ""; x: 8 + figure.width; y: 38; text: session.of; size: 18 }
    }
    Corner {
        id: topRight

        sheet: hud
        part: "top-right"
        width: Math.max(blocks.width, 196)
        height: weather.y + weather.height

        Row {
            id: blocks

            function two(n) { return String(n).padStart(2, "0"); }

            anchors.right: parent.right
            spacing: 14
            Session { objectName: "blocksPlace"; visible: hud.racing; least: 105; word: "Position"; value: hud.racing ? blocks.two(hud.race.position) : ""; of: hud.racing ? "/" + blocks.two(hud.race.field) : "" }
            Session { objectName: "blocksLaps"; visible: hud.middling; word: "Laps"; value: blocks.two(hud.others.lap.lap ?? 1); of: hud.others.lap.of > 0 ? "/" + blocks.two(hud.others.lap.of) : "" }
            Session { objectName: "blocksClock"; visible: hud.wide || hud.middling && hud.others.lap.timed === true; least: 164; word: hud.racing ? "Race" : hud.model.session; value: hud.others.clock }
        }
        Item {
            id: weather

            readonly property bool lights: hud.day.headlights || hud.day.headlightsFlash

            objectName: "blocksWeather"
            anchors.right: parent.right
            y: 72
            // As wide as the cells over it
            width: Math.max(196, blocks.width)
            height: 55
            Rectangle {
                width: parent.width
                height: 20
                color: hud.head
                component Heads: Mid { size: 12; font.capitalization: Font.AllUppercase }
                Heads { x: 8; text: "Weather" }
                Heads { x: parent.width - 8 - width; text: hud.others.weather.falls ? hud.others.weather.rain + "% rain" : hud.day.timePasses ? hud.clock(hud.day.hour) : hud.day.roadSurface }
            }
            Rectangle { y: 20; width: parent.width; height: 35; color: hud.block }
            Row {
                id: conditions

                x: 8
                y: 26
                spacing: 4
                component Told: Item {
                    id: told
                    property string word
                    property string value
                    property color ink: "white"
                    readonly property int columns: weather.lights ? 4 : 3
                    width: (weather.width - 16 - 4 * (columns - 1)) / columns
                    height: 23
                    Tag { text: told.word; size: 9; color: hud.dim }
                    Word { y: 11; text: told.value; size: 12; color: told.ink; font.capitalization: Font.Capitalize }
                }
                Told { word: "Air"; value: hud.warmth(hud.day.airTemperature) }
                Told { word: "Track"; value: hud.warmth(hud.day.roadTemperature) }
                Told { word: "Surf"; value: hud.day.roadSurface; ink: hud.day.roadSurface === "dry" ? "white" : hud.day.roadSurface === "damp" ? "yellow" : Ui.Theme.info }
                Told { visible: weather.lights; word: "Lights"; value: hud.day.headlightsFlash ? "FLASH" : "ON"; ink: hud.day.headlightsFlash ? "yellow" : "white" }
            }
        }
    }

    // ---- The middle: the radar ----
    RadarItem {
        id: radar

        objectName: "blocksRadar"
        opacity: (hud.settings["hud.radar"] ?? true) ? hud.model.radarOpacity : 0
        visible: opacity > 0
        width: 148
        height: 148
        x: (hud.width - width) / 2
        y: hud.height * 0.53 - height / 2
        guise: "blocks"
        detail: Screen.devicePixelRatio
        model: hud.model
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
    }

    // ---- Bottom left: the lap, and those before ----
    Corner {
        id: times

        readonly property int shown: hud.wide ? Math.min(5, hud.others.laps.length) : 0

        objectName: "blocksTimes"
        sheet: hud
        part: "bottom-left"
        visible: hud.middling
        width: shown > 0 ? 364 : 211
        height: 133 + (shown > 0 ? 44 + 20 * shown : 0)

        Rectangle {
            width: 211
            height: 65
            color: hud.block
            Tag { x: 6; y: 6; text: "Current time" }
            Tag { visible: hud.model.lapInvalid; x: 205 - width; y: 6; text: "Invalid"; color: Ui.Theme.loss }
            Word { objectName: "blocksRunning"; x: 6; y: 21; text: hud.others.running; size: 40; color: hud.model.lapInvalid ? Ui.Theme.loss : "white" }
        }
        component Stat: Item {
            id: stat
            property string word
            property string time
            property bool best: false
            width: 150
            height: 20
            Rectangle { width: 55; height: 20; color: stat.best ? Ui.Theme.best : hud.head; MidTag { x: 6; text: stat.word; color: stat.best ? hud.voidInk : "white" } }
            Rectangle { x: 55; width: 95; height: 20; color: hud.block; Mid { x: 6; text: stat.time } }
        }
        Stat { y: 71; word: "Best"; time: hud.others.best; best: !hud.others.best.startsWith("-") }
        Stat { y: 91; word: "Last"; time: hud.others.last }
        Stat { y: 111; word: "Ideal"; time: hud.others.ideal }
        Column {
            y: 157
            visible: times.shown > 0
            component Line: Rectangle {
                id: line
                property var cells: []
                property bool wrong: false
                width: 364
                height: 20
                Mid { x: 23 - width / 2; text: line.cells[0] ?? "" }
                Mid { x: 40; text: line.cells[1] ?? ""; color: line.wrong ? Ui.Theme.loss : "white" }
                Mid { x: 116; text: line.cells[2] ?? "" }
                Mid { x: 190; text: line.cells[3] ?? "" }
                Mid { x: 246; text: line.cells[4] ?? "" }
                Mid { x: 302; text: line.cells[5] ?? "" }
            }
            Line { color: hud.head; cells: ["Lap", "Time", "Delta Best", "S1", "S2", "S3"] }
            Repeater {
                model: times.shown

                Line {
                    required property int index
                    readonly property var lap: hud.others.laps[index] ?? ({ valid: true })
                    objectName: "blocksLapRow"
                    color: hud.block
                    wrong: !lap.valid
                    cells: [lap.lap, lap.time, lap.apart, ...(hud.tables.laps[index]?.sectors ?? [])]
                }
            }
        }
    }

    // ---- Bottom centre: revs, speed, gear ----
    Corner {
        id: centre

        objectName: "blocksCentre"
        sheet: hud
        part: "bottom-center"
        width: 325
        height: 110 + (strip.visible ? 20 : 0)

        Rectangle {
            id: strip

            readonly property var flaps: hud.model.flaps

            objectName: "blocksStrip"
            visible: hud.powered || flaps.label !== undefined
            y: 110
            width: 325
            height: 20
            color: hud.deep

            Row {
                visible: hud.powered
                x: 10
                height: 20
                spacing: 8
                Tag { anchors.verticalCenter: parent.verticalCenter; text: "ERS"; size: 11 }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: (flapPlate.visible ? flapPlate.x - 8 : 315) - 88
                    height: 6
                    color: hud.block
                    Rectangle { width: parent.width * (hud.power.charge ?? 0) / 100; height: 6; color: Ui.Theme.info }
                }
                Tag { anchors.verticalCenter: parent.verticalCenter; text: Math.round(hud.power.charge ?? 0) + "%"; size: 11 }
            }
            FlapTag { id: flapPlate; visible: flaps.label !== undefined; x: 315 - width; y: 3; flaps: strip.flaps; height: 14; size: 11; tracking: 0; pad: 6 }
        }
        Rectangle { width: 325; height: 110; color: hud.block }
        Rectangle { width: 325; height: 18; color: hud.block }
        Rectangle {
            // White while its lights would be green
            readonly property var lights: (hud.model.rpm, hud.model.revLights(20))
            readonly property color last: lights.filter(light => light.a > 0).pop() ?? "transparent"

            width: 325 * Math.max(0, Math.min(1, hud.model.engineRpm / hud.model.fullRevs))
            height: 18
            color: hud.model.shift ? Ui.Theme.cyan : last.a > 0 && !Qt.colorEqual(last, lights[0]) ? last : "white"
        }
        Rectangle { x: 112.5; y: 28; width: 4; height: 72; color: "white" }
        Rectangle { x: 208.5; y: 28; width: 4; height: 72; color: "white" }
        Word { objectName: "blocksSpeed"; x: 98.5 - width; y: 38; text: hud.model.speed; size: 34 }
        Tag { x: 98.5 - width; y: 76; text: hud.model.speedUnit; size: 14 }
        Word { objectName: "blocksGear"; x: 162.5 - width / 2; y: 32; text: hud.model.gear; size: 64; color: hud.model.shift ? Ui.Theme.cyan : "white" }
        Word { objectName: "blocksRpm"; x: 226.5; y: 38; text: Math.round(hud.model.engineRpm); size: 34 }
        Tag { x: 226.5; y: 76; text: "RPM"; size: 14 }
    }

    // ---- Bottom right: the pedals, the fuel, the tyres ----
    component Pedal: Rectangle {
        id: pedal

        property string word
        property real value: 0
        property color fill: "white"

        width: 200
        height: 18
        color: hud.block
        Mid { x: (200 - width) / 2; text: pedal.word; size: 12; font.capitalization: Font.AllUppercase }
        // The word turns black where the bar is under it
        Rectangle {
            width: 200 * Math.round(Math.max(0, Math.min(1, pedal.value)) * 100) / 100
            height: 18
            clip: true
            color: pedal.fill
            Mid { x: (200 - width) / 2; text: pedal.word; size: 12; color: "black"; font.capitalization: Font.AllUppercase }
        }
    }
    component Wheel: Item {
        id: wheel

        required property int at
        readonly property bool atRight: at % 2 === 1
        readonly property var read: hud.tables.tyres[at] ?? ({ strips: [] })

        width: 82
        height: 74
        Word { x: 41 - width / 2; y: 9.5; text: (wheel.read.pressure ?? "") + " " + hud.model.pressureUnit; size: 11 }
        Rectangle {
            x: wheel.atRight ? 59.5 : 16.5
            y: 29
            width: 6
            height: 31
            color: hud.deep
            Rectangle { width: 6; height: 31 * (wheel.read.life ?? 0) / 100; y: 31 - height; color: "white" }
        }
        Rectangle { x: wheel.atRight ? 24.5 : 54.5; y: 34.5; width: 3; height: 20; color: wheel.read.glow ?? "transparent" }
        Repeater {
            model: 3
            Rectangle { required property int index; x: (wheel.atRight ? 33.5 : 28.5) + index * 7; y: 24.5; width: 6; height: 40; color: wheel.read.strips?.[index]?.heat ?? "transparent" }
        }
    }
    Corner {
        id: instruments

        objectName: "blocksRight"
        sheet: hud
        part: "bottom-right"
        visible: hud.roomy
        width: row.width
        height: row.height

        Row {
            id: row

            spacing: 12
            Column {
                objectName: "blocksInputs"
                anchors.bottom: parent.bottom

                Rectangle {
                    width: 200
                    height: 16
                    color: hud.head
                    Rectangle { x: (Math.max(-1, Math.min(1, hud.model.pedals.steer ?? 0)) + 1) / 2 * 194; width: 6; height: 16; color: "white" }
                }
                Pedal { visible: hud.model.force.amount !== undefined; word: "Force feedback"; value: hud.others.force.amount ?? 0; fill: hud.others.force.clips ? Ui.Theme.loss : "white" }
                Pedal { word: "Clutch"; value: hud.model.pedals.clutch ?? 0 }
                Pedal { objectName: "blocksBrake"; word: "Brake"; value: hud.model.pedals.brake ?? 0 }
                Pedal { objectName: "blocksThrottle"; word: "Throttle"; value: hud.model.pedals.throttle ?? 0 }
                Grid {
                    id: dials

                    readonly property var tc: hud.model.electronics[0]
                    readonly property var abs: hud.model.electronics[1]

                    objectName: "blocksDials"
                    columns: 2
                    component Dial: Item {
                        id: dial
                        property string word
                        property string value
                        property bool lit: false
                        width: 100
                        height: 17
                        Rectangle { width: 100; height: 17; color: hud.block }
                        Rectangle { width: 45; height: 17; color: dial.lit ? hud.works : hud.block }
                        MidTag { x: 22.5 - width / 2; text: dial.word; size: 11 }
                        Mid { x: 72.5 - width / 2; text: dial.value; size: 11 }
                    }
                    Dial { word: "ABS"; value: dials.abs.off ? "OFF" : dials.abs.value; lit: dials.abs.working }
                    Dial { word: "BB"; value: (hud.tables.car.bias ?? "--") + "%" }
                    Dial { word: "TC"; value: dials.tc.off ? "OFF" : dials.tc.value; lit: dials.tc.working }
                    Dial { word: hud.powered ? "ERS" : "TRB"; value: hud.powered ? Math.round(hud.power.charge) + "%" : hud.others.revs.boost ?? "0.00" }
                }
            }
            Item {
                objectName: "blocksFuel"
                visible: hud.wide && hud.others.fuel.some === true
                anchors.bottom: parent.bottom
                width: 150
                height: 70
                Rectangle { width: 150; height: 16; color: hud.deep }
                Rectangle { width: 150 * Math.max(0, Math.min(1, hud.tables.fuel.share ?? 0)); height: 16; color: hud.works }
                Rectangle { y: 16; width: 150; height: 54; color: hud.block }
                Tag { x: 6; y: 22; text: "Fuel remaining"; size: 11 }
                Word { id: remaining; x: 6; y: 42; text: hud.others.fuel.left ?? ""; size: 24 }
                Word { x: 10 + remaining.width; y: 51; text: "kg"; size: 12; weight: 900 }
                Word { x: 144 - width; y: 52; text: hud.others.fuel.laps ? hud.others.fuel.laps + " laps" : ""; size: 11 }
            }
            Rectangle {
                objectName: "blocksTyres"
                visible: hud.width >= 1536
                anchors.bottom: parent.bottom
                width: 164
                height: 180
                color: hud.block
                Wheel { at: 0 }
                Wheel { at: 1; x: 82 }
                Rectangle { y: 74; width: 164; height: 32; color: hud.head }
                Repeater {
                    model: 12
                    Word {
                        required property int index
                        readonly property int at: Math.floor(index / 3)
                        readonly property string temp: hud.tables.tyres[at]?.strips?.[index % 3]?.temp ?? ""
                        x: (at % 2 ? 86 : 4) + (index % 3 + 0.5) * 24.67 - width / 2
                        y: at < 2 ? 77.5 : 91.5
                        text: temp.replace("°", "")
                        size: 11
                        weight: 900
                    }
                }
                Wheel { at: 2; y: 106 }
                Wheel { at: 3; x: 82; y: 106 }
            }
        }
    }
}
