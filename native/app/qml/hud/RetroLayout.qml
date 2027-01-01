// After Retro UI by toastbuilds (https://github.com/toastbuilds/assetto-corsa-retro-engineering-hud), under the MIT licence,
// Copyright (c) 2026 Kevin, by way of the web version's RetroHud.tsx; its delta bar is credited to the CMRT Retro Delta Bar
// contributors, its relative panel to Kevin / yukkine0704 (Retro Engineering Leaderboard). See THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui

// Warm graphite instruments with cream figures and bronze rules. Top left who is near on the road, or in practice the laps;
// top centre the delta; top right the circuit and the weather; bottom left the tyres round the car; bottom centre a round dial.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property QtObject tables: model.tables
    readonly property bool low: height <= 600
    readonly property bool middling: width >= 768
    readonly property bool wide: width >= 1280
    readonly property bool strip: middling && (settings["hud.deltaBar"] ?? true)

    readonly property color hollow: "#f50b0907"
    readonly property color surface: "#f515110d"
    readonly property color panel: "#ee0d0b09"
    readonly property color raised: "#f21a130e"
    readonly property color metal: "#545149"
    readonly property color bronze: "#76542c"
    readonly property color bronzeSoft: "#604523"
    readonly property color bronzeDim: "#332519"
    readonly property color cream: "#f2dbae"
    readonly property color second: "#987a4c"
    readonly property color amber: "#ffc46b"
    readonly property color sky: "#68b7d6"
    readonly property color skyDim: "#29565c"
    readonly property color red: "#d84b3e"
    readonly property color redDim: "#521b18"
    readonly property color dark: "#2a2117"

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: dial.height
    bottomWidth: dial.width
    leftTaken: low ? 0 : tyres.height
    topEnd: strip ? bar.y + (bar.height + 14) * fit : 0
    extraY: edge + (corner.height + 8) * fit
    extraWidth: corner.width
    ownRadar: true
    ownDamage: true

    Binding {
        target: hud.others
        property: "nearEach"
        value: hud.low ? 2 : 3
    }

    component Word: Tight {
        weight: 400
        color: hud.cream
        size: 14
    }
    component Tag: Word { size: 9; tracking: 0.08; color: hud.second; font.capitalization: Font.AllUppercase }
    /// The instruments' plate, with its corners cut
    component Frame: CutPlate {
        property real cut: 9
        fill: hud.panel
        edge: hud.bronze
        topLeft: cut
        topRight: cut
        bottomLeft: cut
        bottomRight: cut
    }
    component Well: Frame { cut: 5; fill: hud.hollow; edge: hud.bronzeSoft }

    function cutRect(x, y, w, h, c) {
        return `M${x + c} ${y}H${x + w - c}L${x + w} ${y + c}V${y + h - c}L${x + w - c} ${y + h}H${x + c}L${x} ${y + h - c}V${y + c}Z`;
    }
    function broken(level) {
        return level < 0.05 ? Ui.Theme.line : level < 0.35 ? Ui.Theme.fog : level < 0.7 ? Ui.Theme.caution : Ui.Theme.loss;
    }

    // ---- Top left: near on the road, or the laps ----
    component Sectors: Row {
        id: boxes

        spacing: 4
        Repeater {
            model: 3

            Well {
                id: box

                required property int index
                readonly property var read: hud.tables.sectors[index] ?? ({ state: "toCome" })
                readonly property bool now: read.state === "running"

                width: (boxes.width - 8) / 3
                height: 26
                edge: now ? hud.cream : hud.bronzeDim
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Word { text: "S" + (box.index + 1); size: 10; color: box.now ? hud.cream : hud.second }
                    Rectangle { visible: box.now; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 4; radius: 2; color: hud.cream }
                    Word { visible: box.read.state === "done"; text: box.read.time ?? ""; size: 10; color: box.read.colour ?? "white" }
                }
                Rectangle { visible: box.read.state === "done"; x: 5; y: 22; width: parent.width - 10; height: 2; color: box.read.colour ?? "transparent" }
            }
        }
    }
    component Record: Well {
        id: record

        property string word
        property string time
        property color ink
        width: 139
        height: 45
        Tag { x: 9; y: 7; text: record.word }
        Rectangle { x: 9; y: 20.5; width: 3; height: 16; color: record.ink }
        Word { x: 18; y: 20; text: record.time; size: 17 }
    }

    Corner {
        id: corner

        sheet: hud
        part: "top-left"
        width: hud.width >= 1024 ? 300 : hud.middling ? 256 : 220
        height: hud.racing ? near.height : laps.height

        Frame {
            id: near

            objectName: "retroNear"
            visible: hud.racing
            width: parent.width
            height: relative.height + 18
            cut: 12
            edge: hud.metal

            Column {
                id: relative

                x: 9
                y: 9
                width: parent.width - 18
                spacing: 8

                Row {
                    visible: hud.middling
                    spacing: 6
                    Record { width: (relative.width - 6) / 2; word: "Session best"; time: hud.others.everybodysBest; ink: Ui.Theme.best }
                    Record { width: (relative.width - 6) / 2; word: "Your best"; time: hud.others.best; ink: Ui.Theme.gain }
                }
                Item {
                    visible: hud.others.lap.timed === true
                    width: parent.width
                    height: 17
                    Tag { x: 8; anchors.bottom: parent.bottom; text: "Time left" }
                    Word { x: parent.width - 8 - width; text: hud.others.clock; size: 17 }
                }
                Column {
                    width: parent.width

                    Item {
                        width: parent.width
                        height: 20
                        Word { x: 8; y: 2; text: "POS"; size: 11; color: hud.second }
                        Word { x: 42; y: 2; text: "DRIVER"; size: 11; color: hud.second }
                        Word { x: parent.width - 8 - width; y: 2; text: "GAP"; size: 11; color: hud.second }
                    }
                    Repeater {
                        model: hud.others.near.length

                        Rectangle {
                            id: row

                            required property int index
                            readonly property var car: hud.others.near[index] ?? ({})

                            objectName: "retroRow"
                            width: relative.width
                            height: 22
                            color: car.player ? "#5e4319" : "transparent"
                            Rectangle { y: 2; width: 3; height: 18; color: row.car.colour ?? "transparent" }
                            Word { x: 8; anchors.verticalCenter: parent.verticalCenter; text: row.car.position ?? "" }
                            Word { x: 42; anchors.verticalCenter: parent.verticalCenter; text: row.car.code ?? ""; color: row.car.laps > 0 ? hud.sky : row.car.laps < 0 ? hud.second : hud.cream }
                            Word { x: parent.width - 8 - width; anchors.verticalCenter: parent.verticalCenter; text: row.car.gap ?? "" }
                        }
                    }
                }
                Sectors { width: parent.width }
            }
        }

        Column {
            id: laps

            objectName: "retroLaps"
            visible: !hud.racing
            width: parent.width
            spacing: 6

            Frame {
                width: parent.width
                height: 60
                cut: 12
                fill: hud.raised
                Row {
                    anchors.centerIn: parent
                    spacing: 12
                    Word { objectName: "retroClock"; text: hud.model.lapClock; size: 32; color: hud.model.lapInvalid ? Ui.Theme.loss : hud.cream }
                    Word { visible: hud.model.lapInvalid; anchors.verticalCenter: parent.verticalCenter; text: "INVALID"; size: 11; color: Ui.Theme.loss }
                }
            }
            Row {
                spacing: 6
                Well { width: 42; height: 32; Word { anchors.centerIn: parent; text: String(hud.others.lap.lap ?? 1).padStart(2, "0"); size: 15 } }
                Well {
                    width: laps.width - 48
                    height: 32
                    edge: hud.bronzeDim
                    Row {
                        x: 5
                        y: 5
                        spacing: 2
                        Repeater {
                            model: 16
                            Rectangle { required property int index; width: (laps.width - 88) / 16; height: 22; color: index < (hud.others.lap.done ?? 0) ? hud.skyDim : hud.dark }
                        }
                    }
                }
            }
            Frame {
                visible: hud.others.laps.length === 0
                width: parent.width
                height: 32
                cut: 5
                fill: "#f02c2112"
                edge: hud.bronzeDim
                Word { x: 13; anchors.verticalCenter: parent.verticalCenter; text: "No laps yet"; size: 12; color: hud.second }
            }
            Repeater {
                model: Math.min(hud.low ? 3 : 6, hud.others.laps.length)

                Row {
                    id: driven

                    required property int index
                    readonly property var lap: hud.others.laps[index] ?? ({ valid: true })
                    readonly property bool best: lap.best === true && lap.valid

                    objectName: "retroLapRow"
                    spacing: 6
                    Well { width: 42; height: 32; Word { anchors.centerIn: parent; text: String(driven.lap.lap ?? "").padStart(2, "0"); size: 15 } }
                    Frame {
                        width: laps.width - 48
                        height: 32
                        cut: 5
                        fill: "#f02c2112"
                        edge: hud.bronzeDim
                        Rectangle { x: 11; y: 8; width: 3; height: 16; color: driven.best ? Ui.Theme.best : hud.amber }
                        Word { x: 24; anchors.verticalCenter: parent.verticalCenter; text: driven.lap.time ?? ""; size: 16; color: driven.lap.valid ? hud.cream : hud.second; font.strikeout: !driven.lap.valid }
                        Word {
                            x: parent.width - 11 - width
                            anchors.verticalCenter: parent.verticalCenter
                            text: driven.best ? "BEST" : driven.lap.valid ? "" : "CUT"
                            size: 10
                            color: driven.best ? Ui.Theme.best : Ui.Theme.loss
                        }
                    }
                }
            }
        }
    }

    // ---- Top centre: the delta ----
    Corner {
        id: bar

        objectName: "retroDelta"
        sheet: hud
        part: "top-center"
        visible: hud.strip
        width: hud.wide ? 460 : 224
        height: 98

        Frame {
            anchors.fill: parent
            cut: 12

            Well {
                id: scale

                // Lost to the left, gained to the right, a second each way
                readonly property bool known: hud.others.bar.known === true
                readonly property real at: known ? 0.5 - Math.max(-1, Math.min(1, hud.model.deltaSeconds)) / 2 : 0.5

                x: 7
                y: 7
                width: parent.width - 14
                height: 22
                Repeater {
                    model: 17
                    Rectangle { required property int index; readonly property real tall: index % 4 === 0 ? 10 : 6; x: 1 + index / 16 * (scale.width - 3); y: 17 - tall; width: 1; height: tall; color: hud.bronzeSoft }
                }
                Rectangle { visible: scale.known; x: 1 + Math.min(scale.at, 0.5) * (scale.width - 2); y: 5; width: Math.abs(scale.at - 0.5) * (scale.width - 2); height: 12; opacity: 0.45; color: hud.model.deltaColor }
                Rectangle { visible: scale.known; x: Math.max(1, Math.min(scale.width - 5, scale.at * scale.width - 2)); y: 3; width: 4; height: 16; color: hud.model.deltaColor }
                Rectangle { x: scale.width / 2 - 1; y: 1; width: 2; height: 20; color: hud.cream }
            }
            Frame {
                x: 7
                y: 35
                width: hud.wide ? 180 : parent.width - 14
                height: 56
                fill: hud.raised
                Word { objectName: "retroDeltaText"; anchors.horizontalCenter: parent.horizontalCenter; y: 8.5; text: hud.others.delta; size: 26; color: hud.model.deltaColor }
                Tag { anchors.horizontalCenter: parent.horizontalCenter; y: 38.5; text: "Live delta" }
            }
            Frame {
                visible: hud.wide
                x: 193
                y: 35
                width: parent.width - 200
                height: 56
                edge: hud.bronzeDim
                component Said: Word { size: 11 }
                Said { x: 11; y: 13; text: "S0" + (hud.others.lap.sector ?? 1) + " / 03"; color: hud.amber }
                Said { id: now; x: 75; y: 13; text: "CUR" }
                Said { x: now.x + now.width + 7; y: 13; text: hud.model.lapClock; color: hud.model.lapInvalid ? Ui.Theme.loss : hud.cream }
                Said { visible: hud.model.lapInvalid; x: 168; y: 13; text: "INVALID"; color: Ui.Theme.loss }
                Said { x: 11; y: 32; text: "LAP " + String(hud.others.lap.lap ?? 1).padStart(2, "0"); color: hud.sky }
                Said { x: 75; y: 32; text: "PB " + hud.others.best; color: hud.sky }
                Said { id: all; x: 168; y: 32; text: "SES"; color: "#7ec86a" }
                Said { x: all.x + all.width + 7; y: 32; text: hud.others.everybodysBest; color: hud.others.everybodysBest.startsWith("-") ? hud.cream : Ui.Theme.best }
            }
        }
    }

    // ---- Top right: the circuit and the weather ----
    Corner {
        sheet: hud
        part: "top-right"
        visible: hud.middling
        width: 204
        height: conditions.y + conditions.height

        Frame {
            id: circuit

            readonly property real tall: hud.model.mapLocal ? 150 : 118
            objectName: "retroMap"
            width: 204
            height: tall + 47
            cut: 12
            TrackMap {
                x: (204 - width) / 2
                y: 9 + (circuit.tall - height) / 2
                model: hud.model
                boxWidth: 182
                boxHeight: 118
                padUnits: 60
                localSize: 150
                lineColour: hud.cream
                lineWidth: 16 * haloUnit
                roadWidth: lineWidth + 14 * haloUnit
                startWidth: 12 * haloUnit
                startReach: 26 * haloUnit
                startRim: false
                plainDot: 20 * haloUnit
                rim: 7 * haloUnit
                numbered: () => false
                ownDot: 26 * haloUnit
                halo: true
                ring: 0.12
            }
            Word { x: 11; y: circuit.tall + 15; text: "S0" + (hud.others.lap.sector ?? 1); size: 10; color: hud.amber }
            Word { x: 193 - width; y: circuit.tall + 15; text: hud.others.road.corner || "Straight"; size: 10; color: hud.second }
            Word { x: 11; y: circuit.tall + 29; width: 182; elide: Text.ElideRight; text: hud.others.road.name ?? ""; size: 10; color: hud.second }
        }
        Frame {
            id: conditions

            readonly property bool lights: hud.day.headlights || hud.day.headlightsFlash
            readonly property bool falls: hud.others.weather.falls === true

            objectName: "retroWeather"
            y: circuit.height + 8
            width: 204
            height: lights ? 94 : 66
            component Told: Item {
                id: told
                property string word
                property string value
                property real figure: 11
                property color ink: hud.cream
                width: 90
                height: 22
                Tag { text: told.word }
                Word { y: 11; text: told.value; size: told.figure; color: told.ink; font.capitalization: Font.AllUppercase }
            }
            Told { x: 11; y: 9; word: "Air"; value: hud.warmth(hud.day.airTemperature); figure: 13 }
            Told { x: 104; y: 9; word: "Track"; value: hud.warmth(hud.day.roadTemperature); figure: 13 }
            Told { x: 11; y: 37; word: "Surface"; value: hud.day.roadSurface; ink: hud.day.roadSurface === "dry" ? hud.cream : hud.day.roadSurface === "damp" ? hud.amber : Ui.Theme.info }
            Told { x: 104; y: 37; word: conditions.falls ? "Rain" : "Clock"; value: conditions.falls ? hud.others.weather.rain + "%" : hud.day.timePasses ? hud.clock(hud.day.hour) : "Fixed" }
            Told { visible: conditions.lights; x: 11; y: 65; word: "Lights"; value: hud.day.headlightsFlash ? "Flash" : "On"; ink: hud.day.headlightsFlash ? hud.amber : hud.cream }
        }
    }

    // ---- The middle: the radar ----
    Item {
        id: radar

        objectName: "retroRadar"
        opacity: (hud.settings["hud.radar"] ?? true) ? hud.model.radarOpacity : 0
        visible: opacity > 0
        width: 152
        height: 152
        x: (hud.width - width) / 2
        y: hud.height * 0.53 - height / 2
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
        Frame {
            readonly property int beside: Math.max(hud.model.beside.left ?? 0, hud.model.beside.right ?? 0)
            anchors.fill: parent
            cut: 12
            fill: hud.hollow
            edge: beside === 2 ? Ui.Theme.loss : beside === 1 ? hud.amber : hud.bronze
        }
        RadarItem {
            anchors.fill: parent
            anchors.margins: 1
            guise: "retro"
            detail: Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom left: the tyres round the car ----
    component Tyre: Item {
        id: tyre

        required property int at
        readonly property bool atRight: at % 2 === 1
        readonly property var read: hud.tables.tyres[at] ?? ({ life: 100 })
        readonly property var heat: hud.model.tyres[at] ?? ({})

        width: 70
        height: 58
        Column {
            x: tyre.atRight ? 22 : 48 - width
            y: 58 - height
            spacing: 2
            Row {
                anchors.right: tyre.atRight ? undefined : parent.right
                Word { text: Math.round(tyre.read.life ?? 100); size: 20 }
                Word { y: 9; text: "%"; size: 10; color: hud.second }
            }
            Word { anchors.right: tyre.atRight ? undefined : parent.right; text: tyre.read.temp ?? ""; size: 10; color: hud.second }
        }
        Item {
            x: tyre.atRight ? 0 : 56
            width: 14
            height: 58
            Word { anchors.horizontalCenter: parent.horizontalCenter; text: ["FL", "FR", "RL", "RR"][tyre.at]; size: 10 }
            Well {
                y: 14
                width: 14
                height: 44
                Rectangle { x: 3; width: 8; height: 38 * Math.max(0, Math.min(100, tyre.read.life ?? 100)) / 100; y: 41 - height; color: tyre.heat.heat ?? "transparent" }
            }
        }
    }
    Corner {
        id: tyres

        objectName: "retroTyres"
        sheet: hud
        part: "bottom-left"
        visible: !hud.low
        width: 218
        height: plate.height

        Frame {
            id: plate

            readonly property var hurt: hud.tables.damage
            readonly property bool flat: hurt.flats?.includes(true) ?? false
            readonly property bool told: hurt.overall >= 0.01 || hurt.out === true || flat
            readonly property string worst: {
                const levels = [["Front", hurt.front], ["Rear", hurt.rear], ["Left", hurt.left], ["Right", hurt.right], ["Suspension", Math.max(...(hurt.corners ?? [0]))]];
                return levels.reduce((a, b) => b[1] > a[1] ? b : a)[0];
            }

            width: 218
            height: told ? 170 : 150
            cut: 12
            Tyre { at: 0; x: 13; y: 11 }
            Tyre { at: 1; x: 135; y: 11 }
            Tyre { at: 2; x: 13; y: 81 }
            Tyre { at: 3; x: 135; y: 81 }
            Shape {
                x: 88
                y: 23
                scale: 1.04
                transformOrigin: Item.TopLeft
                preferredRendererType: Shape.CurveRenderer
                ShapePath { strokeWidth: -1; fillColor: plate.hurt.front >= 0.05 ? hud.broken(plate.hurt.front) : hud.bronze; PathSvg { path: "M20 2 L24 9 L16 9 Z" } }
                ShapePath { strokeColor: hud.metal; strokeWidth: 1.2; fillColor: hud.surface; PathSvg { path: "M13 14 L27 14 L33 26 L33 80 L28 96 L12 96 L7 80 L7 26 Z" } }
                ShapePath { strokeColor: hud.bronzeDim; strokeWidth: 1; fillColor: "transparent"; PathSvg { path: hud.cutRect(13, 34, 14, 22, 3) + hud.cutRect(14, 62, 12, 22, 3) } }
                component Band: Rectangle { property real level; visible: hud.model.damage.overall !== undefined; color: hud.broken(level ?? 0) }
                Band { x: 11; y: 13; width: 18; height: 3.5; level: plate.hurt.front ?? 0 }
                Band { x: 7.5; y: 34; width: 2.5; height: 32; level: plate.hurt.left ?? 0 }
                Band { x: 30; y: 34; width: 2.5; height: 32; level: plate.hurt.right ?? 0 }
                Band { x: 12; y: 90; width: 16; height: 4; level: plate.hurt.rear ?? 0 }
                Repeater {
                    model: 4
                    Band {
                        required property int index
                        x: index % 2 ? 33 : 4
                        y: index < 2 ? 26 : 74
                        width: 3
                        height: 9
                        level: plate.hurt.flats?.[index] ? 1 : plate.hurt.corners?.[index] ?? 0
                    }
                }
            }
            Rectangle { visible: plate.told; x: 13; y: 147; width: 192; height: 1; color: hud.bronzeDim }
            Word { visible: plate.told; x: 13; y: 153; size: 10; color: hud.second; font.capitalization: Font.AllUppercase; text: plate.flat ? "Puncture" : plate.worst }
            Word { visible: plate.told; x: 205 - width; y: 153; size: 10; text: plate.hurt.out ? "OUT" : Math.round(plate.hurt.overall * 100) + "%"; color: plate.hurt.out ? Ui.Theme.loss : hud.broken(Math.max(0.05, plate.hurt.overall ?? 0)) }
        }
    }

    // ---- Bottom centre: the dial ----
    Corner {
        id: dial

        objectName: "retroDial"
        sheet: hud
        part: "bottom-center"
        width: hud.low ? 220 : 260
        height: width

        Item {
            id: face

            // To just past where the car changes up
            readonly property real scaleEnd: Math.max(4000, Math.ceil(hud.model.fullRevs * 1.1 / 1000) * 1000)
            readonly property int steps: 44
            readonly property int redFrom: Math.floor(hud.model.fullRevs / scaleEnd * steps)
            readonly property int lit: Math.max(0, Math.min(steps, Math.round(hud.model.engineRpm / scaleEnd * steps)))
            readonly property int apart: scaleEnd / 1000 > 10 ? 2 : 1
            readonly property var pedals: hud.model.pedals

            width: 260
            height: 260
            scale: dial.width / 260
            transformOrigin: Item.TopLeft

            function polar(r, degrees) {
                const a = degrees * Math.PI / 180;
                return (130 + r * Math.sin(a)).toFixed(2) + " " + (130 - r * Math.cos(a)).toFixed(2);
            }
            function blocks(from, to) {
                let path = "";
                for (let i = from; i < to; i++) {
                    const a = -130 + i * 260 / steps + 0.8, b = -130 + (i + 1) * 260 / steps - 0.8;
                    path += `M${polar(116, a)}L${polar(116, b)}L${polar(103, b)}L${polar(103, a)}Z`;
                }
                return path;
            }

            component Drawn: ShapePath {
                id: drawn
                property string path
                strokeColor: "transparent"
                strokeWidth: 1
                PathSvg { path: drawn.path }
            }
            Rectangle { x: 0.75; y: 0.75; width: 258.5; height: 258.5; radius: width / 2; antialiasing: true; color: hud.hollow; border.width: 2.5; border.color: hud.metal }
            Rectangle { x: 6; y: 6; width: 248; height: 248; radius: 124; antialiasing: true; color: hud.surface; border.width: 1; border.color: hud.bronzeDim }
            Rectangle { x: 10; y: 10; width: 240; height: 240; radius: 120; antialiasing: true; color: "transparent"; border.width: 0.8; border.color: hud.bronzeSoft }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                Drawn { path: hud.cutRect(83, 93, 94, 86, 10); fillColor: hud.panel; strokeColor: hud.bronzeSoft }
                Drawn { path: hud.cutRect(89, 99, 82, 74, 8); fillColor: hud.hollow; strokeColor: hud.skyDim }
                Drawn { path: hud.cutRect(59, 103, 18, 68, 4) + hud.cutRect(183, 103, 18, 68, 4); fillColor: hud.panel; strokeColor: hud.bronzeSoft }
                Drawn { path: hud.cutRect(63, 190, 134, 41, 8); fillColor: hud.panel; strokeColor: hud.bronzeDim }
            }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                Drawn { path: face.blocks(0, Math.min(face.lit, face.redFrom)); fillColor: hud.model.shift ? Ui.Theme.cyan : hud.cream }
                Drawn { path: face.blocks(face.redFrom, face.lit); fillColor: hud.model.shift ? Ui.Theme.cyan : hud.red }
                Drawn { path: face.blocks(Math.min(face.lit, face.redFrom), face.redFrom); fillColor: hud.dark }
                Drawn { path: face.blocks(Math.max(face.lit, face.redFrom), face.steps); fillColor: hud.redDim }
            }
            Repeater {
                model: Math.floor(face.scaleEnd / 1000 / face.apart) + 1
                Word {
                    required property int index
                    readonly property int thousands: index * face.apart
                    readonly property real turn: (-130 + 260 * thousands * 1000 / face.scaleEnd) * Math.PI / 180
                    x: 130 + 93 * Math.sin(turn) - width / 2
                    y: 130 - 93 * Math.cos(turn) - height / 2
                    text: thousands
                    size: 13
                    color: thousands * 1000 >= hud.model.fullRevs ? hud.red : hud.cream
                }
            }
            component Middle: Word { anchors.horizontalCenter: parent.horizontalCenter }
            Middle { objectName: "retroSpeed"; y: 48; text: hud.model.speed; size: 26 }
            Middle { y: 72; text: hud.model.speedUnit; size: 12; color: hud.second }
            Rectangle { x: 104; y: 87.75; width: 52; height: 1.5; color: hud.bronzeSoft }
            Rectangle { x: 129.5; y: 86; width: 1; height: 5; color: hud.bronze }
            Rectangle { x: 130 + Math.max(-1, Math.min(1, face.pedals.steer ?? 0)) * 26 - 2.6; y: 85.9; width: 5.2; height: 5.2; radius: 2.6; antialiasing: true; color: hud.cream }
            Middle { objectName: "retroGear"; y: 103; text: hud.model.gear; size: 58; color: hud.model.shift ? Ui.Theme.cyan : hud.cream }
            Middle { objectName: "retroRpm"; y: 156; text: Math.round(hud.model.engineRpm); size: 15 }
            Middle { y: 177; text: "RPM"; size: 12; color: hud.second }
            Repeater {
                model: 10
                Item {
                    required property int index
                    y: 165 - index * 6.2
                    Rectangle { x: 63; width: 10; height: 4.6; color: parent.index < Math.round((face.pedals.brakeOut ?? 0) * 10) ? hud.red : hud.dark }
                    Rectangle { x: 187; width: 10; height: 4.6; color: parent.index < Math.round((face.pedals.throttleOut ?? 0) * 10) ? hud.sky : hud.dark }
                }
            }
            Row {
                id: cells

                readonly property var tc: hud.model.electronics[0]
                readonly property var abs: hud.model.electronics[1]
                readonly property real fuel: hud.tables.fuel.fuel ?? 0

                objectName: "retroCells"
                anchors.horizontalCenter: parent.horizontalCenter
                y: 193
                spacing: 2.5
                component Cell: CutPlate {
                    id: cell
                    property string word
                    property string value
                    property bool works: false
                    property color tone: works ? Ui.Theme.caution : "transparent"
                    width: 30
                    height: 33
                    topLeft: 5
                    topRight: 5
                    bottomLeft: 5
                    bottomRight: 5
                    fill: hud.hollow
                    edge: tone.a > 0 ? tone : hud.bronzeSoft
                    Word { anchors.horizontalCenter: parent.horizontalCenter; y: 1.5; text: cell.word; size: 12; color: cell.tone.a > 0 ? cell.tone : hud.second }
                    Word { anchors.horizontalCenter: parent.horizontalCenter; y: 23 - height / 2; text: cell.value; size: cell.value.length > 3 ? 12 : 14; color: cell.tone.a > 0 ? cell.tone : hud.cream }
                }
                Cell { word: "TC"; value: cells.tc.off ? "OFF" : cells.tc.value; works: cells.tc.working }
                Cell { word: "ABS"; value: cells.abs.off ? "OFF" : cells.abs.value; works: cells.abs.working }
                Cell { visible: hud.powered; word: "ERS"; value: Math.round(hud.power.charge ?? 0); tone: hud.power.kw > 0 ? Ui.Theme.info : "transparent" }
                Cell {
                    readonly property var flaps: hud.model.flaps
                    objectName: "retroFlaps"
                    visible: flaps.label !== undefined
                    word: flaps.onStraights ? "AERO" : "DRS"
                    value: flaps.onStraights ? (flaps.open ? "X" : "Z") : flaps.open ? "OPEN" : flaps.armed ? "ARM" : "SHUT"
                    tone: flaps.open || flaps.armed ? Ui.Theme.info : "transparent"
                }
                Cell { visible: cells.fuel > 0 && !hud.powered; word: "FUEL"; value: cells.fuel.toFixed(cells.fuel >= 10 ? 0 : 1) }
                Cell { visible: hud.model.flaps.label === undefined; word: "BB"; value: hud.tables.car.bias ?? "" }
            }
        }
    }
}
