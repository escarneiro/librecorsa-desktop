// After irDashies by tariknz and contributors (https://github.com/tariknz/irdashies), under the MIT licence, by way of the web
// version's IrDashiesHud.tsx; see THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui

// Slate panels with round corners. Top left the standings with gaps, last and best laps, or in practice the lap's timer; top
// centre the delta; top right the circuit, and in practice the weather; a round radar; bottom centre ten rev lights over the
// inputs, the gear, the wheel and the electronics.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property QtObject tables: model.tables
    readonly property bool low: height <= 600
    readonly property bool roomy: width >= 1024
    readonly property bool middling: width >= 768
    readonly property bool strip: middling && (settings["hud.deltaBar"] ?? true)

    readonly property color panel: "#e61e293b"
    readonly property color bar: "#e00f172a"
    readonly property color cell: "#c70f172a"
    readonly property color soft: "#cbd5e1"
    readonly property color dim: "#94a3b8"
    readonly property color own: "#fcd34d"

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: centre.height
    bottomWidth: centre.width
    topEnd: strip ? middle.y + (middle.height + 5) * fit : 0
    extraY: edge + (corner.height + 8) * fit
    extraWidth: roomy ? 300 : 244
    ownRadar: true
    ownInputs: true

    Binding {
        target: hud.others
        property: "orderLines"
        value: hud.low ? 6 : 10
    }

    component Word: Text {
        id: word

        property real size: 13
        property int weight: 400
        property real tracking: 0

        color: "white"
        font.family: Ui.Theme.sans
        font.pixelSize: size
        font.weight: weight
        font.variableAxes: ({ "wght": weight })
        font.features: ({ "tnum": 1 })
        font.letterSpacing: tracking * size
    }
    component Panel: Rectangle {
        color: hud.panel
        radius: 6
    }
    component Cell: Rectangle {
        color: hud.cell
        radius: 4
    }
    component Wrong: Ui.Badge { text: "Invalid"; tone: "bad"; variant: "solid"; size: "hud"; icon: "trackLimits" }
    /// A session's line: what stands in it is spread over it
    component Strip: Rectangle {
        height: 28
        radius: 4
        color: hud.bar
    }

    // ---- Top left: the standings, or the lap's timer ----
    component CarRow: Rectangle {
        id: row

        property var car: ({})
        readonly property color ink: car.player ? hud.own : car.laps < 0 ? "#60a5fa" : car.laps > 0 ? "#f87171" : "white"
        readonly property string status: car.status ?? ""

        width: parent ? parent.width : 0
        height: 26
        opacity: status === "out" ? 0.5 : 1

        Rectangle { visible: row.car.player === true; width: 24; height: 26; color: hud.own }
        Word { x: 12 - width / 2; anchors.verticalCenter: parent.verticalCenter; text: row.car.position ?? ""; weight: 600; color: row.car.player ? "#0f172a" : row.ink }
        Rectangle { x: 30; width: 4; height: 26; color: row.car.colour ?? "transparent" }
        Rectangle { x: 40; width: 44; height: 26; color: row.car.colour ? Ui.Theme.alpha(Qt.color(row.car.colour), 0.45) : "transparent" }
        Word { x: 62 - width / 2; anchors.verticalCenter: parent.verticalCenter; text: row.car.code ?? ""; size: 12; weight: 700 }
        Word {
            visible: row.status !== "finished"
            x: row.width - (hud.roomy ? 148 : 74) - width
            anchors.verticalCenter: parent.verticalCenter
            text: row.status === "out" ? "Out" : row.status === "pit" ? row.car.pit : row.car.gap ?? ""
            color: row.ink
        }
        Ui.Icon { visible: row.status === "finished"; x: row.width - (hud.roomy ? 148 : 74) - 14; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: row.ink }
        Word {
            visible: hud.roomy
            x: row.width - 74 - width
            anchors.verticalCenter: parent.verticalCenter
            text: row.car.last ?? ""
            color: row.car.fastestNow ? Ui.Theme.best : row.car.ownBest ? Ui.Theme.gain : row.ink
        }
        Word { x: row.width - 6 - width; anchors.verticalCenter: parent.verticalCenter; text: row.car.best ?? ""; color: row.car.fastest ? Ui.Theme.best : row.ink }
    }

    Corner {
        id: corner

        sheet: hud
        part: "top-left"
        width: hud.racing ? (hud.roomy ? 330 : 244) : (hud.roomy ? 300 : 244)
        height: hud.racing ? standings.height : timer.height

        Panel {
            id: standings

            objectName: "irStandings"
            visible: hud.racing
            width: parent.width
            height: rows.height + 12

            Column {
                id: rows

                x: 6
                y: 6
                width: parent.width - 12
                spacing: 6

                Strip {
                    width: parent.width
                    component Said: Word { anchors.verticalCenter: parent.verticalCenter; size: 12; color: hud.soft }
                    // As far from each other (justify-between)
                    readonly property real gap: (width - 20 - race.width - clock.width - lap.width - place.width) / 3
                    Said { id: race; x: 10; text: "Race"; weight: 600; color: "white" }
                    Said { id: clock; x: race.x + race.width + parent.gap; text: hud.others.clock }
                    Said { id: lap; objectName: "irLap"; x: clock.x + clock.width + parent.gap; text: "L" + (hud.others.lap.lap ?? 1) + (hud.others.lap.of > 0 ? " / " + hud.others.lap.of : "") }
                    Said { id: place; x: parent.width - 10 - width; text: hud.racing ? hud.race.position + " / " + hud.race.field : "" }
                }
                Column {
                    width: parent.width

                    Repeater {
                        model: hud.others.order.length

                        CarRow {
                            required property int index
                            objectName: "irOrder"
                            car: hud.others.order[index] ?? ({})
                            color: car.player ? "#38eab308" : index % 2 === 0 ? "#b31e293b" : "#b30f172a"
                        }
                    }
                }
                Strip {
                    width: parent.width
                    Row {
                        x: 10
                        height: parent.height
                        spacing: 6
                        Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: hud.others.weather.icon ?? ""; size: 14; colour: hud.dim }
                        Word { anchors.verticalCenter: parent.verticalCenter; size: 12; color: hud.soft; text: hud.warmth(hud.day.airTemperature) + "/" + hud.warmth(hud.day.roadTemperature) }
                        Word { anchors.verticalCenter: parent.verticalCenter; size: 12; color: hud.dim; text: hud.day.roadSurface; font.capitalization: Font.Capitalize }
                    }
                    Word {
                        objectName: "irFuel"
                        visible: hud.others.fuel.some === true
                        x: parent.width - 10 - width
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12
                        color: hud.soft
                        text: (hud.others.fuel.left ?? "") + "kg · " + (hud.others.fuel.laps ? hud.others.fuel.laps + "L" : "--")
                    }
                }
            }
        }

        Panel {
            id: timer

            objectName: "irTimer"
            visible: !hud.racing
            width: parent.width
            height: timed.height + 16

            Column {
                id: timed

                x: 8
                y: 8
                width: parent.width - 16
                spacing: 2

                Rectangle {
                    width: parent.width
                    height: 52
                    radius: 4
                    color: hud.bar
                    Ui.Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 20; colour: hud.soft }
                    Word { anchors.centerIn: parent; text: hud.model.lapClock; size: 28; color: hud.model.lapInvalid ? Ui.Theme.loss : "white" }
                    Wrong { visible: hud.model.lapInvalid; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter }
                }
                // The lap that this one is on the way to
                Cell {
                    width: parent.width
                    height: 40
                    Ui.Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "racingLine"; size: 16; colour: hud.soft }
                    Word { anchors.centerIn: parent; text: hud.model.predicted; size: 18 }
                    Word { x: parent.width - 10 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.delta; color: hud.model.deltaColor }
                }
                Row {
                    spacing: 2
                    Repeater {
                        model: 3

                        Cell {
                            id: sector

                            required property int index
                            readonly property var read: hud.tables.sectors[index] ?? ({ state: "toCome" })
                            readonly property color ink: read.state === "running" ? "white" : hud.dim

                            width: (timed.width - 4) / 3
                            height: 26
                            Word { x: 8; anchors.verticalCenter: parent.verticalCenter; text: "S" + (sector.index + 1); size: 10; weight: 600; color: sector.ink }
                            Word {
                                x: parent.width - 8 - width
                                anchors.verticalCenter: parent.verticalCenter
                                size: 12
                                text: sector.read.state === "done" ? sector.read.time : "--.---"
                                color: sector.read.state === "done" ? sector.read.colour : sector.ink
                            }
                        }
                    }
                }
                Row {
                    topPadding: 2
                    component Told: Item {
                        id: told
                        property string word
                        property string time
                        property color ink
                        width: timed.width / 2
                        height: 50
                        Word { anchors.horizontalCenter: parent.horizontalCenter; y: 13.5 - height / 2; text: told.word; size: 10; weight: 600; tracking: 0.06; color: hud.soft; font.capitalization: Font.AllUppercase }
                        Word { anchors.horizontalCenter: parent.horizontalCenter; y: 34 - height / 2; text: told.time; size: 15; color: told.ink }
                    }
                    Told { word: "Session"; time: hud.model.best; ink: hud.model.best.startsWith("-") ? "white" : Ui.Theme.best }
                    Told { word: "Last lap"; time: hud.model.last; ink: hud.model.last.startsWith("-") ? "white" : hud.model.last === hud.model.best ? Ui.Theme.best : Ui.Theme.caution }
                }
                Repeater {
                    model: Math.min(hud.low ? 2 : 5, hud.others.laps.length)

                    Cell {
                        id: driven

                        required property int index
                        readonly property var lap: hud.others.laps[index] ?? ({ valid: true })
                        component Part: Word { anchors.verticalCenter: parent.verticalCenter; size: 14; color: driven.lap.valid ? "white" : hud.dim; font.strikeout: !driven.lap.valid }

                        objectName: "irLapRow"
                        width: timed.width
                        height: 32
                        Part { x: 10; text: "LAP " + (driven.lap.lap ?? ""); weight: 600 }
                        Part { anchors.horizontalCenter: parent.horizontalCenter; text: driven.lap.delta ?? ""; color: !driven.lap.valid ? hud.dim : driven.lap.best || driven.lap.delta === "---" ? "white" : driven.lap.faster ? Ui.Theme.gain : Ui.Theme.loss }
                        Part { x: parent.width - 10 - width; text: driven.lap.time ?? ""; color: !driven.lap.valid ? hud.dim : driven.lap.best ? Ui.Theme.best : "white" }
                    }
                }
            }
        }
    }

    // ---- Top centre: the delta ----
    Corner {
        id: middle

        objectName: "irDelta"
        sheet: hud
        part: "top-center"
        visible: hud.strip
        width: 228
        height: 39

        Panel {
            anchors.fill: parent
            Word { x: 10; y: 12.5 - height / 2; text: hud.model.delta; weight: 600; color: hud.model.lapInvalid ? Ui.Theme.loss : hud.model.deltaColor }
            Wrong { visible: hud.model.lapInvalid; x: 218 - width; y: 12.5 - height / 2 }
            Word { visible: !hud.model.lapInvalid; x: 218 - width; y: 12.5 - height / 2; size: 12; color: hud.soft; text: hud.model.predicted.startsWith("-") ? hud.model.best : hud.model.predicted }
            Rectangle {
                readonly property var bar: hud.others.bar
                x: 10
                y: 25
                width: 208
                height: 8
                radius: 4
                clip: true
                color: hud.bar
                Rectangle { x: 103.5; width: 1; height: 8; color: "#4dffffff" }
                Rectangle {
                    visible: parent.bar.known === true && parent.bar.width > 0.2
                    x: 208 * (parent.bar.from ?? 50) / 100
                    width: 208 * (parent.bar.width ?? 0) / 100
                    height: 8
                    color: parent.bar.gain ? Ui.Theme.gain : Ui.Theme.loss
                }
            }
        }
    }

    // ---- Top right: the circuit, and in practice the weather ----
    Corner {
        sheet: hud
        part: "top-right"
        visible: hud.middling
        width: 210
        height: weatherPanel.visible ? weatherPanel.y + weatherPanel.height : 162

        Panel {
            objectName: "irMap"
            visible: hud.model.mapPath !== ""
            width: 210
            height: 162
            TrackMap {
                anchors.centerIn: parent
                model: hud.model
                boxWidth: 198
                boxHeight: 150
                padUnits: 60
                localSize: 150
                lineWidth: 20 * haloUnit
                roadWidth: lineWidth + 14 * haloUnit
                startWidth: 12 * haloUnit
                startReach: 26 * haloUnit
                startRim: false
                plainDot: 21 * haloUnit
                rim: 8 * haloUnit
                numbered: () => false
                ownDot: 26 * haloUnit
                halo: true
            }
        }
        Panel {
            id: weatherPanel

            readonly property bool lights: hud.day.headlights || hud.day.headlightsFlash
            objectName: "irWeather"
            visible: !hud.racing
            y: 170
            width: 210
            height: 85

            Strip {
                x: 6
                y: 6
                width: 198
                Ui.Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; name: hud.others.weather.icon ?? ""; size: 14; colour: hud.soft }
                Word { x: 30; anchors.verticalCenter: parent.verticalCenter; size: 12; weight: 600; text: hud.day.roadSurface; font.capitalization: Font.Capitalize }
                Word { x: 188 - width; anchors.verticalCenter: parent.verticalCenter; size: 12; color: hud.soft; text: hud.day.timePasses ? hud.clock(hud.day.hour) : "Track" }
            }
            Row {
                x: 6
                y: 38
                spacing: 4
                component Read: Cell {
                    id: read
                    property string word
                    property string value
                    property color ink: "white"
                    width: weatherPanel.lights ? 63.33 : 97
                    height: 41
                    Word { anchors.horizontalCenter: parent.horizontalCenter; y: 11 - height / 2; text: read.word; size: 9; weight: 600; color: hud.dim; font.capitalization: Font.AllUppercase }
                    Word { anchors.horizontalCenter: parent.horizontalCenter; y: 27.5 - height / 2; text: read.value; weight: 600; color: read.ink }
                }
                Read { word: "Air"; value: hud.warmth(hud.day.airTemperature) }
                Read { word: "Track"; value: hud.warmth(hud.day.roadTemperature) }
                Read { visible: weatherPanel.lights; word: "Lights"; value: hud.day.headlightsFlash ? "Flash" : "On"; ink: hud.day.headlightsFlash ? Ui.Theme.info : "white" }
            }
        }
    }

    // ---- The middle: the radar ----
    Item {
        id: radar

        objectName: "irRadar"
        opacity: (hud.settings["hud.radar"] ?? true) ? hud.model.radarOpacity : 0
        visible: opacity > 0
        width: 148
        height: 148
        x: (hud.width - width) / 2
        y: hud.height * 0.53 - height / 2
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
        RadarItem {
            anchors.fill: parent
            guise: "irdashies"
            detail: Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom centre: the rev lights over the inputs ----
    component Pedal: Item {
        id: pedal

        property real value: 0
        property color ink
        width: 16
        height: 73
        Word { anchors.horizontalCenter: parent.horizontalCenter; y: 7.5 - height / 2; size: 10; text: Math.round(pedal.value * 100); color: pedal.value > 0.005 ? "white" : hud.dim }
        Rectangle { y: 17; width: 16; height: 56; color: hud.cell }
        Rectangle { y: 73 - height; width: 16; height: 56 * Math.max(0, Math.min(1, pedal.value)); color: pedal.ink }
    }
    component Chip: Cell {
        id: chip

        property string word
        property string value
        property color ink: "white"
        property bool works: false
        property color wordInk: works ? Ui.Theme.caution : hud.dim
        width: 73
        height: 22
        Word { x: 6; anchors.verticalCenter: parent.verticalCenter; size: 11; weight: 600; text: chip.word; color: chip.wordInk }
        Word { x: parent.width - 6 - width; anchors.verticalCenter: parent.verticalCenter; size: 11; text: chip.value; color: chip.ink }
    }

    Corner {
        id: centre

        objectName: "irCentre"
        sheet: hud
        part: "bottom-center"
        width: inputs.width
        height: inputs.y + inputs.height

        Row {
            readonly property var lit: (hud.model.rpm, hud.model.revLights(10))
            id: lights

            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            Rectangle {
                objectName: "irLights"
                width: 254
                height: 32
                radius: 16
                color: hud.panel
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Repeater {
                        model: 10
                        Item {
                            id: light

                            required property int index
                            readonly property color lit: lights.lit[index] ?? "transparent"

                            width: 18
                            height: 18
                            Ui.BoxShadow { visible: light.lit.a > 0; anchors.fill: parent; radius: 9; blur: 8; colour: light.lit }
                            Rectangle {
                                anchors.fill: parent
                                radius: 9
                                antialiasing: true
                                color: light.lit.a > 0 ? light.lit : "#e6334155"
                                border.width: 1
                                border.color: "#4b5563"
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: Math.max(104, rpm.width + 24)
                height: 32
                radius: 8
                color: hud.panel
                Row {
                    id: rpm
                    anchors.centerIn: parent
                    spacing: 4
                    Mono { objectName: "irRpm"; text: hud.model.rpm.toLocaleString(Qt.locale("en_US"), "f", 0); size: 18; weight: 700; color: "white" }
                    Mono { anchors.verticalCenter: parent.verticalCenter; text: "RPM"; size: 11; weight: 700; color: hud.dim }
                }
            }
        }
        Panel {
            id: inputs

            y: 40
            width: inputsRow.width + 16
            height: 107

            Row {
                id: inputsRow

                x: 8
                y: 8
                height: 91
                spacing: 12

                Column {
                    anchors.bottom: parent.bottom
                    spacing: 6
                    Row {
                        spacing: 10
                        component Name: Mono { size: 9; weight: 700; tracking: 0.12 }
                        Name { text: "THR"; color: Ui.Theme.throttle }
                        Name { text: "BRK"; color: Ui.Theme.brake }
                        Name { text: "STR"; color: Ui.Theme.info }
                        Name { text: hud.model.pedals.angle ?? ""; color: Ui.Theme.info }
                    }
                    InputTraceItem {
                        width: 200
                        height: 64
                        detail: hud.fit * Screen.devicePixelRatio
                        model: hud.model
                    }
                }
                Row {
                    anchors.bottom: parent.bottom
                    spacing: 4
                    Pedal { value: hud.model.pedals.clutch; ink: "#3b82f6" }
                    Pedal { objectName: "irBrake"; value: hud.model.pedals.brake; ink: hud.model.pedals.abs ? Ui.Theme.caution : Ui.Theme.brake }
                    Pedal { value: hud.model.pedals.throttle; ink: Ui.Theme.throttle }
                }
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 56
                    height: 73
                    Mono { objectName: "irGear"; anchors.horizontalCenter: parent.horizontalCenter; y: 18 - height / 2; text: hud.model.gear; size: 36; weight: 700; color: "white" }
                    Word { objectName: "irSpeed"; anchors.horizontalCenter: parent.horizontalCenter; y: 49 - height / 2; text: hud.model.speed; size: 18; weight: 600 }
                    Word { anchors.horizontalCenter: parent.horizontalCenter; y: 65.5 - height / 2; text: hud.model.speedUnit; size: 10; color: hud.dim }
                }
                Item {
                    anchors.bottom: parent.bottom
                    width: 56
                    height: 56
                    Shape {
                        // The picture's 52 units, from their middle
                        x: 28
                        y: 28
                        scale: 56 / 52
                        transformOrigin: Item.TopLeft
                        rotation: (hud.model.pedals.steer ?? 0) * 270
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: "white"
                            strokeWidth: 4.5
                            fillColor: "transparent"
                            PathAngleArc { radiusX: 21; radiusY: 21; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: "white"
                            strokeWidth: 4.5
                            capStyle: ShapePath.RoundCap
                            fillColor: "transparent"
                            PathSvg { path: "M-19 2 L-7 4 M19 2 L7 4 M0 8 L0 19" }
                        }
                        ShapePath {
                            strokeColor: "white"
                            strokeWidth: 3.5
                            fillColor: "transparent"
                            PathAngleArc { radiusX: 7.5; radiusY: 7.5; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: "transparent"
                            fillColor: "#fbbf24"
                            PathSvg { path: "M-2.2 -25 h4.4 v6.5 h-4.4 Z" }
                        }
                    }
                }
                Flow {
                    id: chips

                    readonly property var tc: hud.model.electronics[0]
                    readonly property var abs: hud.model.electronics[1]
                    visible: hud.width >= 640
                    anchors.verticalCenter: parent.verticalCenter
                    width: 150
                    spacing: 4
                    Chip { visible: hud.racing; word: "Δ"; value: hud.model.delta; ink: hud.model.deltaColor }
                    Chip { word: "TC"; value: chips.tc.off ? "Off" : chips.tc.value; works: chips.tc.working }
                    Chip { word: "ABS"; value: chips.abs.off ? "Off" : chips.abs.value; works: chips.abs.working }
                    Chip { visible: hud.powered; word: "ERS"; value: Math.round(hud.power.charge ?? 0) + "%"; ink: hud.power.kw > 0 ? Ui.Theme.info : "white" }
                    Chip {
                        readonly property var flaps: hud.model.flaps
                        objectName: "irFlaps"
                        visible: flaps.label !== undefined
                        width: 150
                        word: flaps.label ?? ""
                        wordInk: flaps.open || flaps.armed ? Ui.Theme.info : hud.soft
                    }
                    Chip { visible: hud.others.fuel.some === true && !hud.powered; width: 150; word: "Fuel"; value: (hud.others.fuel.left ?? "") + " kg" }
                }
            }
        }
    }
}
