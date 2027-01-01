import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import ".."
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui
import "power.js" as Power

// Everybody in the race and everything on the car (the web's EnduranceHud.tsx with its pages, dial and map). Top left the
// order, under it the circuit; top right the times, the sectors, the delta and the conditions; bottom left a plate of three
// pages (tyres, the cars near on the road, the laps); bottom right a round rev counter standing out of its plate, the car
// from above, the fuel and the electronics. Hard plates with a thick chalk line on top.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property real batteryH: powered ? 36 : 0
    readonly property QtObject tables: model.tables
    readonly property bool lights: racing && race.phase === "lights"
    /// A small window has the leader and the four round the player only
    readonly property bool compact: width < 1024 || height < 768
    readonly property bool toLeader: settings["hud.towerGaps"] === "leader"
    readonly property string chosenPage: settings["desktop.endurancePage"] ?? "tyres"
    readonly property string page: ["relative", "laps"].includes(chosenPage) ? chosenPage : "tyres"
    readonly property color hairline: hair

    fit: size
    edge: Math.min(24, Math.max(12, width * 0.013))
    cornerEdge: edge
    bottomTaken: 0
    leftTaken: pages.height
    rightTaken: 323 + batteryH
    menuOver: "left"
    forceAtRight: true
    extraY: edge + order.height * fit
    extraWidth: 388
    ownDamage: true

    component Word: TightLabel {}
    component Hair: Rectangle {
        width: parent ? parent.width : 0
        height: 1
        color: hud.hair
    }
    /// A place on its team's colour
    component Place: Rectangle {
        property var car: ({})
        width: 30
        height: 20
        color: car.player ? hud.voidInk : car.colour ?? "transparent"
        Tight {
            anchors.centerIn: parent
            text: parent.car.position ?? ""
            size: 12
            weight: 700
            color: parent.car.player ? hud.volt : parent.car.dark ? hud.voidInk : hud.chalk
        }
    }

    // ---- Top left: the order ----
    Corner {
        id: order

        sheet: hud
        part: "top-left"
        width: 388
        height: 41 + (hud.racing ? 1 + rows.height : 0)

        Rectangle { width: 388; height: parent.height; color: hud.plate }
        Rectangle { width: 388; height: 3; color: hud.chalk }

        Item {
            id: head

            readonly property string kind: hud.tables.flag.kind ?? ""

            x: 14
            y: 3
            width: 360
            height: 38

            Heading {
                id: session
                anchors.verticalCenter: parent.verticalCenter
                text: hud.racing ? "Race" : hud.model.session
                size: 18
            }
            Tight {
                id: lap
                objectName: "enduranceLap"
                x: hud.racing ? session.width + (flag.x - session.width - width) / 2 : session.width + 10
                anchors.verticalCenter: parent.verticalCenter
                text: hud.racing ? (hud.race.header.counter ?? "") + " " + (hud.race.header.of ?? "") : hud.model.lapWord
                size: 14
                weight: 700
                font.capitalization: Font.AllUppercase
                color: hud.racing && hud.race.header.lastLap ? Ui.Theme.caution : hud.chalk
            }
            Item {
                id: flag

                visible: hud.racing && head.kind !== ""
                x: clock.x - width - (clock.x - 270 > 24 ? 40 : 14)
                anchors.verticalCenter: parent.verticalCenter
                width: visible ? (head.kind === "green" ? green.width : solid.width) : 0
                height: 20

                Row {
                    id: green
                    visible: head.kind === "green"
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 14; height: 10; color: Ui.Theme.green }
                    Tight { text: hud.tables.flag.word ?? ""; size: 11; weight: 800; tracking: 0.14; font.capitalization: Font.AllUppercase; color: Ui.Theme.green }
                }
                Plaque {
                    id: solid
                    objectName: "enduranceFlag"
                    visible: head.kind !== "green"
                    height: 20
                    pad: 6
                    size: 11
                    text: hud.tables.flag.word ?? ""
                    icon: head.kind === "caution" || head.kind === "out" ? "warning" : head.kind === "finished" || head.kind === "lastLap" ? "chequered" : ""
                    color: ({ grid: hud.titanium, caution: Ui.Theme.amber, blue: hud.cyan, out: hud.loss })[head.kind] ?? hud.chalk
                    ink: head.kind === "grid" ? hud.fog : hud.voidInk
                }
            }
            Tight {
                id: clock
                x: 360 - width
                anchors.verticalCenter: parent.verticalCenter
                text: hud.model.sessionLine.clock ?? ""
                size: 14
                weight: 700
                color: hud.fog
            }
        }
        Hair { visible: hud.racing; y: 41 }
        Column {
            id: rows

            readonly property var shown: hud.racing && hud.tables.rows.length > 0 ? hud.tables.leaders(hud.compact ? 5 : 10) : []

            y: 42

            Repeater {
                model: rows.shown.length

                Rectangle {
                    id: row

                    required property int index
                    readonly property var car: hud.tables.rows[rows.shown[index]] ?? ({})
                    readonly property color ink: car.player ? hud.voidInk : hud.chalk

                    objectName: "enduranceRow"
                    width: 388
                    height: 28
                    color: car.player ? hud.volt : "transparent"
                    opacity: car.out ? 0.5 : 1

                    // The places between are left out
                    Rectangle { visible: row.index > 0 && rows.shown[row.index] !== rows.shown[row.index - 1] + 1; width: 388; height: 2; color: hud.slate }
                    Hair { visible: row.index < rows.shown.length - 1; y: 27 }
                    Place { x: 8; anchors.verticalCenter: parent.verticalCenter; car: row.car }
                    Ui.UiText {
                        x: 48
                        anchors.verticalCenter: parent.verticalCenter
                        width: marks.x - 52
                        elide: Text.ElideRight
                        size: 14
                        weight: 600
                        color: row.ink
                        text: row.car.code ?? ""
                    }
                    Row {
                        id: marks
                        x: 190 - width
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Plaque {
                            visible: (row.car.penalty ?? 0) > 0
                            text: "+" + (row.car.penalty ?? 0) + " s"
                            color: row.car.player ? hud.voidInk : Ui.Theme.caution
                            ink: row.car.player ? Ui.Theme.caution : hud.voidInk
                            tracking: 0.06
                            pad: 6
                        }
                        Ui.Icon { visible: row.car.finished === true; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: row.ink }
                    }
                    Garage.CompoundGlyph { x: 196; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; compound: row.car.compound ?? "" }
                    Tight {
                        objectName: "enduranceGap"
                        x: 290 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.car.out ? (row.car.disqualified ? "DSQ" : "Out") : hud.lights ? ""
                            : row.index === 0 ? (hud.toLeader ? "Leader" : "Interval") : "+" + (hud.toLeader ? row.car.toLeader : row.car.interval)
                        size: 13
                        weight: 700
                        color: row.ink
                    }
                    Row {
                        x: 376 - width
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Ui.Icon {
                            visible: row.car.fastest === true && !hud.lights
                            anchors.verticalCenter: parent.verticalCenter
                            name: "time"
                            size: 12
                            colour: row.car.player ? hud.voidInk : Ui.Theme.best
                        }
                        Tight {
                            text: (row.car.last ?? "").startsWith("-") ? "" : row.car.last ?? ""
                            size: 13
                            weight: 500
                            color: row.car.player ? hud.voidInk : row.car.fastestNow && !hud.lights ? Ui.Theme.best : hud.fog
                        }
                    }
                }
            }
        }
    }
    // The circuit, under the order and what else stands there
    TrackMap {
        id: circuit

        visible: hud.width >= 640
        model: hud.model
        x: hud.edge + 4 * hud.fit
        y: hud.extraY + hud.extraTaken + 12 * hud.fit
        boxWidth: 300
        boxHeight: 180
        localSize: 170
        roadWidth: 9
        roadShade: 0.72
        lineWidth: 3.25
        startWidth: 3.5
        ring: 0.3
        plainDot: 5.5
        ownDot: 10.5
        transform: [
            Scale { xScale: hud.fit; yScale: hud.fit },
            PartMove { editor: hud.editor; target: circuit; part: "top-left"; originX: hud.edge; originY: hud.edge }
        ]
    }

    // ---- Top right: the times ----
    Corner {
        id: timing

        sheet: hud
        part: "top-right"
        width: 292
        height: times.height

        Rectangle { width: 292; height: parent.height; color: hud.plate }

        Column {
            id: times

            Rectangle { width: 292; height: 3; color: hud.chalk }
            Item {
                width: 292
                height: 30
                Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "Last" }
                Row {
                    x: 278 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Plaque { visible: hud.model.lastInvalid; anchors.verticalCenter: parent.verticalCenter; text: "Cut" }
                    Tight { text: hud.model.last; size: 16; color: hud.model.lastInvalid ? hud.loss : hud.chalk }
                }
                Hair { y: 29 }
            }
            Item {
                id: bestLine
                readonly property bool held: Qt.colorEqual(hud.model.bestColor, Ui.Theme.best)
                width: 292
                height: 30
                Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "Best" }
                Row {
                    x: 278 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Ui.Icon { visible: bestLine.held; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 14; colour: Ui.Theme.best }
                    Tight { text: hud.model.best; size: 16; color: bestLine.held ? Ui.Theme.best : hud.chalk }
                }
                Hair { y: 29 }
            }
            Item {
                width: 292
                height: 46
                Column {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Word { text: "Current" }
                    Plaque { objectName: "enduranceInvalid"; visible: hud.model.lapInvalid; text: "Invalid" }
                }
                Tight {
                    objectName: "enduranceClock"
                    x: 278 - width
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.model.lapClock
                    size: 30
                    tracking: -0.02
                    color: hud.model.lapInvalid ? hud.loss : hud.chalk
                }
                Hair { y: 45 }
            }
            Row {
                topPadding: 8
                bottomPadding: 8
                leftPadding: 14
                spacing: 2
                Repeater {
                    model: 3
                    Rectangle {
                        id: sector
                        required property int index
                        readonly property var now: hud.model.sectors[index] ?? ({})
                        // "S1", "S1 PB", "S1 Best", "S1 +0.21"
                        readonly property string tag: (now.tag ?? "S" + (index + 1)).replace(" best", " Best")
                        readonly property bool active: hud.tables.sectors[index]?.state === "running"
                        width: 86.67
                        height: 22
                        color: now.done ? now.colour : hud.titanium
                        Rectangle { visible: sector.active && !sector.now.done; y: 20; width: parent.width; height: 2; color: hud.chalk }
                        Tight {
                            anchors.centerIn: parent
                            text: sector.tag
                            size: 11
                            weight: 800
                            tracking: 0.08
                            font.capitalization: Font.AllUppercase
                            color: !sector.now.done ? (sector.active ? hud.chalk : hud.fog) : sector.tag.endsWith("Best") ? hud.chalk : hud.voidInk
                        }
                    }
                }
            }
            Rectangle {
                id: delta
                readonly property bool level: hud.model.delta.startsWith("±")
                objectName: "enduranceDelta"
                visible: (hud.settings["hud.deltaBar"] ?? true) && hud.model.predictedTrend !== 0
                width: 292
                height: 50
                color: hud.model.deltaSeconds <= 0 ? Ui.Theme.gain : Ui.Theme.loss
                Race.Trend { visible: !delta.level; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 10; up: hud.model.deltaSeconds < 0; colour: hud.voidInk }
                Rectangle { visible: delta.level; x: 14; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 2; color: hud.voidInk }
                Column {
                    x: 30
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Word { text: "To best lap"; color: hud.voidInk }
                    Word { text: delta.level ? "Level" : hud.model.deltaSeconds < 0 ? "Faster" : "Slower"; color: hud.voidInk }
                }
                Tight { x: 278 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.delta; size: 32; weight: 700; tracking: -0.02; color: hud.voidInk }
            }
            Item {
                width: 292
                height: 30
                Row {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Word { anchors.verticalCenter: parent.verticalCenter; text: hud.day.roadSurface }
                    Tight { text: hud.warmth(hud.day.airTemperature) + " / " + hud.warmth(hud.day.roadTemperature); size: 13; weight: 700 }
                }
                Row {
                    visible: (hud.model.limitsFoot.count ?? "") !== ""
                    x: 278 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Word { anchors.verticalCenter: parent.verticalCenter; text: "Limits" }
                    Tight {
                        objectName: "enduranceLimits"
                        text: (hud.model.limitsFoot.count ?? "").replace("/", " / ")
                        size: 13
                        weight: 700
                        color: hud.model.limitsFoot.any ? Ui.Theme.caution : hud.chalk
                    }
                }
            }
            Item {
                visible: hud.day.timePasses || hud.day.raining || hud.day.headlights
                width: 292
                height: 26
                Hair {}
                Row {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    Tight { visible: hud.day.timePasses; text: hud.clock(hud.day.hour); size: 12; weight: 700 }
                    Row {
                        visible: hud.day.raining
                        spacing: 4
                        Ui.Icon { name: hud.day.rainingHard ? "weatherStorm" : "weatherRain"; size: 12; colour: hud.day.rainingHard ? Ui.Theme.info : hud.fog }
                        Word { anchors.verticalCenter: parent.verticalCenter; text: hud.day.rainingHard ? "Heavy rain" : "Rain"; color: hud.day.rainingHard ? Ui.Theme.info : hud.fog }
                    }
                }
                Row {
                    visible: hud.day.headlights
                    x: 278 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Ui.Icon { name: "headlights"; size: 14; colour: Ui.Theme.gain }
                    Word { anchors.verticalCenter: parent.verticalCenter; text: "Lights"; color: Ui.Theme.gain }
                }
            }
        }
    }

    // ---- Bottom left: the pages ----
    Corner {
        id: pages

        sheet: hud
        part: "bottom-left"
        width: 388
        height: 34 + (hud.page === "tyres" ? 158 : 156)

        Rectangle { width: 388; height: parent.height; color: hud.plate }
        Row {
            Repeater {
                model: [["tyres", "tyre"], ["relative", "slipstream"], ["laps", "lapTimes"]]
                Rectangle {
                    id: tab
                    required property var modelData
                    readonly property bool on: hud.page === modelData[0]
                    objectName: "enduranceTab-" + modelData[0]
                    width: 46
                    height: 34
                    color: on ? Ui.Theme.line : hover.hovered ? "#0fffffff" : "transparent"
                    Rectangle { visible: tab.on; width: 45; height: 3; color: hud.chalk }
                    Rectangle { x: 45; width: 1; height: 34; color: hud.hair }
                    Ui.Icon { anchors.centerIn: parent; name: tab.modelData[1]; size: 16; colour: tab.on || hover.hovered ? hud.chalk : hud.slate }
                    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: hud.chosen("desktop.endurancePage", tab.modelData[0]) }
                }
            }
        }
        Row {
            x: 374 - width
            height: 34
            spacing: 8
            Heading { anchors.verticalCenter: parent.verticalCenter; text: hud.page; size: 15 }
            Garage.CompoundGlyph { visible: hud.page === "tyres"; anchors.verticalCenter: parent.verticalCenter; compound: hud.model.tyreSet.compound }
            Word { visible: hud.page === "tyres"; anchors.verticalCenter: parent.verticalCenter; text: "Window " + (hud.tables.window[0] ?? "") + "–" + (hud.tables.window[1] ?? "") }
        }
        Hair { y: 33 }
        Loader {
            objectName: "endurancePage"
            y: 34
            width: 388
            height: parent.height - 34
            sourceComponent: ({ tyres: tyresPage, relative: relativePage, laps: lapsPage })[hud.page]
        }
    }
    Component {
        id: tyresPage

        Item {
            Rectangle { x: 193; width: 1; height: 158; color: hud.hair }
            Hair { y: 79 }
            Repeater {
                model: 4

                Item {
                    id: cell

                    required property int index
                    readonly property var tyre: hud.tables.tyres[index] ?? ({ strips: [], outside: 0, life: 0 })
                    readonly property color ring: tyre.flat || tyre.life < 25 ? Ui.Theme.loss : tyre.life < 55 ? Ui.Theme.caution : hud.chalk
                    readonly property color warmth: tyre.outside > 0 ? Ui.Theme.loss : tyre.outside < 0 ? Ui.Theme.cold : hud.chalk

                    x: (index % 2) * 194 + 14
                    y: Math.floor(index / 2) * 80 + 10
                    width: 166
                    height: 58

                    Shape {
                        width: 58
                        height: 58
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            fillColor: "transparent"
                            strokeColor: hud.titanium
                            strokeWidth: 6
                            PathAngleArc { centerX: 29; centerY: 29; radiusX: 24; radiusY: 24; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            fillColor: "transparent"
                            strokeColor: cell.tyre.flat || cell.tyre.life > 0 ? cell.ring : "transparent"
                            strokeWidth: 6
                            capStyle: ShapePath.FlatCap
                            PathAngleArc { centerX: 29; centerY: 29; radiusX: 24; radiusY: 24; startAngle: -90; sweepAngle: cell.tyre.flat ? 360 : cell.tyre.life * 3.6 }
                        }
                    }
                    Tight { visible: cell.tyre.flat === true; x: (58 - width) / 2; y: 24; text: "FLAT"; size: 10; weight: 800; tracking: 0.08; color: Ui.Theme.loss }
                    Row {
                        visible: !cell.tyre.flat
                        x: (58 - width) / 2
                        y: 21
                        spacing: 1
                        Tight { objectName: "enduranceLife"; text: cell.tyre.life; size: 16; weight: 700 }
                        Tight { y: 6; text: "%"; size: 9; weight: 700; color: hud.slate }
                    }
                    Tight { id: degrees; x: 70; y: 0; text: cell.tyre.temp ?? ""; size: 20; color: cell.warmth }
                    Tight {
                        x: 78 + degrees.width
                        y: 8
                        width: Math.min(implicitWidth, 166 - x)
                        elide: Text.ElideRight
                        text: cell.tyre.outside > 0 ? "Hot" : cell.tyre.outside < 0 ? "Cold" : cell.tyre.condition ?? ""
                        size: 10
                        weight: 800
                        tracking: 0.1
                        font.capitalization: Font.AllUppercase
                        color: cell.tyre.outside === 0 ? Ui.Theme.caution : cell.warmth
                    }
                    Repeater {
                        model: [["pressure", hud.model.pressureUnit, 27], ["brake", "Brk", 44]]
                        Row {
                            required property var modelData
                            x: 70
                            y: modelData[2]
                            spacing: 4
                            Tight { text: cell.tyre[parent.modelData[0]] ?? ""; size: 13 }
                            Tight { y: 2; text: parent.modelData[1]; size: 10; weight: 700; tracking: 0.1; font.capitalization: Font.AllUppercase; color: hud.slate }
                        }
                    }
                    Row {
                        x: 166 - width
                        y: 27
                        spacing: 2
                        Repeater {
                            model: 3
                            Rectangle { required property int index; width: 7; height: 30; color: cell.tyre.strips[index]?.heat ?? "transparent" }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: relativePage

        Item {
            id: relative
            readonly property var near: (hud.tables.moves, hud.racing ? hud.tables.near(5) : [])
            Word { visible: relative.near.length < 2; anchors.centerIn: parent; text: "No cars nearby" }
            Column {
                visible: relative.near.length >= 2
                anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: relative.near.length
                    Rectangle {
                        id: close
                        required property int index
                        readonly property var at: relative.near[index] ?? ({})
                        readonly property var car: hud.tables.rows[at.row] ?? ({})
                        objectName: "enduranceNear"
                        width: 388
                        height: 31
                        color: car.player ? hud.volt : "transparent"
                        Hair { visible: close.index < relative.near.length - 1; y: 30 }
                        Place { x: 8; anchors.verticalCenter: parent.verticalCenter; car: close.car }
                        Ui.UiText { x: 48; width: 200; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; size: 14; weight: 600; color: close.car.player ? hud.voidInk : hud.chalk; text: close.car.code ?? "" }
                        Tight { x: 310 - width; anchors.verticalCenter: parent.verticalCenter; text: close.at.laps ?? ""; size: 10; weight: 800; tracking: 0.06; color: text.startsWith("+") ? Ui.Theme.tangerine : Ui.Theme.azure }
                        Tight { x: 376 - width; anchors.verticalCenter: parent.verticalCenter; text: close.at.road ?? ""; size: 13; weight: 700; color: text.startsWith("+") ? hud.fog : hud.chalk }
                    }
                }
            }
        }
    }
    Component {
        id: lapsPage

        Item {
            id: driven
            readonly property var laps: hud.tables.laps.slice(0, 4)
            Word { visible: driven.laps.length === 0; anchors.centerIn: parent; text: "No laps yet" }
            Item {
                visible: driven.laps.length > 0
                width: 388
                height: 24
                Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "Lap" }
                Repeater {
                    model: 3
                    Word { required property int index; x: 58 + (index + 1) * 74.67 - width; anchors.verticalCenter: parent.verticalCenter; text: "S" + (index + 1) }
                }
                Word { x: 374 - width; anchors.verticalCenter: parent.verticalCenter; text: "Time" }
                Hair { y: 23 }
            }
            Repeater {
                model: driven.laps
                Item {
                    id: lapLine
                    required property var modelData
                    required property int index
                    y: 24 + index * 33
                    width: 388
                    height: 33
                    Hair { visible: lapLine.index < 3; y: 32 }
                    Tight { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "L" + lapLine.modelData.lap; size: 13 }
                    Repeater {
                        model: lapLine.modelData.sectors
                        Tight { required property var modelData; required property int index; x: 58 + (index + 1) * 74.67 - width; anchors.verticalCenter: parent.verticalCenter; text: modelData; size: 13; color: hud.fog }
                    }
                    Row {
                        x: 374 - width
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Plaque { visible: !lapLine.modelData.valid; anchors.verticalCenter: parent.verticalCenter; text: "Cut" }
                        Ui.Icon { visible: lapLine.modelData.best; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 12; colour: Ui.Theme.best }
                        Tight { anchors.verticalCenter: parent.verticalCenter; text: lapLine.modelData.time; size: 13; weight: 700; color: !lapLine.modelData.valid ? Ui.Theme.loss : lapLine.modelData.best ? Ui.Theme.best : hud.chalk }
                    }
                }
            }
        }
    }

    // ---- Bottom right: the dial, the car, the fuel and the electronics ----
    Corner {
        id: instruments

        sheet: hud
        part: "bottom-right"
        width: 356
        height: 288 + hud.batteryH

        Rectangle { y: 48; width: 356; height: 240 + hud.batteryH; color: hud.plate }

        CarFromAbove { x: 22; y: 56; width: 96; height: 138; damage: hud.tables.damage; wheels: true; open: hud.model.openCar }
        Tight {
            objectName: "enduranceCondition"
            x: (140 - width) / 2
            y: 196
            width: Math.min(implicitWidth, 136)
            elide: Text.ElideRight
            text: hud.tables.condition.words ?? ""
            size: 10
            weight: 800
            tracking: 0.12
            font.capitalization: Font.AllUppercase
            color: hud.tables.condition.colour ?? hud.slate
        }

        Rectangle {
            id: dial

            readonly property real share: Math.min(0.9999, hud.model.rpmBar * 0.92)

            x: 140
            width: 212
            height: 212
            radius: 106
            antialiasing: true
            color: hud.voidInk

            component Arc: ShapePath {
                property real from: 0
                property real to: 1
                fillColor: "transparent"
                strokeWidth: 10
                capStyle: ShapePath.FlatCap
                PathAngleArc { centerX: 106; centerY: 106; radiusX: 90; radiusY: 90; startAngle: 135 + 270 * from; sweepAngle: 270 * (to - from) }
            }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                Arc { strokeColor: "#33f5f7fa" }
                Arc { from: 0.92; strokeColor: Ui.Theme.crimson }
                Arc { to: hud.model.shift ? 1 : dial.share; strokeColor: hud.model.rpmBar < 0.004 ? "transparent" : hud.model.shift ? hud.cyan : hud.chalk }
            }
            // Ten pieces
            Repeater {
                model: 9
                Item {
                    required property int index
                    anchors.centerIn: parent
                    width: 2.5
                    height: 192
                    rotation: -135 + 27 * (index + 1)
                    Rectangle { width: 2.5; height: 12; antialiasing: true; color: hud.voidInk }
                }
            }
            Rectangle {
                x: 74
                y: 34
                width: 64
                height: 70
                color: hud.model.shift ? hud.cyan : hud.volt
                Heading { objectName: "enduranceGear"; anchors.centerIn: parent; text: hud.model.gear; size: 62; color: hud.voidInk }
            }
            Row {
                x: (212 - width) / 2
                y: 111
                spacing: 6
                Tight { id: speed; objectName: "enduranceSpeed"; text: hud.model.speed; size: 34; tracking: -0.03 }
                Word { anchors.bottom: speed.bottom; anchors.bottomMargin: 5; text: hud.model.speedUnit }
            }
            Row {
                x: (212 - width) / 2
                y: 151
                spacing: 6
                Tight { text: hud.model.revs; size: 12; weight: 700; color: hud.fog }
                Word { y: 2; text: "rpm" }
            }
            FlapTag { visible: hud.model.flaps.label !== undefined; x: (212 - width) / 2; y: 173; flaps: hud.model.flaps; size: 9; tracking: 0.12; pad: 6; idleEdge: "#24ffffff" }
        }

        Rectangle { y: 216; width: 356; height: 1; color: hud.hair }
        Item {
            id: tank

            readonly property var now: hud.tables.fuel
            // Laps short of the flag, once racing
            readonly property bool short: hud.racing && hud.race.phase === "racing" && now.marginLaps < 0

            y: 217
            width: 356
            height: 36
            Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "Fuel"; color: tank.short ? Ui.Theme.loss : Ui.Theme.caution }
            Rectangle {
                x: 62
                anchors.verticalCenter: parent.verticalCenter
                width: 280
                height: 22
                color: hud.titanium
                Rectangle { width: parent.width * (tank.now.share ?? 0); height: 22; color: tank.short ? Ui.Theme.alpha(Ui.Theme.loss, 0.7) : Ui.Theme.alpha(Ui.Theme.caution, 0.6) }
                Tight {
                    objectName: "enduranceFuel"
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: tank.now.laps === undefined ? "" : tank.short ? (-tank.now.marginLaps).toFixed(1) + " laps short of the flag" : tank.now.laps.toFixed(1) + " laps remaining"
                    size: 12
                    weight: 700
                    style: Text.Raised
                    styleColor: hud.voidInk
                }
                Tight {
                    x: 272 - width
                    anchors.verticalCenter: parent.verticalCenter
                    text: (tank.now.fuel ?? 0).toFixed(1) + " kg"
                    size: 12
                    weight: 700
                    style: Text.Raised
                    styleColor: hud.voidInk
                }
            }
            Hair { y: 36 }
        }
        Item {
            readonly property bool low: (hud.power.charge ?? 0) < 10

            id: batteryTank

            visible: hud.powered
            y: 253
            width: 356
            height: 36
            Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "ERS"; color: batteryTank.low ? Ui.Theme.loss : Ui.Theme.info }
            Rectangle {
                x: 62
                anchors.verticalCenter: parent.verticalCenter
                width: 280
                height: 22
                color: hud.titanium
                Rectangle { width: parent.width * (hud.power.charge ?? 0) / 100; height: 22; color: batteryTank.low ? Ui.Theme.alpha(Ui.Theme.loss, 0.7) : Ui.Theme.alpha(Ui.Theme.info, 0.55) }
                component Told: Tight { anchors.verticalCenter: parent.verticalCenter; size: 12; weight: 700; style: Text.Raised; styleColor: hud.voidInk }
                Told { objectName: "enduranceBattery"; x: 8; width: 220; elide: Text.ElideRight; text: Power.endurance(hud.power) }
                Told { x: 272 - width; text: Math.round(hud.power.charge ?? 0) + "%" }
            }
            Hair { y: 36 }
        }
        Repeater {
            id: dials
            model: ["TC", "ABS", "Bias", "Map"]
            Item {
                id: aid
                required property string modelData
                required property int index
                readonly property var now: hud.model.electronics[index] ?? ({ value: "" })
                readonly property real reach: dials.count > 0 ? 328 / 4 : 0
                x: 14 + index * reach + (reach - aidRow.width) * index / 3
                y: 254 + hud.batteryH
                width: aidRow.width
                height: 34
                Row {
                    id: aidRow
                    y: 10
                    spacing: 6
                    Word { y: 5; text: aid.modelData }
                    Tight { text: aid.now.value; size: 16; weight: 700; color: aid.now.working ? Ui.Theme.caution : hud.chalk }
                }
                Rectangle { visible: aid.now.working === true; y: 31; width: parent.width; height: 3; color: Ui.Theme.caution }
            }
        }
    }
}
