import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import ".."
import "../garage" as Garage
import "../ui" as Ui
import "power.js" as Power

// Tables, as an engineer has them (the web's PitWallHud.tsx and PitWallPages.tsx). Top left the lap's timing with its
// sectors, the cars before and behind, the track limits; top centre the delta to the best lap and the call of a car beside;
// top right the weather; bottom left the cars near on the road over the gear, the speed, the pedals and the wheel; bottom
// right a box of five pages over the fuel and the electronics. No differential to set from the seat: no car here has
// one.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject tables: model.tables
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool underWay: racing && race.phase === "racing"
    // usePitWallFit: less where the window is low or narrow
    readonly property bool small: height / size < 850
    readonly property bool tiny: height / size < 620
    readonly property bool narrow: frameW / size < 1240
    readonly property bool strips: (settings["hud.deltaBar"] ?? true) && !lights
    readonly property color box: "#ed08090d" // void at 93 %
    readonly property color edgeLine: Ui.Theme.line
    readonly property color hairline: "#17ffffff" // white at 9 %
    /// Not remembered: it opens on the tyres
    property string page: "tyres"

    fit: size
    edge: Math.min(32, Math.max(12, width * 0.0167))
    cornerEdge: edge
    bottomTaken: 0
    leftTaken: wall.height
    rightTaken: 302
    menuOver: "right"
    topEnd: lights ? 0 : Math.max(edge, mirrorEnd) + (strips ? 88 : 30) * fit
    extraY: edge + timing.height * fit
    extraWidth: 344
    ownRadar: true
    ownDamage: true
    ownSplits: true

    function signed(value, digits) {
        return (value >= 0 ? "+" : "−") + Math.abs(value).toFixed(digits);
    }
    function places(value, digits) {
        return value === undefined ? "--" : value.toFixed(digits);
    }

    component Word: TightLabel {}
    component Hair: Rectangle {
        width: parent ? parent.width : 0
        height: 1
        color: hud.hairline
    }
    component Upright: Rectangle {
        width: 1
        height: parent ? parent.height : 0
        color: hud.hairline
    }
    component Box: Rectangle {
        color: hud.box
        border.width: 1
        border.color: hud.edgeLine
    }

    // ---- Top left: the lap's timing ----
    Corner {
        id: timing

        sheet: hud
        part: "top-left"
        width: 344
        height: timingLines.height + 2

        /// A word and its reading
        component Line: Item {
            property string word
            property bool big: false
            width: 342
            height: big ? 40 : 27
            Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: parent.word }
            Hair { y: parent.height - 1 }
        }

        Box { anchors.fill: parent }
        Column {
            id: timingLines

            x: 1
            y: 1

            Item {
                width: 342
                height: 54

                Rectangle {
                    id: place
                    width: placeText.implicitWidth + 28
                    height: 53
                    color: hud.racing ? hud.volt : hud.titanium
                    Heading {
                        id: placeText
                        objectName: "pitWallPlace"
                        anchors.centerIn: parent
                        text: hud.racing ? "P" + hud.race.position : hud.model.session
                        size: hud.racing ? 34 : 19
                        color: hud.racing ? hud.voidInk : hud.chalk
                    }
                }
                Column {
                    x: place.width + 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Tight { visible: hud.racing; text: "of " + hud.race.field; size: 17; weight: 700 }
                    Tight {
                        objectName: "pitWallLap"
                        text: hud.racing ? (hud.race.header.counter ?? "") + " " + (hud.race.header.of ?? "") : hud.model.lapWord
                        size: 17
                        weight: 700
                        font.capitalization: Font.AllUppercase
                        color: hud.racing && hud.race.header.lastLap ? Ui.Theme.caution : hud.chalk
                    }
                }
                Rectangle {
                    id: flag
                    readonly property string kind: hud.tables.flag.kind ?? ""
                    readonly property string word: hud.tables.flag.word ?? ""
                    visible: hud.racing && kind !== ""
                    x: 342 - width
                    width: Math.min(112, flagRow.width + 24)
                    height: 53
                    color: ({ grid: hud.titanium, green: Ui.Theme.green, caution: Ui.Theme.amber, blue: hud.cyan, out: hud.loss })[kind] ?? hud.chalk
                    Row {
                        id: flagRow
                        anchors.centerIn: parent
                        spacing: 6
                        Ui.Icon { visible: flag.kind === "finished"; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: hud.voidInk }
                        Mono {
                            objectName: "pitWallFlag"
                            width: Math.min(implicitWidth, 88)
                            anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: ({ "Double yellow": "Dbl yellow", "Blue flag": "Blue", Finished: "Finish" })[flag.word] ?? flag.word
                            size: 11
                            weight: 800
                            tracking: 0.14
                            font.capitalization: Font.AllUppercase
                            color: flag.kind === "grid" ? hud.chalk : hud.voidInk
                        }
                    }
                }
                Rectangle { y: 53; width: 342; height: 1; color: hud.edgeLine }
            }
            Line {
                word: "Current"
                big: true
                Row {
                    x: 330 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Plaque { objectName: "pitWallInvalid"; visible: hud.model.lapInvalid; anchors.verticalCenter: parent.verticalCenter; icon: "trackLimits"; text: "Invalid" }
                    Tight { objectName: "pitWallClock"; text: hud.model.lapClock; size: 26; tracking: -0.02; color: hud.model.lapInvalid ? hud.loss : hud.chalk }
                }
            }
            Line {
                word: "Last"
                Row {
                    x: 330 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Ui.Icon { visible: hud.model.lastInvalid; name: "trackLimits"; size: 14; colour: hud.loss }
                    Tight { text: hud.model.last; size: 15; color: hud.model.lastInvalid ? hud.loss : hud.chalk }
                }
            }
            Line {
                word: "Best"
                Row {
                    readonly property bool held: Qt.colorEqual(hud.model.bestColor, Ui.Theme.best)
                    x: 330 - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Ui.Icon { visible: parent.held; name: "time"; size: 14; colour: Ui.Theme.best }
                    Tight { text: hud.model.best; size: 15; color: parent.held ? Ui.Theme.best : text.startsWith("-") ? hud.chalk : Ui.Theme.gain }
                }
            }
            Line {
                word: "Optimal"
                Tight { x: 330 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.optimal; size: 15 }
            }

            // The sectors: a table, or one line where there is little room
            Item {
                visible: hud.small
                width: 342
                height: 27
                Repeater {
                    model: 3
                    Row {
                        id: shortSector
                        required property int index
                        readonly property var now: hud.tables.sectors[index] ?? ({})
                        x: 12 + index * 106
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Word { anchors.verticalCenter: parent.verticalCenter; text: "S" + (shortSector.index + 1); color: shortSector.now.state === "toCome" ? hud.slate : hud.chalk }
                        Tight { text: shortSector.now.time ?? ""; size: 14; color: shortSector.now.mark ? shortSector.now.colour : shortSector.now.state === "toCome" ? Ui.Theme.dim : hud.chalk }
                    }
                }
                Hair { y: 26 }
            }
            Rectangle {
                visible: !hud.small
                width: 342
                height: 22
                color: Ui.Theme.alpha(Ui.Theme.carbon, 0.6)
                Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Sector" }
                Word { x: 238 - width; anchors.verticalCenter: parent.verticalCenter; text: "Time" }
                Word { x: 330 - width; anchors.verticalCenter: parent.verticalCenter; text: "Δ Best" }
                Hair { y: 21 }
            }
            Repeater {
                model: hud.small ? 0 : 3
                Item {
                    id: sector
                    required property int index
                    readonly property var now: hud.tables.sectors[index] ?? ({})
                    readonly property color ink: now.mark ? now.colour : hud.chalk
                    objectName: "pitWallSector"
                    width: 342
                    height: 25
                    Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "S" + (sector.index + 1); color: sector.now.state === "toCome" ? hud.slate : hud.chalk }
                    Tight {
                        x: 152 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: ({ best: "Best", pb: "PB" })[sector.now.mark] ?? ""
                        size: 10
                        weight: 800
                        tracking: 0.12
                        font.capitalization: Font.AllUppercase
                        color: sector.ink
                    }
                    Tight { x: 238 - width; anchors.verticalCenter: parent.verticalCenter; text: sector.now.time ?? ""; size: 14; color: sector.now.state === "toCome" ? Ui.Theme.dim : sector.ink }
                    Tight { x: 330 - width; anchors.verticalCenter: parent.verticalCenter; text: sector.now.state === "running" ? "live" : sector.now.delta ?? ""; size: 14; color: sector.now.state === "done" ? sector.ink : hud.slate }
                    Hair { y: 24 }
                }
            }

            // The cars before and behind in the order
            Repeater {
                model: hud.racing ? [1, -1] : []
                Item {
                    id: near
                    required property int modelData
                    readonly property var car: hud.tables.rows.find(r => r.side === modelData) ?? null
                    objectName: "pitWallNear"
                    width: 342
                    height: 27
                    Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: near.modelData > 0 ? "Ahead" : "Behind" }
                    Rectangle { visible: near.car !== null; x: 79; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 15; color: near.car?.colour ?? "transparent" }
                    Tight { x: 88; anchors.verticalCenter: parent.verticalCenter; text: near.car?.code ?? "--"; size: 14; weight: 700; tracking: 0.04; color: near.car ? hud.chalk : Ui.Theme.dim }
                    Tight { x: 264 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.underWay ? near.car?.gap ?? "" : ""; size: 15; weight: 700 }
                    GapMove { x: 330 - width; anchors.verticalCenter: parent.verticalCenter; change: hud.underWay ? near.car?.change ?? "" : ""; trend: near.car?.trend ?? 0; mark: 9 }
                    Hair { y: 26 }
                }
            }
            Item {
                id: foot
                readonly property var limits: hud.model.limitsFoot
                width: 342
                height: 27
                Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Limits" }
                Row {
                    x: 82
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Tight {
                        objectName: "pitWallLimits"
                        anchors.verticalCenter: parent.verticalCenter
                        text: (foot.limits.count ?? "").replace("/", " / ") || "--"
                        size: 14
                        weight: 700
                        tracking: 0.04
                        color: text === "--" ? Ui.Theme.dim : foot.limits.any ? Ui.Theme.caution : hud.chalk
                    }
                    Plaque { visible: (foot.limits.penalty ?? "") !== ""; icon: "penalty"; text: (foot.limits.penalty ?? "").replace("s", " s") }
                }
                Word { x: 256 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.session === "Qualifying" && !hud.racing ? "Left" : "Time" }
                Tight { x: 330 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.model.sessionLine.clock ?? ""; size: 15 }
            }
        }
    }

    // ---- Top centre: the delta, and a car beside ----
    Corner {
        id: middle

        sheet: hud
        part: "top-center"
        visible: !hud.lights
        width: hud.narrow ? 380 : 500
        height: 88

        Box {
            id: deltaBar

            readonly property real from: hud.narrow ? 78 : 92
            readonly property real to: width - (hud.narrow ? 116 : 128)
            readonly property bool known: !hud.model.delta.startsWith("-")

            objectName: "pitWallDelta"
            visible: hud.strips
            width: parent.width
            height: 46
            Word { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "Δ Best" }
            Rectangle {
                x: deltaBar.from
                y: 17
                width: deltaBar.to - x
                height: 12
                color: hud.titanium
                Rectangle { x: parent.width / 4; width: 1; height: 12; color: "#2effffff" }
                Rectangle { x: parent.width * 3 / 4; width: 1; height: 12; color: "#2effffff" }
                Rectangle {
                    readonly property real share: Math.min(1, Math.abs(hud.model.deltaSeconds))
                    visible: share > 0.002
                    x: hud.model.deltaSeconds <= 0 ? parent.width / 2 - width : parent.width / 2
                    width: parent.width / 2 * share
                    height: 12
                    color: hud.model.deltaSeconds <= 0 ? Ui.Theme.gain : Ui.Theme.loss
                }
                Rectangle { x: parent.width / 2 - 1; y: -5; width: 2; height: 22; color: hud.chalk }
            }
            Tight {
                x: parent.width - 14 - width
                anchors.verticalCenter: parent.verticalCenter
                text: hud.model.delta
                size: 26
                tracking: -0.02
                color: hud.model.predictedTrend === 0 ? hud.slate : hud.model.deltaSeconds <= 0 ? Ui.Theme.gain : Ui.Theme.loss
            }
        }
        Rectangle {
            id: spotter

            readonly property int onLeft: hud.model.beside.left ?? 0
            readonly property int onRight: hud.model.beside.right ?? 0
            readonly property bool close: Math.max(onLeft, onRight) >= 2
            readonly property color ink: close ? hud.voidInk : Ui.Theme.caution

            component Pointer: Shape {
                width: 9
                height: 12
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: spotter.ink
                    PathSvg { path: "M0 0 9 6 0 12Z" }
                }
            }

            objectName: "pitWallSpotter"
            visible: (hud.settings["hud.radar"] ?? true) && onLeft + onRight > 0
            x: (parent.width - width) / 2
            y: hud.strips ? 58 : 0
            width: spotterRow.width + 28
            height: 30
            color: close ? Ui.Theme.caution : hud.box
            border.width: 1
            border.color: Ui.Theme.caution
            Row {
                id: spotterRow
                anchors.centerIn: parent
                spacing: 10
                Pointer { visible: spotter.onLeft > 0; anchors.verticalCenter: parent.verticalCenter; rotation: 180 }
                Tight {
                    text: spotter.onLeft > 0 && spotter.onRight > 0 ? "Cars both sides" : spotter.onLeft > 0 ? "Car left" : "Car right"
                    size: 13
                    weight: 800
                    tracking: 0.16
                    font.capitalization: Font.AllUppercase
                    color: spotter.ink
                }
                Pointer { visible: spotter.onRight > 0; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }

    // ---- Top right: the weather ----
    Corner {
        sheet: hud
        part: "top-right"
        width: weather.width
        height: weather.height
        WeatherPlate { id: weather; sheet: hud }
    }

    // ---- Bottom left: the cars near on the road, over what the driver does ----
    Corner {
        id: wall

        sheet: hud
        part: "bottom-left"
        width: 430
        height: relative.height + 102

        Box { anchors.fill: parent }
        Column {
            id: relative

            readonly property var near: (hud.tables.moves, hud.racing && !hud.tiny ? hud.tables.near(hud.small ? 5 : 7) : [])

            x: 1
            y: 1

            Rectangle {
                visible: relative.near.length > 0
                width: 428
                height: 30
                color: Ui.Theme.carbon
                Heading { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Relative"; size: 15 }
                Rectangle { y: 29; width: 428; height: 1; color: hud.edgeLine }
            }
            Repeater {
                model: relative.near.length
                Rectangle {
                    id: row

                    required property int index
                    readonly property var at: relative.near[index] ?? ({})
                    readonly property var car: hud.tables.rows[at.row] ?? ({})
                    readonly property color ink: car.player ? hud.voidInk : hud.chalk

                    objectName: "pitWallRow"
                    width: 428
                    height: 28
                    color: car.player ? hud.volt : "transparent"
                    Tight { x: 0; width: 34; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: row.car.position ?? ""; size: 14; weight: 700; color: row.car.player ? hud.voidInk : hud.fog }
                    Rectangle { x: 34; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 15; color: row.car.player ? hud.voidInk : row.car.colour ?? "transparent" }
                    Row {
                        x: 44
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Ui.UiText { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 120); elide: Text.ElideRight; size: 15; weight: 600; color: row.ink; text: row.car.code ?? "" }
                        Plaque {
                            visible: (row.at.laps ?? "") !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.at.laps ?? ""
                            color: text.startsWith("+") ? Ui.Theme.info : hud.titanium
                            ink: text.startsWith("+") ? hud.voidInk : hud.fog
                        }
                        Plaque {
                            visible: (row.car.penalty ?? 0) > 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: "+" + (row.car.penalty ?? 0) + " s"
                            color: row.car.player ? hud.voidInk : hud.loss
                            ink: row.car.player ? hud.volt : hud.voidInk
                        }
                    }
                    Garage.CompoundGlyph { x: 260; anchors.verticalCenter: parent.verticalCenter; compound: row.car.compound ?? "" }
                    Tight { objectName: "pitWallGap"; x: 366 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.underWay ? row.at.gap ?? "" : ""; size: 15; weight: 700; color: row.ink }
                    GapMove { x: 418 - width; anchors.verticalCenter: parent.verticalCenter; change: hud.underWay ? row.car.change ?? "" : ""; trend: row.car.trend ?? 0; mark: 9 }
                    Hair { y: 27 }
                }
            }
        }
        Item {
            id: driver

            readonly property var pedals: hud.model.pedals
            readonly property var lit: (hud.model.rpm, hud.model.revLights(24))
            readonly property color shiftInk: hud.model.shift ? hud.cyan : hud.volt

            component Pedal: Item {
                id: pedal
                property string word
                property real asked
                property real through
                property bool cut: false
                property color ink
                width: 12
                height: 66
                Rectangle {
                    y: 3
                    width: 12
                    height: 50
                    color: hud.titanium
                    Rectangle { visible: pedal.cut && pedal.asked - pedal.through > 0.005; y: 50 - height; width: 12; height: 50 * pedal.asked; color: Ui.Theme.caution }
                    Rectangle { y: 50 - height; width: 12; height: 50 * pedal.through; color: pedal.ink }
                }
                Tight { x: (12 - width) / 2; y: 57; text: pedal.word; size: 9; weight: 800; color: pedal.cut ? Ui.Theme.caution : hud.slate }
            }

            x: 1
            y: relative.height + 1
            width: 428
            height: 100

            Row {
                x: 10
                y: 8
                spacing: 2
                Repeater {
                    model: 24
                    Rectangle {
                        required property int index
                        readonly property color now: driver.lit[index] ?? "transparent"
                        width: (408 - 46) / 24
                        height: 8
                        color: now.a > 0 ? now : hud.titanium
                    }
                }
            }
            Rectangle {
                x: 10
                y: 24
                width: 62
                height: 66
                color: driver.shiftInk
                Heading { objectName: "pitWallGear"; anchors.centerIn: parent; text: hud.model.gear; size: 56; color: hud.voidInk }
            }
            Row {
                x: 86
                y: 29
                spacing: 6
                Tight { id: speed; objectName: "pitWallSpeed"; text: hud.model.speed; size: 40; tracking: -0.03 }
                Word { anchors.bottom: speed.bottom; anchors.bottomMargin: 6; text: hud.model.speedUnit }
            }
            Row {
                x: 86
                y: 74
                spacing: 8
                Tight { text: hud.model.revs; size: 13; color: hud.fog }
                Word { y: 3; text: "rpm" }
            }
            FlapTag { visible: hud.model.flaps.label !== undefined; x: 286 - width; y: 72; flaps: hud.model.flaps; withIcon: true; pad: 4; idleEdge: Ui.Theme.line }
            Row {
                x: 300
                y: 24
                spacing: 5
                Pedal { word: "C"; asked: driver.pedals.clutch; through: driver.pedals.clutch; ink: Ui.Theme.azure }
                Pedal { objectName: "pitWallBrake"; word: "B"; asked: driver.pedals.brake; through: driver.pedals.brakeOut; cut: driver.pedals.abs; ink: Ui.Theme.brake }
                Pedal { word: "T"; asked: driver.pedals.throttle; through: driver.pedals.throttleOut; cut: driver.pedals.tc; ink: Ui.Theme.throttle }
            }
            Shape {
                x: 360
                y: 28
                width: 58
                height: 58
                rotation: driver.pedals.steer * 270
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: hud.fog
                    strokeWidth: 5
                    PathSvg { path: "M53 29A24 24 0 1 1 5 29A24 24 0 1 1 53 29M6 29H52M29 29V52" }
                }
                ShapePath {
                    strokeWidth: -1
                    fillColor: hud.volt
                    PathSvg { path: "M26 2H32V9H26Z" }
                }
            }
        }
    }

    // ---- Bottom right: the pages, over the fuel and the electronics ----
    Corner {
        id: detail

        sheet: hud
        part: "bottom-right"
        width: 452
        height: 302

        readonly property real broken: hud.tables.damage.overall ?? 0

        Box { anchors.fill: parent }
        Rectangle { x: 1; y: 1; width: 450; height: 32; color: Ui.Theme.carbon }
        Row {
            x: 1
            y: 1
            Repeater {
                model: ["first", "fuel", "tyres", "car", "damage"]
                Rectangle {
                    id: tab

                    required property string modelData
                    required property int index
                    readonly property bool on: hud.page === modelData
                    readonly property bool flagged: modelData === "damage" && detail.broken >= 0.01
                    readonly property color ink: flagged ? (detail.broken >= 0.4 ? Ui.Theme.loss : Ui.Theme.caution) : on || hover.hovered ? hud.chalk : hud.slate

                    objectName: "pitWallTab-" + modelData
                    width: detail.broken >= 0.01 ? (flagged ? 1.45 : 1) * 450 / 5.45 : 90
                    height: 32
                    color: on ? Ui.Theme.line : "transparent"
                    Rectangle { visible: tab.on; y: 30; width: parent.width; height: 2; color: hud.chalk }
                    Rectangle { visible: tab.index < 4; x: parent.width - 1; width: 1; height: 32; color: hud.edgeLine }
                    Rectangle { visible: !tab.on; y: 31; width: parent.width; height: 1; color: hud.edgeLine }
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Ui.Icon { visible: tab.flagged; anchors.verticalCenter: parent.verticalCenter; name: "damage"; size: 12; colour: tab.ink }
                        Tight {
                            text: (tab.modelData === "first" ? (hud.racing ? "Order" : "Laps") : tab.modelData) + (tab.flagged ? " " + Math.round(detail.broken * 100) + "%" : "")
                            size: 11
                            weight: 700
                            tracking: 0.08
                            font.capitalization: Font.AllUppercase
                            color: tab.ink
                        }
                    }
                    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: hud.page = tab.modelData }
                }
            }
        }
        Loader {
            objectName: "pitWallPage"
            x: 1
            y: 33
            width: 450
            height: 204
            sourceComponent: ({ first: hud.racing ? orderPage : lapsPage, fuel: fuelPage, tyres: tyresPage, car: carPage, damage: damagePage })[hud.page]
        }
        Rectangle { x: 1; y: 236; width: 450; height: 1; color: hud.hairline }

        component Stat: Row {
            id: stat
            property string word
            property string value
            property string unit
            property bool working: false
            property color ink: hud.chalk
            spacing: 6
            Word { visible: stat.word !== ""; anchors.bottom: statValue.bottom; anchors.bottomMargin: 2; text: stat.word }
            Rectangle {
                id: statValue
                width: statText.implicitWidth + (stat.working ? 8 : 0)
                height: 16
                color: stat.working ? Ui.Theme.caution : "transparent"
                Tight { id: statText; anchors.centerIn: parent; text: stat.value; size: 15; weight: 700; color: stat.working ? hud.voidInk : stat.ink }
            }
            Word { visible: stat.unit !== ""; anchors.bottom: statValue.bottom; anchors.bottomMargin: 2; text: stat.unit }
        }
        Item {
            readonly property var now: hud.tables.fuel
            x: 13
            y: 237
            width: 426
            height: 32
            Stat { objectName: "pitWallFuel"; anchors.verticalCenter: parent.verticalCenter; word: "Fuel"; value: hud.places(parent.now.fuel, 1); unit: "kg" }
            Row {
                anchors.centerIn: parent
                spacing: 6
                Stat { value: hud.places(parent.parent.now.laps, 1); unit: "laps" }
                Tight {
                    readonly property var margin: parent.parent.now.marginLaps
                    visible: margin !== undefined
                    text: margin === undefined ? "" : hud.signed(margin, 1)
                    size: 15
                    weight: 700
                    color: margin >= 0 ? Ui.Theme.gain : Ui.Theme.loss
                }
            }
            Row {
                readonly property bool pushes: Power.pushes(hud.power)
                objectName: "pitWallBattery"
                visible: hud.powered
                x: 426 - width
                height: 32
                spacing: 6
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: ersWord.implicitWidth + (parent.pushes ? 8 : 0)
                    height: 16
                    color: parent.pushes ? Ui.Theme.info : "transparent"
                    Word { id: ersWord; anchors.centerIn: parent; text: Power.overtakes(hud.power) ? "Overtake" : hud.power.boosts ? "Boost" : "ERS"; color: parent.parent.pushes ? hud.voidInk : Ui.Theme.info }
                }
                Tight { anchors.verticalCenter: parent.verticalCenter; text: Math.round(hud.power.charge ?? 0) + "%"; size: 15; weight: 700 }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 70
                    height: 6
                    color: hud.titanium
                    Rectangle { width: 0.7 * (hud.power.charge ?? 0); height: 6; color: Ui.Theme.info }
                }
            }
            Stat { visible: !hud.powered; x: 426 - width; anchors.verticalCenter: parent.verticalCenter; word: "Per lap"; value: hud.places(parent.now.perLap, 2); unit: "kg" }
            Rectangle { x: -12; y: 31; width: 450; height: 1; color: hud.hairline }
        }
        Repeater {
            id: electronics

            // As wide as they are, the room between them shared out
            readonly property real gap: {
                let room = 426;
                for (let i = 0; i < count; i++)
                    room -= itemAt(i)?.width ?? 0;
                return room / (count - 1);
            }

            model: hud.power.mode ? ["TC", "ABS", "Bias", "Map", "ERS mode"] : ["TC", "ABS", "Bias", "Map"]
            Stat {
                required property string modelData
                required property int index
                readonly property var now: hud.model.electronics[index] ?? ({})
                x: {
                    let at = 13 + electronics.gap * index;
                    for (let i = 0; i < index; i++)
                        at += electronics.itemAt(i)?.width ?? 0;
                    return at;
                }
                y: 277
                word: modelData
                value: index === 4 ? hud.power.mode ?? "" : now.value ?? ""
                ink: index === 4 ? Ui.Theme.info : hud.chalk
                working: now.working ?? false
            }
        }
    }

    /// A word and its reading, a page's row
    component Fact: Item {
        id: fact
        property string word
        property string value
        property string unit
        property color ink: hud.chalk
        property bool bright: false
        property string tag
        /// A word before the value
        property string mark
        property color markInk: hud.slate
        width: 450
        height: 29
        Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: fact.word; color: fact.bright ? hud.chalk : hud.slate }
        Row {
            x: fact.width - 12 - width
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Plaque { visible: fact.tag !== ""; anchors.verticalCenter: parent.verticalCenter; text: fact.tag; color: Ui.Theme.caution }
            Word { visible: fact.mark !== ""; y: 3; text: fact.mark; color: fact.markInk }
            Tight { text: fact.value; size: 14; color: fact.ink }
            Word { visible: fact.unit !== ""; y: 3; text: fact.unit }
        }
        Hair { y: 28 }
    }
    Component {
        id: fuelPage

        Column {
            id: fuelRows
            readonly property var now: hud.tables.fuel
            readonly property bool toFlag: now.toGo !== undefined
            Fact { word: "Fuel on board"; value: hud.places(fuelRows.now.fuel, 1); unit: "kg" }
            Fact { word: "Used per lap"; value: hud.places(fuelRows.now.perLap, 2); unit: "kg" }
            Fact { word: "Laps of fuel"; value: hud.places(fuelRows.now.laps, 1); unit: "laps" }
            Fact { visible: !(fuelRows.toFlag && hud.powered); word: "Used this run"; value: hud.places(fuelRows.now.used, 1); unit: "kg" }
            Fact { visible: fuelRows.toFlag; word: "Race laps to go"; value: hud.places(fuelRows.now.toGo, 1); unit: "laps" }
            Fact {
                readonly property var margin: fuelRows.now.marginLaps
                visible: fuelRows.toFlag
                word: "Margin at flag"
                value: margin === undefined ? "--" : hud.signed(margin, 1)
                unit: "laps"
                ink: margin === undefined ? hud.chalk : margin >= 0 ? Ui.Theme.gain : Ui.Theme.loss
            }
            Fact { visible: hud.powered; word: "Battery"; value: Math.round(hud.power.charge ?? 0); unit: "%" }
            Fact {
                readonly property real kw: hud.power.kw ?? 0
                visible: hud.powered
                word: "MGU-K"
                value: hud.signed(kw, 0)
                unit: "kW"
                mark: kw > 6 ? "Deploy" : kw < -6 ? "Harvest" : "Idle"
                markInk: kw > 6 ? Ui.Theme.info : kw < -6 ? Ui.Theme.gain : hud.slate
            }
        }
    }
    Component {
        id: tyresPage

        Item {
            Upright { x: 224 }
            Hair { y: 101 }
            Repeater {
                model: ["Front left", "Front right", "Rear left", "Rear right"]
                Item {
                    id: cell
                    required property string modelData
                    required property int index
                    readonly property var tyre: hud.tables.tyres[index] ?? ({ strips: [], outside: 0 })
                    readonly property string state: tyre.flat ? "puncture" : tyre.outside > 0 ? "hot" : tyre.outside < 0 ? "cold" : ""
                    readonly property var letters: index % 2 === 0 ? ["O", "M", "I"] : ["I", "M", "O"]
                    objectName: "pitWallTyre"
                    x: (index % 2) * 225 + 12
                    y: Math.floor(index / 2) * 102
                    width: 201
                    height: 101
                    Word { y: 12; text: cell.modelData + (cell.state === "" ? "" : " · " + cell.state); color: cell.state === "" ? hud.slate : cell.state === "cold" ? Ui.Theme.cold : Ui.Theme.loss }
                    Tight { x: 201 - width; y: 9; text: (cell.tyre.life ?? 0) + "%"; size: 13; weight: 700 }
                    Repeater {
                        model: 3
                        Rectangle {
                            id: strip
                            required property int index
                            readonly property var now: cell.tyre.strips[index] ?? ({})
                            x: index * 67.67
                            y: 35
                            width: 65.67
                            height: 30
                            color: [Ui.Theme.cold, Ui.Theme.ideal, Ui.Theme.caution, Ui.Theme.hot][now.level ?? 1]
                            Tight { x: 4; y: 3; text: cell.letters[strip.index]; size: 9; weight: 700; color: hud.voidInk; opacity: 0.7 }
                            Tight { anchors.centerIn: parent; text: strip.now.temp ?? ""; size: 15; weight: 800; color: hud.voidInk }
                        }
                    }
                    Row {
                        y: 78
                        spacing: 4
                        Tight { text: cell.tyre.pressure ?? ""; size: 14 }
                        Word { y: 3; text: hud.model.pressureUnit; tracking: 0.04 }
                        Tight { y: 1; leftPadding: 4; text: cell.tyre.offset ?? ""; size: 12; color: cell.tyre.offsetGood ? Ui.Theme.gain : Ui.Theme.caution }
                    }
                    Row {
                        x: 201 - width
                        y: 78
                        spacing: 6
                        Word { y: 3; text: "Brk"; tracking: 0.04 }
                        Tight { text: cell.tyre.brake ?? ""; size: 14 }
                    }
                }
            }
        }
    }
    Component {
        id: orderPage

        Item {
            id: orderSheet
            readonly property bool toLeader: hud.settings["hud.towerGaps"] === "leader"
            readonly property var shown: hud.tables.rows.length > 0 ? hud.tables.leaders(7) : []
            Rectangle {
                width: 450
                height: 21
                color: Ui.Theme.alpha(Ui.Theme.carbon, 0.6)
                Word { x: (32 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: "Pos" }
                Word { x: 42; anchors.verticalCenter: parent.verticalCenter; text: "Driver" }
                Word { x: 350 - width; anchors.verticalCenter: parent.verticalCenter; text: orderSheet.toLeader ? "Gap" : "Int" }
                Word { x: 438 - width; anchors.verticalCenter: parent.verticalCenter; text: "Best lap" }
            }
            Repeater {
                model: orderSheet.shown.length
                Rectangle {
                    id: line
                    required property int index
                    readonly property var car: hud.tables.rows[orderSheet.shown[index]] ?? ({})
                    readonly property color ink: car.player ? hud.voidInk : car.out ? Ui.Theme.dim : hud.chalk
                    readonly property string gap: orderSheet.toLeader ? car.toLeader ?? "" : car.interval ?? ""
                    objectName: "pitWallOrder"
                    y: 21 + index * 26
                    width: 450
                    height: 26
                    color: car.player ? hud.volt : "transparent"
                    Hair {}
                    Tight { width: 32; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: line.car.position ?? ""; size: 13; weight: 700; color: line.car.player || line.car.out ? line.ink : hud.fog }
                    Rectangle { x: 32; anchors.verticalCenter: parent.verticalCenter; width: 4; height: 14; color: line.car.player ? hud.voidInk : line.car.colour ?? "transparent" }
                    Row {
                        x: 42
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Ui.UiText { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, 150); elide: Text.ElideRight; size: 14; weight: 600; color: line.ink; text: line.car.code ?? "" }
                        Plaque { visible: (line.car.penalty ?? 0) > 0; anchors.verticalCenter: parent.verticalCenter; text: "+" + (line.car.penalty ?? 0) + " s"; color: line.car.player ? hud.voidInk : hud.loss; ink: line.car.player ? hud.volt : hud.voidInk }
                    }
                    Garage.CompoundGlyph { x: 259; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; compound: line.car.compound ?? "" }
                    Ui.Icon { visible: line.car.finished === true && !line.car.out; x: 336; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: line.ink }
                    Word { visible: line.car.out === true || line.index === 0 && !line.car.finished; x: 350 - width; anchors.verticalCenter: parent.verticalCenter; text: line.car.out ? "Out" : "Leader"; color: line.car.player ? hud.voidInk : hud.slate }
                    Tight { visible: !line.car.out && !line.car.finished && line.index > 0; x: 350 - width; anchors.verticalCenter: parent.verticalCenter; text: hud.lights || line.gap === "" ? "--" : "+" + line.gap; size: 13; color: line.ink }
                    Row {
                        x: 438 - width
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Ui.Icon { visible: line.car.fastest === true; anchors.verticalCenter: parent.verticalCenter; name: "time"; size: 12; colour: line.car.player ? hud.voidInk : Ui.Theme.best }
                        Tight { text: (line.car.best ?? "").startsWith("-") ? "--" : line.car.best ?? ""; size: 13; color: line.car.fastest && !line.car.player ? Ui.Theme.best : line.ink }
                    }
                }
            }
        }
    }
    Component {
        id: lapsPage

        Item {
            Rectangle {
                width: 450
                height: 21
                color: Ui.Theme.alpha(Ui.Theme.carbon, 0.6)
                Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Lap" }
                Word { x: 204 - width; anchors.verticalCenter: parent.verticalCenter; text: "Time" }
                Repeater {
                    model: 3
                    Word { required property int index; x: 282 + index * 78 - width; anchors.verticalCenter: parent.verticalCenter; text: "S" + (index + 1) }
                }
            }
            Ui.UiText { visible: hud.tables.laps.length === 0; x: 12; y: 33; size: 13; lineHeightFactor: 1; color: hud.fog; text: "No timed laps yet" }
            Repeater {
                model: hud.tables.laps.slice(0, 7)
                Item {
                    id: lap
                    required property var modelData
                    required property int index
                    objectName: "pitWallDriven"
                    y: 21 + index * 26
                    width: 450
                    height: 26
                    Hair {}
                    Tight { x: 12; anchors.verticalCenter: parent.verticalCenter; text: lap.modelData.lap; size: 13; weight: 700; color: hud.fog }
                    Row {
                        x: 204 - width
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Ui.Icon { visible: !lap.modelData.valid || lap.modelData.best; anchors.verticalCenter: parent.verticalCenter; name: lap.modelData.valid ? "time" : "trackLimits"; size: 12; colour: lapTime.color }
                        Tight { id: lapTime; text: lap.modelData.time; size: 13; color: !lap.modelData.valid ? Ui.Theme.loss : lap.modelData.best ? Ui.Theme.best : hud.chalk }
                    }
                    Repeater {
                        model: lap.modelData.sectors
                        Tight { required property var modelData; required property int index; x: 282 + index * 78 - width; anchors.verticalCenter: parent.verticalCenter; text: modelData; size: 13; color: hud.fog }
                    }
                }
            }
        }
    }
    Component {
        id: carPage

        Item {
            id: carSheet
            readonly property var now: hud.tables.car
            readonly property bool tc: hud.model.electronics[0].working
            readonly property bool abs: hud.model.electronics[1].working
            Column {
                Fact { width: 224; word: "TC"; value: carSheet.now.tc ?? ""; bright: carSheet.tc; tag: carSheet.tc ? "Active" : "" }
                Fact { width: 224; word: "TC cut"; value: carSheet.now.tcCut ?? "" }
                Fact { width: 224; visible: value !== ""; word: "TC slip angle"; value: carSheet.now.tcSlip ?? "" }
                Fact { width: 224; word: "ABS"; value: carSheet.now.abs ?? ""; bright: carSheet.abs; tag: carSheet.abs ? "Active" : "" }
                Fact { width: 224; word: "Brake bias"; value: carSheet.now.bias ?? ""; unit: "% front" }
                Fact { width: 224; word: "Migration"; value: carSheet.now.migration ?? ""; unit: "%" }
                Fact { width: 224; word: "Engine map"; value: carSheet.now.map ?? "" }
            }
            Upright { x: 224 }
            Column {
                x: 225
                Fact { visible: (hud.power.mode ?? "") !== ""; width: 225; word: "ERS mode"; value: (hud.power.mode ?? "").toUpperCase(); ink: Ui.Theme.info }
                Fact { visible: hud.power.most !== undefined; width: 225; word: "Motor"; value: hud.power.most ?? ""; unit: "kW" }
                Fact { visible: hud.power.regen !== undefined; width: 225; word: "Regen"; value: hud.power.regen ?? ""; unit: "kW" }
                Fact { visible: hud.model.flaps.label !== undefined; width: 225; word: "Aero"; value: hud.model.flaps.label ?? ""; ink: hud.model.flaps.open ? Ui.Theme.info : hud.chalk }
                Fact { width: 225; word: "Downforce"; value: carSheet.now.downforce ?? ""; unit: "kgf" }
                Fact { width: 225; word: "Aero balance"; value: carSheet.now.balance ?? ""; unit: "% front" }
                Fact { width: 225; word: "Top speed"; value: carSheet.now.top ?? ""; unit: carSheet.now.topUnit ?? "" }
            }
        }
    }
    Component {
        id: damagePage

        Item {
            id: damageSheet
            readonly property var now: hud.tables.damage
            readonly property var corners: ["FL", "FR", "RL", "RR"]
            readonly property var flats: corners.filter((c, i) => (now.flats ?? [])[i])

            component Broken: Item {
                id: broken
                property string word
                property real level: 0
                readonly property color ink: level >= 0.4 ? Ui.Theme.loss : level >= 0.1 ? Ui.Theme.caution : hud.chalk
                width: 224
                height: 29
                Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: broken.word }
                Rectangle {
                    x: broken.width - 104
                    anchors.verticalCenter: parent.verticalCenter
                    width: 52
                    height: 6
                    color: hud.titanium
                    Rectangle { width: 52 * Math.min(1, broken.level); height: 6; color: broken.level >= 0.1 ? broken.ink : hud.slate }
                }
                Tight { x: broken.width - 12 - width; anchors.verticalCenter: parent.verticalCenter; text: Math.round(Math.min(1, broken.level) * 100) + "%"; size: 14; color: broken.ink }
                Hair { y: 28 }
            }

            Column {
                Broken { word: "Overall"; level: damageSheet.now.overall ?? 0 }
                Broken { word: "Front"; level: damageSheet.now.front ?? 0 }
                Broken { word: "Rear"; level: damageSheet.now.rear ?? 0 }
                Broken { word: "Left side"; level: damageSheet.now.left ?? 0 }
                Broken { word: "Right side"; level: damageSheet.now.right ?? 0 }
                Item {
                    width: 224
                    height: 29
                    Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Status" }
                    Word { x: 212 - width; anchors.verticalCenter: parent.verticalCenter; text: damageSheet.now.out ? "Out" : "Running"; color: damageSheet.now.out ? Ui.Theme.loss : hud.chalk }
                }
            }
            Upright { x: 224 }
            Column {
                x: 225
                Repeater {
                    model: 4
                    Broken { required property int index; width: 225; word: "Suspension " + damageSheet.corners[index]; level: (damageSheet.now.corners ?? [])[index] ?? 0 }
                }
                Item {
                    width: 225
                    height: 29
                    Word { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Tyres" }
                    Word { x: 213 - width; anchors.verticalCenter: parent.verticalCenter; text: damageSheet.flats.length > 0 ? damageSheet.flats.join(" ") + " flat" : "OK"; color: damageSheet.flats.length > 0 ? Ui.Theme.loss : hud.chalk }
                }
            }
        }
    }
}
