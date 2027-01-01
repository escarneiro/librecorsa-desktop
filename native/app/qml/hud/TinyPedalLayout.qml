// After TinyPedal by s-victor and contributors (https://github.com/TinyPedal/TinyPedal), Copyright (C) 2022-2026 TinyPedal
// developers, by way of the web version's TinyPedalHud.tsx and TinyPedalWidgets.tsx. Under the GNU General Public License,
// version 3 or later; see THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui
import "power.js" as Power

// Flat monospaced blocks, each of which can be switched off (`hud.tinyPedal`). Top left the session over the cars in the race, or
// in practice the lap times; top centre the delta and the flags; top right the map, the corner, the weather and the damage; a
// round radar in the middle; bottom left the fuel, the tyres and what an engineer reads; bottom centre rev lights, gear, the
// pedals' trail and bars, the wheel and the electronics. Its strip of an electric
// motor is left out.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property QtObject tables: model.tables
    readonly property bool low: height <= 620
    readonly property bool roomy: width >= 1024
    readonly property bool middling: width >= 768
    readonly property string list: settings["hud.tinyPedal.list"] ?? "relative"
    readonly property bool strip: middling && (settings["hud.deltaBar"] ?? true) && on("deltabest")
    readonly property bool timed: others.fuel.some === true

    // TinyPedal's own colours
    readonly property color ground: "#eb222222"
    readonly property color groundAlt: "#eb2a2a2a"
    readonly property color groundDark: "#eb333333"
    readonly property color groundDeep: "#eb111111"
    readonly property color muted: "#eb666666"
    readonly property color caption: "#f0777777"
    readonly property color captionInk: "#e0e0e0"
    readonly property color soft: "#dddddd"
    readonly property color dim: "#aaaaaa"
    readonly property color purple: "#eb880088"
    readonly property color teal: "#eb008888"
    readonly property color green: "#eb009900"
    readonly property color red: "#f0ff2200"
    readonly property color amber: "#ffaa00"
    readonly property color blue: "#0088ff"
    readonly property color lapsAhead: "#ff44cc"
    readonly property color lapsBehind: "#00ccff"

    function on(part) {
        return settings["hud.tinyPedal.show." + part] ?? true;
    }
    function off(part) {
        return settings["hud.tinyPedal.show." + part] ?? false;
    }

    edge: Math.min(22, Math.max(12, width * 0.02))
    cornerEdge: edge
    bottomTaken: centre.visible ? centre.height : 0
    bottomWidth: centre.visible ? centre.width : 0
    leftTaken: engineer.visible ? engineer.height : 0
    topEnd: strip || flagRow.visible ? middle.y + (middle.height + 5) * fit : 0
    extraY: edge + (left_.height > 0 ? (left_.height + 4) * fit : 0)
    extraWidth: 244
    ownRadar: true
    ownDamage: true
    ownInputs: true

    Binding {
        target: hud.others
        property: "orderLines"
        value: hud.list === "both" ? (hud.low ? 4 : 5) : hud.low ? 6 : 9
    }
    Binding {
        target: hud.others
        property: "nearEach"
        value: hud.low ? 2 : 3
    }

    component Word: Mono { weight: 700; size: 12; color: "white" }
    /// A flat block with something written in it
    component Block: Rectangle {
        id: block

        property alias text: word.text
        property alias ink: word.color
        property alias size: word.size
        property alias capital: word.font.capitalization
        property alias struck: word.font.strikeout
        property real pad: 8
        /// -1 to the left, 1 to the right, 0 in the middle
        property int side: 0
        readonly property real natural: word.implicitWidth

        width: word.implicitWidth + 2 * pad
        height: 24
        color: hud.ground
        Word {
            id: word
            x: block.side < 0 ? block.pad : block.side > 0 ? block.width - block.pad - width : (block.width - width) / 2
            width: Math.min(implicitWidth, block.width - (block.side === 0 ? 0 : block.pad))
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    /// The small grey line over a block
    component Caption: Block {
        height: 13
        color: hud.caption
        ink: hud.captionInk
        size: 9
        pad: 6
    }

    // ---- Top left: the session over the cars, or the lap times ----
    /// A row of either list
    component CarRow: Row {
        id: line

        property var car: ({})
        /// Of the order: who is near isn't marked there, and the best lap stands for the last
        property bool ordered: false
        readonly property bool mine: car.player === true
        readonly property color tone: mine ? "black" : car.laps > 0 ? hud.lapsAhead : car.laps < 0 ? hud.lapsBehind : "white"
        readonly property bool purple: ordered ? car.fastest === true : car.fastestNow === true
        readonly property string status: car.status ?? ""

        height: 22
        spacing: 1

        Block { width: 24; height: 22; text: line.car.position ?? ""; color: line.mine ? "#f5dddddd" : hud.groundDark; ink: line.mine ? "black" : "white" }
        Rectangle { width: 3; height: 22; color: line.car.colour ?? "transparent" }
        Block { width: hud.roomy ? 76 : 68; height: 22; pad: 6; side: -1; text: line.car.code ?? ""; color: line.mine ? "#f5cccccc" : hud.ground; ink: line.tone }
        Block {
            width: 56
            height: 22
            pad: 6
            side: 1
            text: line.car.gap ?? ""
            color: line.mine ? "#f5cccccc" : line.car.nearest ? "#f0aa22aa" : hud.ground
            ink: line.mine ? "black" : line.car.nearest ? "white" : line.ordered ? hud.soft : line.tone
        }
        Block {
            visible: hud.roomy
            width: 74
            height: 22
            pad: 6
            side: 1
            text: (line.ordered ? line.car.best : line.car.last) ?? ""
            color: line.mine ? "#f5bbbbbb" : hud.groundAlt
            ink: line.purple ? (line.mine ? "#880088" : Ui.Theme.best) : line.mine ? "black" : hud.dim
        }
        Block {
            visible: line.status !== ""
            height: 22
            pad: 6
            size: 10
            text: line.status === "out" ? "OUT" : line.status === "finished" ? "FIN" : line.car.pit ?? ""
            color: line.status === "out" ? hud.muted : line.status === "finished" ? "white" : "#00ccee"
            ink: line.status === "out" ? "white" : "black"
        }
    }
    /// A letter and a lap time
    component TimeRow: Rectangle {
        id: time

        property string letter
        property string value
        property color ink: "white"
        property bool wrong: false

        width: 244
        height: 22
        color: hud.ground
        Word { x: 8; anchors.verticalCenter: parent.verticalCenter; text: time.letter; color: time.ink; opacity: 0.85 }
        Row {
            x: 236 - width
            height: 22
            spacing: 6
            Word { anchors.verticalCenter: parent.verticalCenter; text: time.value; color: time.ink }
            Wrong { visible: time.wrong; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    /// The lap doesn't count
    component Wrong: Ui.Badge { text: "Invalid"; tone: "bad"; variant: "solid"; size: "hud"; icon: "trackLimits" }

    Corner {
        id: left_

        objectName: "tinyLeft"
        sheet: hud
        part: "top-left"
        width: 244
        height: leftRows.height

        Column {
            id: leftRows

            spacing: 4

            Row {
                objectName: "tinySession"
                visible: hud.on("session")
                spacing: 2

                Block { text: hud.racing ? "RACE" : hud.model.session; capital: Font.AllUppercase }
                Block { text: hud.others.clock; color: hud.purple }
                Block { objectName: "tinyLap"; text: "L " + (hud.others.lap.lap ?? 1) + (hud.others.lap.of > 0 ? "/" + hud.others.lap.of : ""); color: hud.teal }
                Block { visible: hud.racing; text: hud.racing ? "P" + hud.race.position + "/" + hud.race.field : ""; color: hud.groundDark }
                Block {
                    visible: hud.others.strikes.any === true
                    pad: 6
                    text: "T " + hud.others.strikes.count + (hud.others.strikes.of > 0 ? "/" + hud.others.strikes.of : "")
                    color: hud.others.strikes.near ? hud.red : hud.amber
                    ink: "black"
                }
            }
            Column {
                visible: hud.racing && (hud.list === "standings" || hud.list === "both")
                spacing: 1

                Repeater {
                    model: hud.others.order.length

                    CarRow {
                        required property int index
                        objectName: "tinyOrder"
                        ordered: true
                        car: hud.others.order[index] ?? ({})
                    }
                }
            }
            Column {
                visible: hud.racing && (hud.list === "relative" || hud.list === "both")
                spacing: 1

                Repeater {
                    model: hud.others.near.length

                    CarRow {
                        required property int index
                        objectName: "tinyNear"
                        car: hud.others.near[index] ?? ({})
                    }
                }
            }
            Column {
                objectName: "tinyTiming"
                visible: !hud.racing && hud.on("timing")
                spacing: 2

                Column {
                    spacing: 1
                    // The best of the session is the player's: nobody else is there
                    TimeRow { letter: "S"; value: hud.model.best; ink: "#44ddff" }
                    TimeRow { letter: "B"; value: hud.model.best; ink: "black"; color: "white" }
                    TimeRow { letter: "L"; value: hud.model.last; ink: hud.model.lastInvalid ? "#ff6600" : "white" }
                    TimeRow { letter: "C"; value: hud.model.lapClock; ink: hud.model.lapInvalid ? Ui.Theme.loss : "#88ff88"; wrong: hud.model.lapInvalid }
                    TimeRow { letter: "E"; value: hud.model.predicted; ink: "#ffff88" }
                    TimeRow { visible: hud.model.optimal !== "" && !hud.model.optimal.startsWith("-"); letter: "I"; value: hud.model.optimal; ink: "#ee77ff" }
                }
                Row {
                    spacing: 2
                    Repeater {
                        model: 3

                        Rectangle {
                            id: sector

                            required property int index
                            readonly property var read: hud.tables.sectors[index] ?? ({ state: "toCome" })
                            readonly property bool done: read.state === "done"
                            readonly property color ink: read.state === "toCome" ? hud.dim : "white"

                            width: 80
                            height: 22
                            color: read.mark === "best" ? hud.purple : read.mark === "pb" ? "#eb008800" : read.mark === "slower" ? "#eb887700" : hud.ground
                            Word { x: 6; anchors.verticalCenter: parent.verticalCenter; text: "S" + (sector.index + 1); size: 10; color: sector.ink; opacity: 0.8 }
                            Word { x: 74 - width; anchors.verticalCenter: parent.verticalCenter; text: sector.done ? sector.read.time : "--.---"; size: 11; color: sector.ink }
                        }
                    }
                }
                Column {
                    visible: hud.others.laps.length > 0
                    spacing: 1
                    Repeater {
                        model: Math.min(hud.low ? 1 : 3, hud.others.laps.length)

                        Rectangle {
                            id: driven

                            required property int index
                            readonly property var lap: hud.others.laps[index] ?? ({ valid: true })

                            width: 244
                            height: 20
                            color: hud.groundAlt
                            component Told: Word { anchors.verticalCenter: parent.verticalCenter; size: 11; font.strikeout: !driven.lap.valid }
                            Told { x: 6; text: "L" + (driven.lap.lap ?? ""); color: hud.dim }
                            Told { x: 168 - width; text: driven.lap.delta ?? ""; color: !driven.lap.valid || driven.lap.best || driven.lap.delta === "---" ? hud.dim : driven.lap.faster ? Ui.Theme.gain : Ui.Theme.loss }
                            Told { x: 238 - width; text: driven.lap.time ?? ""; color: driven.lap.valid && driven.lap.best ? Ui.Theme.best : "white" }
                        }
                    }
                }
            }
        }
    }
    // ---- Top centre: the delta, and the flags ----
    Corner {
        id: middle

        sheet: hud
        part: "top-center"
        visible: hud.middling
        width: 264
        height: middleRows.height

        Column {
            id: middleRows

            width: 264
            spacing: 4

            Column {
                objectName: "tinyDelta"
                visible: hud.strip
                width: 264
                spacing: 2

                Rectangle {
                    readonly property var bar: hud.others.bar
                    width: 264
                    height: 12
                    color: hud.ground
                    Rectangle {
                        visible: parent.bar.known === true && parent.bar.width > 0.2
                        x: 264 * (parent.bar.from ?? 50) / 100
                        width: 264 * (parent.bar.width ?? 0) / 100
                        height: 12
                        color: parent.bar.gain ? Ui.Theme.gain : Ui.Theme.loss
                    }
                    Rectangle { x: 131.25; width: 1.5; height: 12; color: "#bfffffff" }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    height: 28
                    spacing: 2
                    Block { width: Math.max(92, natural + 20); height: 28; size: 15; text: hud.model.delta; ink: hud.model.lapInvalid ? Ui.Theme.loss : hud.model.deltaColor }
                    Rectangle { visible: hud.model.lapInvalid; width: 78; height: 28; color: hud.ground; Wrong { anchors.centerIn: parent } }
                    Rectangle {
                        visible: !hud.model.lapInvalid && hud.others.bar.known === true && !hud.model.predicted.startsWith("-")
                        width: guess.width + 16
                        height: 28
                        color: hud.groundAlt
                        Row {
                            id: guess
                            x: 8
                            height: 28
                            spacing: 6
                            Word { anchors.verticalCenter: parent.verticalCenter; text: "EST"; size: 10; color: hud.dim }
                            Word { anchors.verticalCenter: parent.verticalCenter; text: hud.model.predicted; color: "#ffff88" }
                        }
                    }
                }
            }
            Row {
                id: flagRow
                visible: hud.middling && hud.on("flag") && hud.others.flags.length > 0
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 2
                Repeater {
                    model: hud.others.flags.length

                    Block {
                        required property int index
                        readonly property var flag: hud.others.flags[index] ?? ({})
                        objectName: "tinyFlag"
                        pad: 10
                        text: flag.word ?? ""
                        capital: Font.AllUppercase
                        color: flag.fill ?? "transparent"
                        ink: "black"
                    }
                }
            }
        }
    }

    // ---- Top right: map, corner, weather, damage ----
    Corner {
        sheet: hud
        part: "top-right"
        visible: hud.middling
        width: 196
        height: rightRows.height

        Column {
            id: rightRows

            width: 196
            spacing: 4

            Rectangle {
                objectName: "tinyMap"
                visible: hud.on("trackMap") && hud.model.mapPath !== ""
                width: 196
                height: 146
                color: "#9e222222"
                TrackMap {
                    anchors.centerIn: parent
                    model: hud.model
                    boxWidth: 184
                    boxHeight: 134
                    padUnits: 64
                    localSize: 134
                    roadWidth: lineWidth + 14 * unit
                    lineWidth: 20 * unit
                    startWidth: 14 * unit
                    startReach: 26 * unit
                    roadColour: "black"
                    lineColour: "white"
                    startColour: "#ff4422"
                    startRim: false
                    dot: 22 * unit
                    plainDot: dot
                    ownDot: 28 * unit
                    rim: 6 * unit
                    numbered: () => false
                    halo: false
                    ownColour: "#ff4422"
                    ownRim: "white"
                    ownRimWidth: 8 * unit
                    carColour: car => car.leads ? "#88ff00" : car.inPits ? "#888888" : car.laps > 0 ? hud.lapsAhead : car.laps < 0 ? hud.lapsBehind : "white"
                    ownNumber: false
                    retired: false
                    ringColour: "#73888888"
                    readonly property real unit: haloUnit
                }
            }
            Row {
                objectName: "tinyCorner"
                visible: hud.off("navigation")
                spacing: 2
                Block { id: sectorBlock; height: 22; pad: 6; size: 11; text: "S" + (hud.others.road.sector ?? 1); color: hud.groundDark }
                Block { width: 192 - sectorBlock.width - slopeBlock.width; height: 22; pad: 6; side: -1; size: 11; text: hud.others.road.turn ?? ""; ink: hud.soft }
                Block { id: slopeBlock; height: 22; pad: 6; size: 11; text: hud.others.road.slope ?? ""; color: hud.groundAlt; ink: hud.dim }
            }
            Column {
                objectName: "tinyWeather"
                visible: hud.on("weather")
                spacing: 2
                Row {
                    spacing: 2
                    Block { width: 194 - rain.width; height: 22; size: 11; text: hud.warmth(hud.day.roadTemperature) + "/" + hud.warmth(hud.day.airTemperature) }
                    Block { id: rain; height: 22; pad: 6; size: 11; text: "Rain " + (hud.others.weather.rain ?? 0) + "%"; ink: hud.others.weather.rain > 0 ? hud.lapsBehind : hud.dim }
                }
                Row {
                    spacing: 2
                    Block { width: 196 - (hourBlock.visible ? hourBlock.width + 2 : 0) - (lightBlock.visible ? lightBlock.width + 2 : 0); height: 22; size: 11; text: hud.day.roadSurface; capital: Font.AllUppercase; color: hud.groundAlt; ink: hud.others.weather.wet ? hud.lapsBehind : hud.soft }
                    Block { id: hourBlock; visible: hud.day.timePasses; height: 22; pad: 6; size: 11; text: hud.clock(hud.day.hour); color: hud.groundAlt; ink: hud.soft }
                    Block { id: lightBlock; visible: hud.day.headlights || hud.day.headlightsFlash; height: 22; pad: 6; size: 11; text: "LTS " + (hud.day.headlightsFlash ? "FLASH" : "ON"); color: hud.groundAlt; ink: hud.day.headlightsFlash ? hud.lapsBehind : "white" }
                }
            }
            Column {
                id: hurt

                readonly property var look: hud.others.damage
                objectName: "tinyDamage"
                visible: hud.on("damage") && look.percent !== undefined
                anchors.right: parent.right
                Caption { width: 86; text: "damage " + (hurt.look.percent ?? 0) + "%" }
                Rectangle {
                    width: 86
                    height: 80
                    color: hud.ground
                    Item {
                        id: car

                        // In the picture's 60 x 80
                        readonly property real k: 0.85
                        anchors.centerIn: parent
                        width: 51
                        height: 68
                        component Part: Rectangle {
                            property rect at
                            x: at.x * car.k
                            y: at.y * car.k
                            width: at.width * car.k
                            height: at.height * car.k
                        }
                        Part { at: Qt.rect(14, 4, 32, 9); color: hurt.look.front ?? "transparent" }
                        Part { at: Qt.rect(14, 16, 9, 46); color: hurt.look.left ?? "transparent" }
                        Part { at: Qt.rect(37, 16, 9, 46); color: hurt.look.right ?? "transparent" }
                        Part { at: Qt.rect(25, 16, 10, 46); color: "#555555" }
                        Part { at: Qt.rect(14, 65, 32, 9); color: hurt.look.rear ?? "transparent" }
                        Repeater {
                            model: 4
                            Part {
                                required property int index
                                at: Qt.rect(index % 2 === 0 ? 4 : 49, index < 2 ? 15 : 47, 7, 16)
                                color: (hurt.look.wheels ?? [])[index] ?? "transparent"
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- The middle: the radar ----
    Item {
        id: radar

        objectName: "tinyRadar"
        opacity: hud.on("radar") && (hud.settings["hud.radar"] ?? true) ? hud.model.radarOpacity : 0
        visible: opacity > 0
        width: ({ small: 128, large: 196 })[hud.settings["hud.tinyPedal.radarSize"]] ?? 156
        height: width
        x: (hud.width - width) / 2
        y: hud.height * 0.53 - height / 2
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
        RadarItem {
            anchors.fill: parent
            guise: "tinypedal"
            detail: Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom left: fuel, stop, tyres and the rest for an engineer ----
    /// Four values in a row, each wheel's
    component Four: Column {
        id: four

        property string title
        property Component cell
        Caption { width: 198; text: four.title }
        Row {
            spacing: 1
            Repeater {
                model: 4
                Loader {
                    id: slot
                    required property int index
                    readonly property var tyre: hud.others.tyres[index] ?? ({ strips: [] })
                    readonly property var wheel: hud.others.wheels[index] ?? ({})
                    width: 48.75
                    sourceComponent: four.cell
                    onLoaded: {
                        item.width = 48.75;
                        item.tyre = Qt.binding(() => slot.tyre);
                        item.wheel = Qt.binding(() => slot.wheel);
                    }
                }
            }
        }
    }
    component WheelCell: Rectangle {
        property var tyre
        property var wheel
        height: 20
        color: hud.ground
    }
    component Third: Block { width: 66; height: 22 }
    component Captions: Row {
        id: heads
        property var words: []
        Repeater { model: 3; Caption { required property int index; width: 66; text: heads.words[index] } }
    }

    Corner {
        id: engineer

        readonly property bool main: (hud.on("fuel") && hud.timed) || (hud.off("pitEstimate") && hud.others.pit.box !== undefined) || hud.on("tyreTemp") || hud.on("tyreWear")
                                     || hud.on("brakeTemp") || hud.off("tyrePressure") || hud.off("brakePressure") || hud.off("wheelTelemetry") || hud.off("suspension")

        objectName: "tinyEngineer"
        sheet: hud
        part: "bottom-left"
        visible: hud.roomy && (main || hud.off("frictionCircle"))
        width: Math.max(columns.width, 1)
        height: columns.height

        Row {
            id: columns

            spacing: 6

            Column {
                visible: engineer.main
                anchors.bottom: parent.bottom
                spacing: 4

                Column {
                    id: fuel

                    readonly property var now: hud.others.fuel
                    objectName: "tinyFuel"
                    visible: hud.on("fuel") && hud.timed
                    Captions { words: ["fuel", "used", fuel.now.missing !== undefined ? "refuel" : "end"] }
                    Row {
                        Third { text: fuel.now.left ?? ""; color: fuel.now.low ? hud.red : hud.green }
                        Third { text: fuel.now.perLap || "-.-"; color: "#f2ffffff"; ink: "#555555" }
                        Third {
                            text: fuel.now.missing ?? fuel.now.end ?? ""
                            color: fuel.now.missing === undefined ? hud.muted : fuel.now.short ? hud.red : hud.green
                        }
                    }
                    Rectangle {
                        width: 198
                        height: 6
                        color: hud.ground
                        Rectangle { width: 198 * (fuel.now.share ?? 0); height: 6; color: "white" }
                        Rectangle { x: 198 * (fuel.now.start ?? 0) - 2; width: 2; height: 6; color: "#ff4400" }
                    }
                    Row {
                        Third { text: fuel.now.laps || "-.-"; color: hud.groundDark; ink: hud.soft }
                        Third { text: fuel.now.minutes ?? ""; color: hud.groundDark; ink: hud.soft }
                        Third { text: fuel.now.end ?? ""; color: hud.muted; ink: hud.soft }
                    }
                    Captions { words: ["laps", "mins", "end"] }
                }
                Column {
                    objectName: "tinyStop"
                    visible: hud.off("pitEstimate") && hud.others.pit.box !== undefined
                    Captions { words: ["box", "stop", "next"] }
                    Row {
                        spacing: 1
                        component Stop: Block { width: 65.33; height: 20; size: 11 }
                        Stop { text: hud.others.pit.box ?? ""; capital: Font.AllUppercase; color: hud.others.pit.active ? hud.green : hud.ground; ink: hud.others.pit.active ? "white" : hud.dim }
                        Stop { text: hud.others.pit.stop ?? "" }
                        Stop { text: hud.others.pit.letter ?? ""; color: hud.groundAlt; ink: hud.others.pit.colour ?? "white" }
                    }
                }
                Column {
                    visible: hud.on("tyreTemp") || hud.on("tyreWear") || hud.on("brakeTemp")
                    spacing: 2

                    Grid {
                        objectName: "tinyTyres"
                        visible: hud.on("tyreTemp")
                        columns: 2
                        columnSpacing: 4
                        rowSpacing: 1
                        Repeater {
                            model: 4

                            Row {
                                id: tyre

                                required property int index
                                readonly property var strips: hud.others.tyres[index]?.strips ?? []

                                spacing: 1
                                layoutDirection: index % 2 === 0 ? Qt.LeftToRight : Qt.RightToLeft
                                // Both from left to right, the letter inside
                                Repeater {
                                    model: 3
                                    Block {
                                        required property int index
                                        readonly property var strip: tyre.strips[tyre.index % 2 === 0 ? index : 2 - index] ?? ({})
                                        width: 26
                                        height: 20
                                        size: 10
                                        text: strip.temp ?? ""
                                        color: strip.fill ?? "transparent"
                                        ink: strip.ink ?? "white"
                                    }
                                }
                                Block { width: 16; height: 20; size: 10; text: hud.others.compound.letter ?? ""; ink: hud.others.compound.colour ?? "white" }
                            }
                        }
                    }
                    Four {
                        visible: hud.on("tyreWear")
                        title: "tyre wear"
                        cell: WheelCell { id: wear; Word { anchors.centerIn: parent; size: 11; text: (wear.tyre?.life ?? "") + "%"; color: wear.tyre?.life <= 30 ? "#ff2200" : "#22cc22" } }
                    }
                    Four {
                        visible: hud.on("brakeTemp")
                        title: "brakes"
                        cell: WheelCell { id: disc; height: 18; color: disc.tyre?.brakeFill ?? "transparent"; Word { anchors.centerIn: parent; size: 10; text: disc.tyre?.brake ?? ""; color: disc.tyre?.brakeInk ?? "white" } }
                    }
                }
                Four {
                    objectName: "tinyPressure"
                    visible: hud.off("tyrePressure")
                    title: "pressure (" + hud.model.pressureUnit + ")"
                    cell: WheelCell {
                        id: air
                        height: 25
                        Word { x: (parent.width - width) / 2; y: 7 - height / 2; size: 10; text: air.tyre?.pressure ?? ""; color: air.tyre?.pressureInk ?? "white" }
                        Word { x: (parent.width - width) / 2; y: 18.5 - height / 2; size: 9; text: air.tyre?.offset ?? ""; color: hud.dim }
                    }
                }
                Four {
                    visible: hud.off("brakePressure")
                    title: "brk press"
                    cell: WheelCell {
                        id: pad
                        Rectangle {
                            y: 20 - height
                            width: parent.width
                            height: 20 * (pad.wheel?.brake ?? 0)
                            opacity: 0.78
                            color: pad.wheel?.abs ? hud.blue : "#ff2200"
                        }
                        Word { anchors.centerIn: parent; size: 10; text: Math.round((pad.wheel?.brake ?? 0) * 100) }
                    }
                }
                Four {
                    visible: hud.off("wheelTelemetry")
                    title: "load / slip"
                    cell: WheelCell {
                        id: load
                        height: 25
                        Word { x: (parent.width - width) / 2; y: 7 - height / 2; size: 10; text: (load.wheel?.load ?? 0) + "%" }
                        Word { x: (parent.width - width) / 2; y: 18.5 - height / 2; size: 9; text: (load.wheel?.angle ?? 0) + "°"; color: load.wheel?.slips ? "#ff00ff" : load.wheel?.slides ? hud.amber : hud.dim }
                    }
                }
                Column {
                    objectName: "tinyRide"
                    visible: hud.off("suspension")
                    Rectangle {
                        width: 198
                        height: 13
                        color: hud.caption
                        Word { x: 6; anchors.verticalCenter: parent.verticalCenter; size: 9; text: "ride mm"; color: hud.captionInk }
                        Word { x: 192 - width; anchors.verticalCenter: parent.verticalCenter; size: 9; text: "rake " + (hud.others.forces.rake >= 0 ? "+" : "") + (hud.others.forces.rake ?? 0) + "mm"; color: hud.captionInk }
                    }
                    Row {
                        spacing: 1
                        Repeater {
                            model: 4
                            Block {
                                required property int index
                                readonly property var wheel: hud.others.wheels[index] ?? ({})
                                width: 48.75
                                height: 20
                                size: 10
                                text: wheel.height ?? ""
                                ink: wheel.low ? hud.red : hud.soft
                            }
                        }
                    }
                }
            }
            Column {
                id: circle

                /// 3.5 G on 40 of the picture's units
                readonly property real reach: 40 / 3.5
                readonly property var now: hud.others.forces
                function held(g) { return Math.max(-40, Math.min(40, (g ?? 0) * reach)); }

                objectName: "tinyForces"
                visible: hud.off("frictionCircle")
                anchors.bottom: parent.bottom
                spacing: 2

                Rectangle {
                    x: 1
                    width: 96
                    height: 96
                    radius: 48
                    antialiasing: true
                    color: hud.ground
                    component Ring: Rectangle {
                        property real r
                        anchors.centerIn: parent
                        width: 2 * r
                        height: width
                        radius: r
                        antialiasing: true
                        color: "transparent"
                        border.width: 1
                        border.color: "#8c666666"
                    }
                    Ring { r: circle.reach }
                    Ring { r: 2 * circle.reach; border.color: "#59666666" }
                    Ring { r: 3 * circle.reach }
                    Rectangle { anchors.centerIn: parent; width: 84; height: 1; color: "#80666666" }
                    Rectangle { anchors.centerIn: parent; width: 1; height: 84; color: "#80666666" }
                    Ring { r: Math.min(42, (circle.now.peak ?? 0) * circle.reach); visible: r > 2; border.color: "#73ffaa00" }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: "#8cffffff"
                            strokeWidth: 1.2
                            startX: 48
                            startY: 48
                            PathLine { x: 48 + circle.held(circle.now.side); y: 48 + circle.held(circle.now.along) }
                        }
                    }
                    Rectangle {
                        x: 48 + circle.held(circle.now.side) - width / 2
                        y: 48 + circle.held(circle.now.along) - height / 2
                        width: 9.5
                        height: width
                        radius: width / 2
                        antialiasing: true
                        color: "#ff4422"
                        border.width: 1.1
                        border.color: "white"
                    }
                }
                Grid {
                    columns: 2
                    columnSpacing: 1
                    rowSpacing: 1
                    Caption { width: 48.5; height: 12; size: 8; text: "LAT" }
                    Caption { width: 48.5; height: 12; size: 8; text: "LNG" }
                    Block { width: 48.5; height: 18; size: 10; text: Math.abs(circle.now.side ?? 0).toFixed(1) + "G" }
                    Block { width: 48.5; height: 18; size: 10; text: (circle.now.along >= 0 ? "+" : "") + (circle.now.along ?? 0).toFixed(1) + "G" }
                }
            }
        }
    }

    // ---- Bottom centre: rev lights, gear, trail, pedals, wheel, electronics ----
    readonly property var zones: ({ normal: "transparent", safe: "#f0ff2200", redline: "#f000ffff", over: "#f0ff00ff" })
    readonly property string zone: others.revs.zone ?? "normal"

    /// The pedal as it stands beside what the car makes of it, with a cap for all the way down
    component Bar: Rectangle {
        id: bar

        property real raw: 0
        property real through: 0
        property color ink
        property bool clips: false

        width: 15
        height: 68
        color: hud.ground
        Rectangle { width: 15; height: 4; color: bar.clips ? hud.amber : bar.raw >= 0.995 ? bar.ink : "transparent" }
        Rectangle { y: 6; width: 5; height: 62; color: "#40000000" }
        Rectangle { y: 68 - height; width: 5; height: 62 * Math.max(0, Math.min(1, bar.raw)); opacity: 0.65; color: bar.clips ? hud.amber : bar.ink }
        Rectangle { x: 5; y: 68 - height; width: 10; height: 62 * Math.max(0, Math.min(1, bar.through)); color: bar.clips ? hud.amber : bar.ink }
    }
    component Dial: Column {
        id: dial

        property string word
        property string value
        property color fill: hud.ground
        property color ink: "white"

        Caption { id: title; width: Math.max(44, inner.natural + 12, natural + 12); text: dial.word }
        Block { id: inner; width: title.width; height: 20; size: 11; text: dial.value; color: dial.fill; ink: dial.ink }
    }

    Corner {
        id: centre

        objectName: "tinyCentre"
        sheet: hud
        part: "bottom-center"
        visible: hud.on("rpmLed") || hud.on("gear") || hud.on("trailing") || hud.on("pedal") || hud.on("steeringWheel") || hud.off("steeringMeter") || hud.on("onboard")
        width: centreRows.width
        height: centreRows.height

        Column {
            id: centreRows

            spacing: 4

            Rectangle {
                id: leds

                readonly property var lit: (hud.model.rpm, hud.model.revLights(10))
                objectName: "tinyLeds"
                visible: hud.on("rpmLed")
                anchors.horizontalCenter: parent.horizontalCenter
                width: 239
                height: 18
                color: "#b8111111"
                Row {
                    anchors.centerIn: parent
                    spacing: 3
                    Repeater {
                        model: 10
                        Rectangle {
                            required property int index
                            readonly property bool lit: hud.others.limiter || (leds.lit[index] ?? "transparent").a > 0
                            width: 20
                            height: 10
                            radius: 2
                            color: !lit ? "#111111" : hud.others.limiter ? "#00ff00" : hud.zone === "over" ? "#ff00ff" : hud.model.shift || hud.zone === "redline" ? "#00ffff"
                                   : index < 4 ? "#00ff00" : index < 7 ? "#ffff00" : "#ff0000"
                            border.width: 1
                            border.color: "#8c888888"
                        }
                    }
                }
            }
            Row {
                visible: hud.on("gear") || hud.on("trailing") || hud.on("pedal") || hud.on("steeringWheel")
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 3

                Row {
                    visible: hud.on("gear")
                    spacing: 2
                    Column {
                        Rectangle {
                            readonly property color ink: hud.zone === "redline" ? "black" : "white"
                            objectName: "tinyGear"
                            width: 144
                            height: 52
                            color: hud.zone === "normal" ? hud.ground : hud.zones[hud.zone]
                            Word { x: 10; anchors.verticalCenter: parent.verticalCenter; text: hud.model.gear; size: 40; color: parent.ink }
                            Word { objectName: "tinySpeed"; x: 134 - width; y: 20 - height / 2; text: String(hud.model.speed).padStart(3, "0"); size: 24; tracking: -0.025; color: parent.ink }
                            Word { x: 134 - width; y: 39 - height / 2; text: hud.model.rpm.toLocaleString(Qt.locale("en_US"), "f", 0) + " · " + hud.model.speedUnit; size: 9; color: parent.ink; opacity: 0.75 }
                        }
                        Rectangle {
                            readonly property real charge: hud.power.charge ?? 0
                            objectName: "tinyBattery"
                            visible: hud.powered
                            width: 144
                            height: 4
                            color: "#bf222222"
                            Rectangle { width: 1.44 * parent.charge; height: 4; color: parent.charge <= 10 ? "#ff2200" : parent.charge >= 95 ? "#ff44ff" : hud.power.kw < -5 ? "#44ff00" : "#00ccff" }
                        }
                        Rectangle {
                            width: 144
                            height: hud.powered ? 12 : 16
                            color: hud.groundDeep
                            Rectangle { width: 144 * (hud.others.revs.share ?? 0); height: parent.height; color: hud.zone === "normal" ? "white" : hud.zones[hud.zone] }
                        }
                    }
                    Rectangle {
                        visible: hud.others.limiter
                        width: 23
                        height: 68
                        color: "#ff2200"
                        Word { anchors.centerIn: parent; rotation: 90; text: "LIMIT"; size: 11; tracking: 0.05; color: "#111111" }
                    }
                }
                Rectangle {
                    objectName: "tinyTrail"
                    visible: hud.on("trailing") && hud.width >= 640
                    width: 220
                    height: 68
                    color: "#d6222222"
                    PedalTrailItem {
                        anchors.fill: parent
                        detail: hud.fit * Screen.devicePixelRatio
                        model: hud.model
                    }
                }
                Row {
                    objectName: "tinyPedals"
                    visible: hud.on("pedal")
                    spacing: 2
                    Bar { raw: hud.others.force.amount ?? 0; through: raw; ink: "#888888"; clips: hud.others.force.clips === true }
                    Bar { raw: hud.model.pedals.clutch; through: raw; ink: "#00c2f2" }
                    Bar { raw: hud.model.pedals.brake; through: hud.model.pedals.brakeOut; ink: "#ff2200" }
                    Bar { raw: hud.model.pedals.throttle; through: hud.model.pedals.throttleOut; ink: "#77ff00" }
                }
                Rectangle {
                    visible: hud.on("steeringWheel") && hud.middling
                    width: 68
                    height: 68
                    radius: 34
                    antialiasing: true
                    color: "#b8111111"
                    Shape {
                        id: rim

                        // The picture's 56 units on 58 px
                        anchors.centerIn: parent
                        width: 56
                        height: 56
                        scale: 58 / 56
                        rotation: (hud.model.pedals.steer ?? 0) * 270
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: "#dddddd"
                            strokeWidth: 4.5
                            fillColor: "transparent"
                            PathAngleArc { centerX: 28; centerY: 28; radiusX: 22; radiusY: 22; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: "#aaaaaa"
                            strokeWidth: 4
                            capStyle: ShapePath.RoundCap
                            fillColor: "transparent"
                            PathSvg { path: "M8 30 L21 32 M48 30 L35 32 M28 36 L28 48" }
                        }
                        ShapePath {
                            strokeColor: "#dddddd"
                            strokeWidth: 2.5
                            fillColor: "#222222"
                            PathAngleArc { centerX: 28; centerY: 28; radiusX: 7; radiusY: 7; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: "transparent"
                            fillColor: "#dd2200"
                            PathSvg { path: "M25.5 2.5 h5 v7 h-5 Z" }
                        }
                    }
                }
            }
            Row {
                objectName: "tinySteering"
                readonly property real steer: hud.model.pedals.steer ?? 0
                visible: hud.off("steeringMeter")
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 2
                Rectangle {
                    width: 180
                    height: 16
                    color: hud.ground
                    Rectangle { x: 90 + Math.min(0, parent.parent.steer) * 90; width: Math.abs(parent.parent.steer) * 90; height: 16; color: "white" }
                    Rectangle { x: 89.25; width: 1.5; height: 16; color: "#dd2200" }
                    Rectangle { x: 45; width: 1; height: 16; color: "#33ffffff" }
                    Rectangle { x: 135; width: 1; height: 16; color: "#33ffffff" }
                }
                Block { width: 54; height: 16; pad: 6; side: 1; size: 11; text: (parent.steer < 0 ? "-" : "+") + hud.model.pedals.angle }
            }
            Row {
                objectName: "tinyDials"
                visible: hud.on("onboard")
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 2
                Dial {
                    readonly property var now: hud.model.electronics[0]
                    word: "TC"
                    value: now.off ? "OFF" : now.value
                    fill: now.working ? hud.amber : hud.ground
                    ink: now.working ? "black" : "white"
                }
                Dial {
                    readonly property var now: hud.model.electronics[1]
                    word: "ABS"
                    value: now.off ? "OFF" : now.value
                    fill: now.working ? hud.blue : hud.ground
                    ink: now.working ? "black" : "white"
                }
                Dial { word: "BB"; value: hud.tables.car.bias + "%" }
                Dial { visible: Number(hud.tables.car.migration) > 0.05; word: "BM"; value: hud.tables.car.migration + "F" }
                Dial { word: "MAP"; value: hud.tables.car.map ?? "" }
                Dial { visible: hud.powered; word: "ERS"; value: Math.round(hud.power.charge ?? 0) + "%"; fill: hud.power.charge <= 10 ? "#ff2200" : "#eb2266cc" }
                Dial {
                    readonly property var flaps: hud.model.flaps
                    objectName: "tinyFlaps"
                    visible: flaps.label !== undefined
                    word: "AERO"
                    value: flaps.label ?? ""
                    fill: flaps.open ? "#44ff00" : flaps.armed ? "#00ccff" : hud.ground
                    ink: flaps.open || flaps.armed ? "black" : "#aaaaaa"
                }
            }
        }
    }
}
