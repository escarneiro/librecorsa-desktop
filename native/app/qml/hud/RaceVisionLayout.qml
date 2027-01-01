// After RaceVision by mpavich2 and contributors (https://github.com/mpavich2/RaceVision), under the MIT licence, by way of the
// web version's RaceVisionHud.tsx; see THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui

// Black windows in heavy figures. Top left the standings, or in practice the laps; top centre a pill with the gear, ten rev
// lights, speed, revs and delta; top right the weather; a square radar; bottom left the pedals' graph; bottom right the cars
// around on the road, with the in-car menu over them.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    /// The car's class, by its id
    property string className
    readonly property QtObject others: model.others
    readonly property bool low: height <= 600
    readonly property bool narrow: width < 1536
    readonly property bool wide: width >= 1024
    readonly property color panel: "#cc000000"
    readonly property color gold: "#ffd959"
    readonly property color dim: "#848484"
    readonly property real pillY: Math.max(16, mirrorEnd)

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: wide ? 0 : 64
    bottomWidth: wide ? 0 : pill.width
    leftTaken: graph.visible ? graph.height : 0
    rightTaken: around.visible ? around.height : 0
    menuOver: around.visible ? "right" : ""
    topEnd: wide ? pillY + 80 * fit : 0
    extraY: edge + (corner.height + 8) * fit
    extraWidth: corner.width
    ownRadar: true
    ownInputs: true

    Binding {
        target: hud.others
        property: "orderLines"
        value: hud.low ? 7 : 12
    }
    Binding {
        target: hud.others
        property: "nearEach"
        value: 3
    }

    component Word: Mono { size: 13; weight: 800; color: "white" }
    /// The place at the start of a row, and the car's colour beside it
    component Box: Item {
        id: box

        property string text
        property bool own: false
        property color stripe: hud.gold

        width: 38
        height: 24
        Rectangle { width: 32; height: 24; topLeftRadius: 8; bottomLeftRadius: 8; antialiasing: true; color: box.own ? hud.gold : "white" }
        Word { x: 16 - width / 2; anchors.verticalCenter: parent.verticalCenter; text: box.text; color: "black" }
        Rectangle { x: 32; width: 6; height: 24; color: box.stripe }
    }
    /// A slanted flag: its loose side leans
    component Pill: Item {
        id: slab

        property bool atRight: false
        default property alias content: inner.data

        width: inner.width + 22 + (atRight ? 0 : 2)
        height: 21
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: "transparent"
                fillColor: hud.gold
                startX: slab.atRight ? slab.width * 0.1 : 0
                startY: 0
                PathLine { x: slab.atRight ? slab.width : slab.width * 0.92; y: 0 }
                PathLine { x: slab.width; y: slab.height }
                PathLine { x: 0; y: slab.height }
            }
        }
        Row { id: inner; x: slab.atRight ? 16 : 8; height: parent.height; spacing: 6 }
    }

    // ---- Top left: the standings, or the laps ----
    Corner {
        id: corner

        sheet: hud
        part: "top-left"
        width: hud.narrow ? 300 : 400
        height: table.height + 16

        Rectangle { anchors.fill: parent; color: hud.panel }
        Column {
            id: table

            x: 8
            y: 8
            width: parent.width - 16
            spacing: 6

            Item {
                width: parent.width
                height: 20
                Word { objectName: "visionLap"; x: 2; anchors.verticalCenter: parent.verticalCenter; weight: 900; text: (hud.racing ? "RACE" : hud.model.session.toUpperCase()) + " L" + (hud.others.lap.lap ?? 1) + (hud.others.lap.of > 0 ? "/" + hud.others.lap.of : "") }
                Row {
                    x: parent.width - 2 - width
                    height: parent.height
                    spacing: 4
                    Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 14 }
                    Word { anchors.verticalCenter: parent.verticalCenter; weight: 900; text: hud.others.clock }
                }
            }
            Item {
                width: parent.width
                height: 21
                Pill {
                    Word { objectName: "visionClass"; anchors.verticalCenter: parent.verticalCenter; weight: 900; font.italic: true; color: "black"; text: ({ "Open-wheel": "Formula", "Formula Student": "Formula", "Stock Car": "Stock" })[hud.className] ?? hud.className }
                }
                Pill {
                    x: parent.width - width
                    atRight: true
                    Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: "helmet"; size: 14; colour: "black" }
                    Word { anchors.verticalCenter: parent.verticalCenter; weight: 900; font.italic: true; color: "black"; text: hud.racing ? hud.race.field : 1 }
                }
            }
            Column {
                visible: hud.racing
                width: parent.width
                spacing: 2
                Repeater {
                    model: hud.others.order.length

                    Item {
                        id: row

                        required property int index
                        readonly property var car: hud.others.order[index] ?? ({})
                        readonly property string status: car.status ?? ""
                        /// Where the times begin
                        readonly property real times: width - (hud.narrow ? 80 : 160)

                        objectName: "visionOrder"
                        width: table.width
                        height: 24
                        Box { text: row.car.position ?? ""; own: row.car.player === true; stripe: row.car.colour ?? "transparent" }
                        Word { x: 38 + (row.times - 86 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: row.car.code ?? ""; color: row.status === "out" ? hud.dim : row.car.player ? hud.gold : "white" }
                        Word {
                            x: row.times - 24 - width / 2
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.status === "out" ? "OUT" : row.status === "finished" ? "FIN" : row.status === "pit" ? row.car.pit : row.car.gap ?? ""
                        }
                        Word { x: row.times + 80 - width; anchors.verticalCenter: parent.verticalCenter; text: row.car.best ?? ""; color: row.car.fastest ? Ui.Theme.best : "white" }
                        Word { visible: !hud.narrow; x: row.width - width; anchors.verticalCenter: parent.verticalCenter; text: row.car.last ?? ""; color: row.car.fastestNow ? Ui.Theme.best : row.car.ownBest ? Ui.Theme.gain : "white" }
                    }
                }
            }
            Column {
                objectName: "visionLaps"
                visible: !hud.racing
                width: parent.width
                spacing: 2
                Item {
                    width: parent.width
                    height: 24
                    Box { text: hud.others.lap.lap ?? 1; own: true }
                    Word { objectName: "visionRunning"; x: 38 + (parent.width - 118 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: hud.model.lapInvalid ? "INVALID" : hud.others.running; color: hud.model.lapInvalid ? Ui.Theme.loss : hud.gold }
                    Word { x: parent.width - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.delta; color: hud.model.deltaColor }
                }
                Repeater {
                    model: Math.min(hud.low ? 4 : 8, hud.others.laps.length)

                    Item {
                        id: driven

                        required property int index
                        readonly property var lap: hud.others.laps[index] ?? ({})
                        readonly property bool best: lap.valid === true && lap.best === true

                        width: table.width
                        height: 24
                        Box { text: driven.lap.lap ?? ""; stripe: driven.best ? Ui.Theme.best : hud.dim }
                        Word { x: 38 + (parent.width - 118 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: driven.lap.time ?? ""; font.strikeout: driven.lap.valid === false; color: driven.best ? Ui.Theme.best : driven.lap.valid === false ? hud.dim : "white" }
                        Word { x: parent.width - width; anchors.verticalCenter: parent.verticalCenter; text: driven.lap.valid === false ? "INV" : driven.lap.behind || "-" }
                    }
                }
            }
        }
    }

    // ---- The pill: top centre, or at the bottom of a narrow window ----
    component Cell: Item {
        id: cell

        property string word
        property string value
        property color ink: "white"
        width: Math.max(44, name.width, told.width)
        height: 32
        Word { id: name; anchors.horizontalCenter: parent.horizontalCenter; y: 7 - height / 2; text: cell.word; size: 11 }
        Word { id: told; anchors.horizontalCenter: parent.horizontalCenter; y: 23 - height / 2; text: cell.value; size: 14; color: cell.ink }
    }
    component Aid: Item {
        id: aid

        property string word
        property bool works: false
        readonly property color ink: works ? Ui.Theme.caution : "white"
        width: 40
        height: 28
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: aid.ink
                strokeWidth: 2.4
                fillColor: "transparent"
                PathAngleArc { centerX: 20; centerY: 14; radiusX: 9.5; radiusY: 9.5; sweepAngle: 360 }
            }
            ShapePath {
                strokeColor: aid.ink
                strokeWidth: 2.4
                capStyle: ShapePath.RoundCap
                fillColor: "transparent"
                PathSvg { path: "M6.5 5.5 A12.5 12.5 0 0 0 6.5 22.5 M33.5 5.5 A12.5 12.5 0 0 1 33.5 22.5" }
            }
        }
        Word { anchors.centerIn: parent; text: aid.word; size: aid.word.length > 2 ? 7.2 : 8.5; weight: 900; color: aid.ink }
    }
    Corner {
        id: pill

        objectName: "visionPill"
        sheet: hud
        part: hud.wide ? "top-center" : "bottom-center"
        y: hud.wide ? hud.pillY : hud.height - hud.edge - height
        width: pillRow.width + 20
        height: 64

        Rectangle { anchors.fill: parent; radius: 32; antialiasing: true; color: hud.panel }
        Row {
            id: pillRow

            x: 4
            height: parent.height
            spacing: 12

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                height: 56
                radius: 28
                antialiasing: true
                color: "#3b3b3b"
                border.width: 5
                border.color: "#4b4b4b"
                Word { objectName: "visionGear"; anchors.centerIn: parent; text: hud.model.gear; size: 30; color: hud.model.shift ? Ui.Theme.cyan : "white" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Row {
                    id: lights
                    readonly property var lit: (hud.model.rpm, hud.model.revLights(10))
                    spacing: 4
                    Repeater {
                        model: 10
                        Rectangle {
                            required property int index
                            readonly property color lit: lights.lit[index] ?? "transparent"
                            width: 12
                            height: 12
                            radius: 6
                            antialiasing: true
                            color: lit.a > 0 ? lit : "#3b3b3b"
                        }
                    }
                }
                Row {
                    // Spread over the lights' width where there is room
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    Cell { objectName: "visionSpeed"; word: hud.model.speedUnit.toUpperCase(); value: hud.model.speed }
                    Cell { visible: !hud.narrow; word: "RPM"; value: hud.model.rpm }
                    Cell { visible: hud.settings["hud.deltaBar"] ?? true; word: "DELTA"; value: hud.model.delta; ink: hud.model.deltaColor }
                    Cell { visible: hud.powered; word: "ERS"; value: Math.round(hud.power.charge ?? 0) + "%"; ink: hud.power.kw > 0 ? Ui.Theme.info : "white" }
                }
            }
            Cell {
                readonly property var flaps: hud.model.flaps
                objectName: "visionFlaps"
                visible: flaps.label !== undefined
                anchors.verticalCenter: parent.verticalCenter
                word: flaps.onStraights ? "AERO" : "DRS"
                value: flaps.open ? "OPEN" : flaps.queued ? "QUEUED" : flaps.armed ? "ARMED" : "SHUT"
                ink: flaps.open ? Ui.Theme.info : flaps.armed || flaps.queued ? "white" : Ui.Theme.slate
            }
            Aid { visible: !hud.model.electronics[0].off; anchors.verticalCenter: parent.verticalCenter; word: "TC"; works: hud.model.electronics[0].working }
            Aid { visible: !hud.model.electronics[1].off; anchors.verticalCenter: parent.verticalCenter; word: "ABS"; works: hud.model.electronics[1].working }
        }
    }

    // ---- Top right: the weather ----
    Corner {
        objectName: "visionWeather"
        sheet: hud
        part: "top-right"
        // It would run into the pill
        y: hud.wide && hud.width < 1280 ? hud.pillY + Math.round(64 * hud.fit) + 12 : hud.edge
        width: weatherRow.width + 26
        height: 45

        Rectangle { anchors.fill: parent; color: hud.panel; border.width: 1; border.color: "#26ffffff" }
        Row {
            id: weatherRow

            x: 13
            height: parent.height
            spacing: 12
            Word { visible: hud.day.timePasses; anchors.verticalCenter: parent.verticalCenter; text: hud.clock(hud.day.hour); size: 12; color: hud.gold }
            Cell { anchors.verticalCenter: parent.verticalCenter; word: "AIR"; value: hud.warmth(hud.day.airTemperature) }
            Cell { anchors.verticalCenter: parent.verticalCenter; word: "TRK"; value: hud.warmth(hud.day.roadTemperature) }
            Cell { anchors.verticalCenter: parent.verticalCenter; word: "SURF"; value: hud.day.roadSurface.toUpperCase(); ink: value === "DRY" ? "white" : value === "DAMP" ? hud.gold : Ui.Theme.info }
            Cell { visible: hud.others.weather.falls === true; anchors.verticalCenter: parent.verticalCenter; word: "RAIN"; value: hud.others.weather.rain + "%"; ink: Ui.Theme.info }
            Cell { visible: hud.day.headlights || hud.day.headlightsFlash; anchors.verticalCenter: parent.verticalCenter; word: "LTS"; value: hud.day.headlightsFlash ? "FLASH" : "ON"; ink: hud.day.headlightsFlash ? hud.gold : "white" }
        }
    }

    // ---- The middle: the radar ----
    Item {
        id: radar

        objectName: "visionRadar"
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
            guise: "racevision"
            detail: Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom left: the pedals' graph ----
    Corner {
        id: graph

        objectName: "visionGraph"
        sheet: hud
        part: "bottom-left"
        visible: hud.wide && !hud.low
        width: 308
        height: 96
        Rectangle { anchors.fill: parent; color: hud.panel }
        PedalTrailItem {
            x: 4
            y: 4
            width: 300
            height: 88
            filled: true
            detail: hud.fit * Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom right: the cars around ----
    Corner {
        id: around

        objectName: "visionAround"
        sheet: hud
        part: "bottom-right"
        visible: hud.racing && hud.wide
        width: 340
        height: aroundRows.height + 16
        Rectangle { anchors.fill: parent; color: hud.panel }
        Column {
            id: aroundRows

            y: 8
            width: parent.width
            spacing: 6
            Item {
                width: parent.width
                height: 20
                component Head: Word { anchors.verticalCenter: parent.verticalCenter; weight: 900 }
                readonly property real gap: (320 - lapHead.width - placeHead.width - strikesHead.width) / 2
                Head { id: lapHead; x: 10; text: hud.others.clock && hud.others.lap.of === 0 ? hud.others.clock : "L" + (hud.others.lap.lap ?? 1) + "/" + (hud.others.lap.of ?? 0) }
                Head { id: placeHead; x: 10 + lapHead.width + parent.gap; text: hud.racing ? "P" + hud.race.position + "/" + hud.race.field : "" }
                Head { id: strikesHead; x: 330 - width; text: (hud.others.strikes.times ?? 0) + "x" }
            }
            Column {
                x: 8
                spacing: 2
                Repeater {
                    model: hud.others.near.length

                    Rectangle {
                        id: other

                        required property int index
                        readonly property var car: hud.others.near[index] ?? ({})
                        readonly property color ink: car.player ? hud.gold : car.laps > 0 ? "#ff82a6" : car.laps < 0 ? "#5a9bd6" : "white"

                        objectName: "visionNear"
                        width: 324
                        height: 24
                        radius: 8
                        color: index % 2 === 1 ? "#cc3d3d3d" : "transparent"
                        Box { text: other.car.position ?? ""; own: other.car.player === true; stripe: other.car.colour ?? "transparent" }
                        Word { x: 38 + (222 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: other.car.code ?? ""; color: other.ink }
                        Word { x: 314 - width; anchors.verticalCenter: parent.verticalCenter; text: other.car.pit || (other.car.gap ?? ""); color: other.ink }
                    }
                }
            }
            Item {
                objectName: "visionFuel"
                visible: hud.others.fuel.some === true
                width: parent.width
                height: 20
                Word { x: 10; anchors.verticalCenter: parent.verticalCenter; text: hud.others.fuel.laps ? "Laps ~" + hud.others.fuel.laps : "Laps " + (hud.others.lap.lap ?? 1) + (hud.others.lap.of > 0 ? "/" + hud.others.lap.of : "") }
                Row {
                    x: 330 - width
                    height: parent.height
                    spacing: 6
                    Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: "fuel"; size: 14 }
                    Word { anchors.verticalCenter: parent.verticalCenter; text: (hud.others.fuel.left ?? "") + " kg" }
                }
            }
        }
    }
}
