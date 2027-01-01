import QtQuick
import LibreCorsa.Native
import ".."
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui
import "power.js" as Power

// The drivers round the player, the delta on a strip and one compact cluster (the web's RacingLineHud.tsx and
// racing-line-pages.tsx). Top left the place, the lap and the flag over five cars; top centre the delta and the lap that it
// predicts; top right the lap's clock over the bare circuit; bottom centre rev lights, speed, gear and revs over the
// electronics and the fuel, a radar beside them; bottom right a box with four pages. One shape: a hard plate with one corner
// cut, and the logo's slant.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property color powerInk: Ui.Theme[Power.tone(power.charge ?? 0)]
    readonly property QtObject tables: model.tables
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool strips: (settings["hud.deltaBar"] ?? true) && !lights
    readonly property var pages: racing ? ["tyres", "fuel", "car", "order"] : ["tyres", "fuel", "car"]
    readonly property string chosenPage: settings["desktop.racingLinePage"] ?? "tyres"
    readonly property string page: pages.includes(chosenPage) ? chosenPage : "tyres"
    readonly property color shiftInk: model.shift ? Ui.Theme.cyan : volt

    // useRacingLineScale: the player's size, held to what the window has room for
    fit: Math.min(size, Math.floor(Math.min(frameW / 1552, height / 780) * 50) / 50)
    edge: Math.min(40, Math.max(16, width * 0.0167))
    cornerEdge: edge
    bottomTaken: 180
    bottomWidth: 640
    rightTaken: 227
    menuOver: "right"
    topEnd: strips ? delta.y + 78 * fit : 0
    extraY: edge + corner.height * fit
    extraWidth: 424
    ownRadar: true

    component Word: TightLabel {}
    component Tagged: Tight {
        size: 11
        weight: 800
        tracking: 0.14
        font.capitalization: Font.AllUppercase
    }
    component Hair: Rectangle {
        width: parent ? parent.width : 0
        height: 1
        color: hud.hair
    }
    /// Words on the scene
    component Side: Tight {
        size: 11
        weight: 700
        tracking: 0.16
        font.capitalization: Font.AllUppercase
        style: Text.Outline
        styleColor: "#a6000000"
    }
    // ---- Top left: place, lap and flag over the cars round the player ----
    Corner {
        id: corner

        sheet: hud
        part: "top-left"
        width: 424
        height: column.height

        Column {
            id: column

            width: parent.width

            Item {
                width: 424
                height: 49

                Slanted {
                    id: place

                    x: 5
                    width: placeText.implicitWidth + (hud.racing ? 36 : 32)
                    height: 46
                    fill: hud.volt

                    Heading {
                        id: placeText
                        objectName: "racingLinePlace"
                        anchors.centerIn: parent
                        text: hud.racing ? "P" + hud.race.position : hud.model.session
                        size: hud.racing ? 32 : 20
                        color: hud.voidInk
                    }
                }
                Slanted {
                    x: place.x + place.width - 1
                    width: (flag.visible ? flag.x : 419) - x
                    height: 46
                    fill: hud.plate

                    Row {
                        x: 16
                        height: parent.height
                        spacing: 14

                        Row {
                            visible: hud.racing
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Mono { anchors.baseline: field.baseline; text: "of"; size: 13; weight: 700; color: hud.slate }
                            Mono { id: field; text: hud.race.field; size: 17; weight: 700 }
                        }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Mono {
                                id: lapWord
                                objectName: "racingLineLap"
                                text: hud.racing ? hud.race.header.counter ?? "" : hud.model.lapWord
                                size: 17
                                weight: 700
                                font.capitalization: Font.AllUppercase
                                color: hud.racing && hud.race.header.lastLap ? Ui.Theme.caution : hud.chalk
                            }
                            Mono {
                                anchors.baseline: lapWord.baseline
                                text: hud.racing ? hud.race.header.of ?? "" : ""
                                size: 13
                                weight: 700
                                color: hud.slate
                            }
                        }
                    }
                }
                Slanted {
                    id: flag

                    readonly property string kind: hud.tables.flag.kind ?? ""
                    readonly property string icon: kind === "caution" || kind === "out" ? "warning" : kind === "finished" || kind === "lastLap" ? "chequered" : ""

                    objectName: "racingLineFlag"
                    visible: hud.racing && kind !== ""
                    x: 419 - width
                    width: flagRow.width + 32
                    height: 46
                    fill: ({ green: Ui.Theme.green, caution: Ui.Theme.amber, blue: Ui.Theme.azure, out: hud.loss })[kind] ?? hud.chalk

                    Row {
                        id: flagRow
                        anchors.centerIn: parent
                        spacing: 6
                        Ui.Icon {
                            visible: flag.icon !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            name: flag.icon
                            size: 14
                            colour: hud.voidInk
                        }
                        Tagged {
                            objectName: "racingLineFlagWord"
                            anchors.verticalCenter: parent.verticalCenter
                            text: hud.tables.flag.word ?? ""
                            color: hud.voidInk
                        }
                    }
                }
            }
            Item {
                width: 424
                height: rows.height + 30

                CutPlate { anchors.fill: parent; fill: hud.plate; bottomRight: 16 }
                Column {
                    id: rows

                    Repeater {
                        // Five at most: none is made anew
                        model: hud.racing ? Math.min(5, hud.tables.rows.length) : 0

                        Rectangle {
                            id: row

                            required property int index
                            readonly property var car: hud.tables.rows[hud.shownRows[index]] ?? ({})
                            readonly property color ink: car.player ? hud.voidInk : hud.chalk

                            objectName: "racingLineRow"
                            width: 424
                            height: 33
                            color: car.player ? hud.volt : "transparent"
                            opacity: car.out ? 0.5 : 1

                            Hair { visible: row.index > 0 }
                            Tight {
                                width: 38
                                anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: Text.AlignHCenter
                                text: row.car.position ?? ""
                                size: 15
                                weight: 700
                                color: row.ink
                            }
                            Rectangle {
                                x: 38
                                anchors.verticalCenter: parent.verticalCenter
                                width: 4
                                height: 19
                                color: row.car.player ? hud.voidInk : row.car.colour ?? "transparent"
                            }
                            Ui.UiText {
                                id: name
                                x: 53
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, 193 - (penalty.visible ? penalty.width + 16 : 8))
                                elide: Text.ElideRight
                                size: 16
                                weight: 600
                                color: row.ink
                                text: row.car.code ?? ""
                            }
                            Rectangle {
                                id: penalty
                                visible: (row.car.penalty ?? 0) > 0
                                x: name.x + name.width + 8
                                anchors.verticalCenter: parent.verticalCenter
                                width: penaltyText.implicitWidth + 8
                                height: 15
                                color: row.car.player ? hud.voidInk : Ui.Theme.caution
                                Tight {
                                    id: penaltyText
                                    anchors.centerIn: parent
                                    text: "+" + (row.car.penalty ?? 0) + "s"
                                    size: 11
                                    weight: 700
                                    color: row.car.player ? hud.volt : hud.voidInk
                                }
                            }
                            Garage.CompoundGlyph { x: 246; anchors.verticalCenter: parent.verticalCenter; compound: row.car.compound ?? "" }
                            Tagged {
                                visible: row.car.out === true
                                x: 354 - width
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Out"
                                color: row.ink
                            }
                            Ui.Icon {
                                visible: !row.car.out && row.car.finished === true
                                x: 338
                                anchors.verticalCenter: parent.verticalCenter
                                name: "chequered"
                                size: 16
                                colour: row.ink
                            }
                            Tight {
                                objectName: "racingLineGap"
                                visible: !row.car.out && !row.car.finished
                                x: 354 - width
                                anchors.verticalCenter: parent.verticalCenter
                                text: row.car.gap ? (row.car.ahead ? "+" : "−") + row.car.gap : ""
                                size: 16
                                weight: 700
                                color: row.ink
                            }
                            GapMove {
                                x: 410 - width
                                anchors.verticalCenter: parent.verticalCenter
                                change: row.car.change ?? ""
                                trend: row.car.trend ?? 0
                            }
                        }
                    }
                }
                Item {
                    id: foot

                    readonly property var limits: hud.model.limitsFoot

                    y: rows.height
                    width: 424
                    height: 30

                    Hair { visible: rows.height > 0 }
                    Row {
                        x: 14
                        height: parent.height
                        spacing: 16

                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Word { anchors.verticalCenter: parent.verticalCenter; text: hud.day.roadSurface }
                            Tight {
                                anchors.verticalCenter: parent.verticalCenter
                                text: hud.warmth(hud.day.airTemperature) + " / " + hud.warmth(hud.day.roadTemperature)
                                size: 12
                                weight: 700
                            }
                            Ui.Icon {
                                visible: hud.day.raining
                                anchors.verticalCenter: parent.verticalCenter
                                name: hud.day.rainingHard ? "weatherStorm" : "weatherRain"
                                size: 14
                                colour: hud.day.rainingHard ? Ui.Theme.info : hud.fog
                            }
                        }
                        Row {
                            visible: (foot.limits.count ?? "") !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Word { anchors.verticalCenter: parent.verticalCenter; text: "Limits" }
                            Tight {
                                objectName: "racingLineLimits"
                                anchors.verticalCenter: parent.verticalCenter
                                text: (foot.limits.count ?? "").replace("/", " / ")
                                size: 12
                                weight: 700
                                color: foot.limits.any ? Ui.Theme.caution : hud.chalk
                            }
                            Rectangle {
                                visible: (foot.limits.penalty ?? "") !== ""
                                anchors.verticalCenter: parent.verticalCenter
                                width: footPenalty.implicitWidth + 8
                                height: 15
                                color: hud.loss
                                Tight { id: footPenalty; anchors.centerIn: parent; text: foot.limits.penalty ?? ""; size: 11; weight: 700; color: hud.voidInk }
                            }
                        }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5
                            Word { anchors.verticalCenter: parent.verticalCenter; text: "Time" }
                            Tight { anchors.verticalCenter: parent.verticalCenter; text: hud.model.sessionLine.clock ?? ""; size: 12; weight: 700 }
                        }
                    }
                }
            }
        }
    }
    readonly property var shownRows: tables.rows.length > 0 ? tables.around(5) : []

    // ---- Top centre: the delta on a strip of a second each way ----
    Corner {
        id: delta

        objectName: "racingLineDelta"
        sheet: hud
        part: "top-center"
        visible: hud.strips
        width: 500
        height: 72

        Slanted {
            width: 500
            height: 18
            fill: hud.plate

            // Each half grows from the middle: gained to the left, lost to the right
            Item {
                anchors.fill: parent
                anchors.topMargin: 3
                anchors.bottomMargin: 3

                Slanted {
                    objectName: "racingLineDeltaBar"
                    readonly property real share: Math.min(1, Math.abs(hud.model.deltaSeconds))
                    x: hud.model.deltaSeconds <= 0 ? 250 - width : 250
                    width: 250 * share
                    height: 12
                    visible: share > 0
                    fill: hud.model.deltaSeconds <= 0 ? Ui.Theme.gain : Ui.Theme.loss
                }
            }
            Slanted { x: 125; y: 5; width: 1; height: 8; fill: "#40ffffff" }
            Slanted { x: 375; y: 5; width: 1; height: 8; fill: "#40ffffff" }
            Slanted { x: 249; y: -4; width: 2; height: 26; fill: hud.chalk }
        }
        Slanted {
            id: figure

            x: (500 - width) / 2
            y: 25
            width: figureText.implicitWidth + 36
            height: 45
            fill: hud.plate

            Tight {
                id: figureText
                objectName: "racingLineDeltaText"
                anchors.centerIn: parent
                text: hud.model.delta
                size: 34
                tracking: -0.02
                color: hud.model.deltaColor
            }
        }
        Side { x: figure.x - 16 - width; y: 42; text: "Δ Best lap" }
        Row {
            visible: hud.model.predictedTrend !== 0
            x: figure.x + figure.width + 16
            y: 38
            spacing: 8
            Side { y: 5; text: "Pred" }
            Side { text: hud.model.predicted; size: 17; tracking: 0 }
        }
    }

    // ---- Top right: the lap's clock, its sectors, the last and the best; the bare circuit ----
    Corner {
        id: timing

        sheet: hud
        part: "top-right"
        width: 340
        height: plate.height + 17 + circuit.height

        Item {
            id: plate

            width: 340
            height: 165

            CutPlate { anchors.fill: parent; fill: hud.plate; bottomLeft: 16 }
            Word { x: 16; y: 14; text: "Lap time" }
            Rectangle {
                objectName: "racingLineInvalid"
                visible: hud.model.lapInvalid
                x: 324 - width
                y: 10
                width: invalidRow.width + 12
                height: 18
                color: hud.loss
                Row {
                    id: invalidRow
                    anchors.centerIn: parent
                    spacing: 4
                    Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: "trackLimits"; size: 12; colour: hud.voidInk }
                    Tagged { anchors.verticalCenter: parent.verticalCenter; text: "Invalid"; color: hud.voidInk }
                }
            }
            Row {
                visible: !hud.model.lapInvalid && hud.model.deltaSeconds < 0
                x: 324 - width
                y: 14
                spacing: 4
                Race.Trend { size: 9; colour: Ui.Theme.gain }
                Word { text: "On a PB"; color: Ui.Theme.gain }
            }
            Word { visible: !hud.model.lapInvalid && hud.model.lapWord === "Out lap"; x: 324 - width; y: 14; text: "Out lap" }
            Tight {
                objectName: "racingLineClock"
                x: 16
                y: 33
                text: hud.model.lapClock
                size: 44
                tracking: -0.02
                color: hud.model.lapInvalid ? hud.loss : hud.chalk
            }
            Repeater {
                model: 3

                Item {
                    id: sector

                    required property int index
                    readonly property var now: hud.model.sectors[index] ?? ({ time: "", fill: 0 })
                    readonly property color ink: now.done ? now.colour : now.lit ? hud.chalk : Ui.Theme.dim

                    x: 16 + index * 103.67
                    y: 86
                    width: 100.67

                    Rectangle {
                        width: parent.width
                        height: 6
                        color: sector.now.done ? sector.now.colour : hud.titanium
                        Rectangle {
                            visible: !sector.now.done
                            width: parent.width * sector.now.fill
                            height: 6
                            color: hud.fog
                        }
                    }
                    Row {
                        y: 13
                        spacing: 6
                        Tight { y: 3; text: "S" + (sector.index + 1); size: 10; weight: 800; tracking: 0.12; color: sector.now.done ? sector.ink : hud.slate }
                        Tight { text: sector.now.done || sector.now.lit ? sector.now.time : "--.---"; size: 14; weight: 700; color: sector.ink }
                        Race.Trend {
                            visible: sector.now.done === true
                            anchors.verticalCenter: parent.verticalCenter
                            size: 7
                            up: !(sector.now.tag ?? "").includes("+")
                            colour: sector.ink
                        }
                    }
                }
            }
            Rectangle { y: 125; width: 340; height: 1; color: hud.hair }
            Rectangle { x: 169; y: 126; width: 1; height: 39; color: hud.hair }
            Word { x: 16; y: 142; text: "Last" }
            Tight {
                x: 153 - width
                y: 136
                text: hud.model.last
                size: 17
                font.strikeout: hud.model.lastInvalid
                color: hud.model.lastInvalid ? hud.loss : hud.chalk
            }
            Word { x: 186; y: 142; text: "Best" }
            Row {
                readonly property bool held: Qt.colorEqual(hud.model.bestColor, Ui.Theme.best)

                x: 324 - width
                y: 136
                spacing: 4
                Ui.Icon { visible: parent.held; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 12; colour: Ui.Theme.best }
                Tight { text: hud.model.best; size: 17; color: parent.held ? Ui.Theme.best : hud.chalk }
            }
        }
        TrackMap {
            id: circuit

            model: hud.model
            x: 336 - width
            y: plate.height + 17
            boxWidth: 300
            boxHeight: 204
            sectorColours: hud.model.sectors.map(s => s.done ? s.colour : "transparent")
            numbered: place => hud.shownRows.includes(place - 1)
        }
    }

    // ---- Bottom centre: rev lights; speed, gear and revs; the electronics and the fuel ----
    Corner {
        id: cluster

        objectName: "racingLineCluster"
        sheet: hud
        part: "bottom-center"
        width: 640
        height: 168

        readonly property var pedals: hud.model.pedals

        component Pedal: Rectangle {
            property real asked
            property real through
            property color ink

            width: 9
            height: 62
            color: hud.titanium
            Rectangle { y: 62 - height; width: 9; height: 62 * parent.asked; color: Ui.Theme.caution }
            Rectangle { y: 62 - height; width: 9; height: 62 * parent.through; color: parent.ink }
        }
        component Dial: Row {
            id: dial

            property string word
            property string value
            property string unit
            property bool working: false

            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            spacing: 9
            Rectangle {
                visible: dial.word !== ""
                anchors.verticalCenter: parent.verticalCenter
                width: dialWord.implicitWidth + (dial.working ? 8 : 0)
                height: 16
                color: dial.working ? Ui.Theme.caution : "transparent"
                Word { id: dialWord; anchors.centerIn: parent; text: dial.word; color: dial.working ? hud.voidInk : hud.slate }
            }
            Tight {
                id: dialValue
                anchors.verticalCenter: parent.verticalCenter
                text: dial.value
                size: 18
                weight: 700
                font.capitalization: Font.AllUppercase
            }
            Word {
                visible: dial.unit !== ""
                leftPadding: -5
                anchors.bottom: dialValue.bottom
                anchors.bottomMargin: 2
                text: dial.unit
            }
        }

        Row {
            x: 74
            spacing: 4
            Repeater {
                model: 15
                Slanted {
                    required property int index
                    readonly property color lit: hud.revLights[index] ?? "transparent"
                    width: (492 - 14 * 4) / 15
                    height: 10
                    fill: lit.a > 0 ? lit : "#cc08090d"
                }
            }
        }
        CutPlate { y: 17; width: 256; height: 108; fill: hud.plate; topLeft: 22 }
        Pedal { objectName: "racingLineBrake"; x: 30; y: 40; asked: cluster.pedals.brake; through: cluster.pedals.brakeOut; ink: Ui.Theme.brake }
        Pedal { x: 44; y: 40; asked: cluster.pedals.throttle; through: cluster.pedals.throttleOut; ink: Ui.Theme.throttle }
        Tight {
            objectName: "racingLineSpeed"
            x: 228 - width
            y: 34
            text: hud.model.speed
            size: 66
            tracking: -0.04
        }
        Word { x: 228 - width; y: 104; text: hud.model.speedUnit }
        CutPlate { x: 384; y: 17; width: 256; height: 108; fill: hud.plate; bottomRight: 22 }
        Slanted {
            x: 245
            y: 17
            width: 150
            height: 108
            fill: hud.shiftInk
            Heading {
                objectName: "racingLineGear"
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -1
                text: hud.model.gear
                size: 98
                color: hud.voidInk
            }
        }
        // A battery, or the revs
        Row {
            x: 416
            y: 44
            height: 20
            spacing: 8
            Word { anchors.verticalCenter: parent.verticalCenter; text: hud.powered ? "ERS" : "RPM"; color: hud.powered ? Ui.Theme.info : hud.slate }
            FlapTag { visible: hud.model.flaps.label !== undefined; anchors.verticalCenter: parent.verticalCenter; flaps: hud.model.flaps; idle: "#14ffffff"; pad: 6; tracking: 0.14 }
        }
        Row {
            objectName: "racingLineBattery"
            visible: hud.powered
            x: 610 - width
            y: 33
            spacing: 2
            Tight { id: percent; text: Math.round(hud.power.charge ?? 0); size: 40; tracking: -0.02 }
            Tight { anchors.baseline: percent.baseline; text: "%"; size: 15; color: hud.slate }
        }
        Tight { visible: !hud.powered; x: 610 - width; y: 38; text: hud.model.rpm; size: 34; tracking: -0.02 }
        Rectangle {
            x: 416
            y: 83
            width: 194
            height: 6
            color: hud.titanium
            Rectangle { width: parent.width * (hud.powered ? hud.power.charge / 100 : hud.model.rpmBar); height: 6; color: hud.powered ? hud.powerInk : hud.model.shift ? hud.shiftInk : hud.chalk }
        }
        Word { visible: hud.powered; x: 416; y: 97; text: hud.power.mode ?? "" }
        Word {
            readonly property var said: Power.racingLine(hud.power)
            objectName: "racingLineEnergy"
            visible: hud.powered
            x: 610 - width
            y: 97
            text: said[0]
            color: Ui.Theme[said[1]]
        }
        Row {
            visible: !hud.powered
            x: 416
            y: 97
            spacing: 5
            Word { text: "Top" }
            Word { objectName: "racingLineTop"; text: (hud.tables.car.top ?? "") + " " + (hud.tables.car.topUnit ?? ""); color: hud.chalk }
        }
        Word { visible: hud.model.shift && !hud.powered; x: 610 - width; y: 97; text: "Shift"; color: hud.shiftInk }

        Repeater {
            model: [[0, 195], [198, 195], [396, 244]]
            Slanted { required property var modelData; x: modelData[0]; y: 128; width: modelData[1]; height: 40; fill: hud.plate }
        }
        Row {
            x: (195 - width) / 2
            y: 128
            height: 40
            spacing: 17
            Dial { word: "TC"; value: hud.model.electronics[0].value; working: hud.model.electronics[0].working }
            Dial { word: "ABS"; value: hud.model.electronics[1].value; working: hud.model.electronics[1].working }
        }
        Row {
            x: 198 + (195 - width) / 2
            y: 128
            height: 40
            spacing: 17
            Dial { word: "Bias"; value: hud.model.electronics[2].value }
            Dial { word: "Map"; value: hud.model.electronics[3].value }
        }
        Row {
            x: 396 + (244 - width) / 2
            y: 128
            height: 40
            spacing: 13
            Dial { word: "Fuel"; value: hud.model.fuel.kg; unit: "kg" }
            Dial { value: hud.tables.fuel.laps === undefined ? "--" : hud.tables.fuel.laps.toFixed(1); unit: "laps" }
        }
        RadarItem {
            objectName: "racingLineRadar"
            x: -34 - width
            y: parent.height - 4 - height
            width: 140
            height: 140
            detail: hud.fit * Screen.devicePixelRatio
            close: true
            model: hud.model
            opacity: (hud.settings["hud.radar"] ?? true) && !hud.lights ? hud.model.closeRadarOpacity : 0
            visible: opacity > 0

            Behavior on opacity {
                NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
            }
        }
    }
    readonly property var revLights: (model.rpm, model.revLights(15))

    // ---- Bottom right: a box with its pages ----
    Corner {
        id: box

        sheet: hud
        part: "bottom-right"
        width: 404
        height: 227

        Row {
            x: 5
            spacing: 3
            Repeater {
                model: hud.pages

                Item {
                    id: tab

                    required property string modelData
                    readonly property bool on: hud.page === modelData

                    objectName: "racingLineTab-" + modelData
                    width: (394 - 3 * (hud.pages.length - 1)) / hud.pages.length
                    height: 30

                    Slanted { visible: tab.on; anchors.fill: parent; fill: "#bfffffff" }
                    Slanted {
                        anchors.fill: parent
                        anchors.margins: tab.on ? 1 : 0
                        fill: tab.on ? Ui.Theme.line : hover.hovered ? hud.titanium : hud.plate
                    }
                    Tagged {
                        anchors.centerIn: parent
                        text: tab.modelData
                        color: tab.on || hover.hovered ? hud.chalk : hud.slate
                    }
                    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: hud.chosen("desktop.racingLinePage", tab.modelData) }
                }
            }
        }
        CutPlate { y: 33; width: 404; height: 194; fill: hud.plate; bottomRight: 16 }
        Loader {
            objectName: "racingLinePage"
            x: 16
            y: 45
            width: 372
            height: 166
            sourceComponent: ({ tyres: tyresPage, fuel: fuelPage, car: carPage, order: orderPage })[hud.page]
        }
    }

    Component {
        id: tyresPage

        Item {
            component Tread: Row {
                property var strips: []
                spacing: 2
                Repeater {
                    model: 3
                    Rectangle { required property int index; width: 12.67; height: 56; color: parent.strips[index]?.heat ?? "transparent" }
                }
            }
            component Told: Item {
                id: told

                property var tyre: ({})
                property bool outer: true
                // Hot and cold from 5 degrees outside the window
                readonly property string word: tyre.flat ? "Flat" : tyre.outside > 5 ? "Hot" : tyre.outside < -5 ? "Cold" : ""
                readonly property color ink: word === "" ? hud.chalk : word === "Cold" ? Ui.Theme.cold : Ui.Theme.loss

                width: 89
                height: 41
                Tight { id: degrees; x: told.outer ? 89 - width : 0; text: told.tyre.temp ?? ""; size: 22; color: told.ink }
                Word { x: told.outer ? degrees.x - 6 - width : degrees.width + 6; y: 10; text: told.word; color: told.ink }
                Row {
                    x: told.outer ? 89 - width : 0
                    y: 28
                    spacing: 3
                    Tight { text: told.tyre.pressure ?? ""; size: 13; color: hud.fog }
                    Tight { y: 2; text: hud.model.pressureUnit; size: 10; tracking: 0.08; font.capitalization: Font.AllUppercase; color: hud.slate }
                }
            }
            component Axle: Item {
                id: axle

                property int first
                readonly property var near: hud.tables.tyres[first] ?? ({})
                readonly property var far: hud.tables.tyres[first + 1] ?? ({})

                width: 372
                height: 56
                Told { y: 8; tyre: axle.near }
                Tread { x: 98; strips: axle.near.strips ?? [] }
                Rectangle { x: 169; y: 6; width: 6; height: 26; color: axle.near.glow ?? "transparent" }
                Rectangle { x: 197; y: 6; width: 6; height: 26; color: axle.far.glow ?? "transparent" }
                Row {
                    x: 149 + (74 - width) / 2
                    y: 37
                    spacing: 7
                    Tight { text: (axle.near.brake ?? "").replace("°", ""); size: 13; weight: 700 }
                    Tight { text: "·"; size: 13; weight: 700; color: hud.slate }
                    Tight { text: (axle.far.brake ?? "").replace("°", ""); size: 13; weight: 700 }
                }
                Tread { x: 232; strips: axle.far.strips ?? [] }
                Told { x: 283; y: 8; tyre: axle.far; outer: false }
            }

            Garage.CompoundGlyph { compound: hud.model.tyreSet.compound }
            Heading { x: 26; y: 1; text: hud.model.tyreSet.word; size: 16 }
            Word { x: 34 + parent.children[1].width; y: 5; text: hud.model.tyreSet.life }
            Word { x: 372 - width; y: 5; text: "Window " + (hud.tables.window[0] ?? "") + "–" + (hud.tables.window[1] ?? "") }
            Axle { y: 29; first: 0 }
            Hair { y: 97 }
            Axle { y: 110; first: 2 }
        }
    }
    Component {
        id: fuelPage

        Item {
            id: fuelSheet

            readonly property var now: hud.tables.fuel
            function places(value, digits) {
                return value === undefined ? "--" : value.toFixed(digits);
            }
            component Fact: Column {
                id: fact

                property string word
                property string value
                property string unit
                property string note
                property color ink: hud.chalk
                property bool big: false

                spacing: big ? 9 : 8
                Word { text: fact.word }
                Row {
                    spacing: 4
                    Tight { id: factValue; text: fact.value; size: fact.big ? 36 : 17; color: fact.ink }
                    Tight {
                        anchors.bottom: factValue.bottom
                        anchors.bottomMargin: fact.big ? 4 : 1
                        text: fact.unit
                        size: fact.big ? 13 : 10
                        tracking: 0.08
                        font.capitalization: Font.AllUppercase
                        color: hud.slate
                    }
                }
                Word { visible: fact.note !== ""; topPadding: -2; text: fact.note; color: fact.ink }
            }

            Word { visible: !empty.has; anchors.centerIn: parent; text: "No fuel system" }
            Item {
                id: empty

                readonly property bool has: fuelSheet.now.fuel > 0.01 || fuelSheet.now.used > 0.01

                anchors.fill: parent
                visible: has
                Fact { big: true; word: "On board"; value: fuelSheet.places(fuelSheet.now.fuel, 1); unit: "kg" }
                Fact {
                    x: 194
                    big: true
                    word: "Laps of fuel"
                    value: fuelSheet.places(fuelSheet.now.laps, 1)
                    unit: "laps"
                    ink: fuelSheet.now.low ? Ui.Theme.caution : hud.chalk
                }
                Rectangle {
                    y: 68
                    width: 372
                    height: 6
                    color: hud.titanium
                    Rectangle { width: parent.width * (fuelSheet.now.share ?? 0); height: 6; color: fuelSheet.now.low ? Ui.Theme.caution : hud.chalk }
                }
                Hair { y: 102 }
                Fact { y: 115; word: "Per lap"; value: fuelSheet.places(fuelSheet.now.perLap, 2); unit: "kg" }
                Fact {
                    readonly property bool racing: fuelSheet.now.toGo !== undefined
                    x: 129
                    y: 115
                    word: racing ? "Laps to go" : "Used"
                    value: fuelSheet.places(racing ? fuelSheet.now.toGo : fuelSheet.now.used, 1)
                    unit: racing ? "" : "kg"
                }
                Fact {
                    readonly property var margin: fuelSheet.now.marginKg
                    visible: fuelSheet.now.toGo !== undefined
                    x: 258
                    y: 115
                    word: "At flag"
                    value: margin === undefined ? "--" : (margin < 0 ? "−" : "+") + Math.abs(margin).toFixed(1)
                    unit: "kg"
                    note: margin === undefined ? "" : margin < 0 ? "Short" : "Spare"
                    ink: margin === undefined ? hud.chalk : margin < 0 ? Ui.Theme.loss : Ui.Theme.gain
                }
            }
        }
    }
    Component {
        id: carPage

        Item {
            id: carSheet

            readonly property var broken: hud.tables.damage
            readonly property int percent: Math.round((broken.overall ?? 0) * 100)
            function inkOf(level) {
                return level >= 0.4 ? Ui.Theme.loss : level >= 0.1 ? Ui.Theme.caution : hud.fog;
            }

            CarFromAbove { width: 100; height: 166; damage: carSheet.broken; wheels: true; open: hud.model.openCar }
            Ui.Icon { visible: carSheet.percent > 0; x: 116; y: 2; name: "damage"; size: 14; colour: damageWord.color }
            Tagged {
                id: damageWord
                x: carSheet.percent > 0 ? 136 : 116
                y: 4
                text: carSheet.percent > 0 ? "Damage " + carSheet.percent + "%" : "No damage"
                size: carSheet.percent > 0 ? 11 : 10
                color: carSheet.percent >= 40 ? Ui.Theme.loss : carSheet.percent > 0 ? Ui.Theme.caution : hud.slate
            }
            Rectangle {
                visible: (carSheet.broken.flats ?? []).includes(true)
                x: 372 - width
                width: punctureText.implicitWidth + 12
                height: 17
                color: hud.loss
                Tagged { id: punctureText; anchors.centerIn: parent; text: "Puncture"; color: hud.voidInk }
            }
            Repeater {
                model: ["front", "rear", "left", "right"]

                Item {
                    id: zone

                    required property string modelData
                    required property int index
                    readonly property real level: carSheet.broken[modelData] ?? 0

                    x: 116
                    y: 28 + index * 22
                    width: 256
                    height: 13
                    Word { anchors.verticalCenter: parent.verticalCenter; text: zone.modelData }
                    Rectangle {
                        x: 60
                        anchors.verticalCenter: parent.verticalCenter
                        width: 150
                        height: 6
                        color: hud.titanium
                        Rectangle { width: 150 * Math.min(1, zone.level); height: 6; color: carSheet.inkOf(zone.level) }
                    }
                    Tight { x: 256 - width; text: Math.round(zone.level * 100) + "%"; size: 13; weight: 700; color: carSheet.inkOf(zone.level) }
                }
            }
            Rectangle { x: 116; y: 138; width: 256; height: 1; color: hud.hair }
            Word { x: 116; y: 155; text: "Top speed" }
            Row {
                x: 372 - width
                y: 149
                spacing: 4
                Tight { text: hud.tables.car.top ?? ""; size: 17 }
                Tight { y: 6; text: hud.tables.car.topUnit ?? ""; size: 10; tracking: 0.08; font.capitalization: Font.AllUppercase; color: hud.slate }
            }
        }
    }
    Component {
        id: orderPage

        Item {
            id: orderSheet

            readonly property bool toLeader: hud.settings["hud.towerGaps"] === "leader"
            readonly property var shown: hud.tables.rows.length > 0 ? hud.tables.leaders(6) : []

            Word { text: "Running order" }
            Word { x: 372 - width; text: orderSheet.toLeader ? "To leader" : "Interval" }
            Repeater {
                model: orderSheet.shown.length

                Rectangle {
                    id: place

                    required property int index
                    readonly property var car: hud.tables.rows[orderSheet.shown[index]] ?? ({})
                    readonly property color ink: car.player ? hud.voidInk : hud.chalk

                    objectName: "racingLineOrder"
                    y: 166 - (orderSheet.shown.length - index) * 25
                    width: 372
                    height: 25
                    color: car.player ? hud.volt : "transparent"
                    opacity: car.out ? 0.5 : 1
                    Hair {}
                    Tight { width: 26; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignHCenter; text: place.car.position ?? ""; size: 12; weight: 700; color: place.ink }
                    Rectangle { x: 26; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 14; color: place.car.player ? hud.voidInk : place.car.colour ?? "transparent" }
                    Ui.UiText { x: 39; anchors.verticalCenter: parent.verticalCenter; width: 170; elide: Text.ElideRight; size: 13; weight: 600; color: place.ink; text: place.car.code ?? "" }
                    Garage.CompoundGlyph { x: 212; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; compound: place.car.compound ?? "" }
                    Tight { x: 310 - width; anchors.verticalCenter: parent.verticalCenter; text: place.car.last ?? ""; size: 12; color: place.car.player ? hud.voidInk : hud.fog }
                    Ui.Icon { visible: place.car.finished === true && !place.car.out; x: 350; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: place.ink }
                    Tight {
                        readonly property bool word: place.car.out || place.index === 0
                        visible: place.car.out || !place.car.finished
                        x: 364 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: place.car.out ? "OUT" : place.index === 0 ? "LEAD" : hud.lights ? "" : "+" + (orderSheet.toLeader ? place.car.toLeader : place.car.interval)
                        size: word ? 11 : 12
                        weight: word ? 800 : 700
                        tracking: word ? 0.14 : 0
                        color: place.ink
                    }
                }
            }
        }
    }
}
