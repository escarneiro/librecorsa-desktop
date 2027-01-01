import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import ".."
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui
import "power.js" as Power

// The race as a GT3 simulator lays it out, on hard plates (the web's GtSimHud.tsx with its GtSim parts). Top left the lap's
// timing over the cars near on the road, or in the order; top centre the session over one line for all that race control says;
// a radar in the middle while a car is close; bottom left the menu, the pit lane and the damage; bottom right the tyres beside
// the instruments. Each part has its switch (`hud.gtSim`), and all are drawn only as big as leaves them room.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property color powerInk: Ui.Theme[Power.tone(power.charge ?? 0)]
    readonly property real batteryH: powered ? 26 : 0
    /// The car's class, in words and as a badge's colour
    property string className
    property string classColour: "amber"

    readonly property QtObject tables: model.tables
    readonly property QtObject games: model.games
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool forced: model.force.amount !== undefined
    readonly property bool wheels: on("tyres")
    readonly property bool cluster: on("cluster")
    readonly property bool banner: on("banner")
    readonly property bool pitShown: on("pit") && banner && games.pit.limit !== undefined && !(racing && race.phase === "finished")
    readonly property bool hurt: on("damage") && model.damage.overall !== undefined
    readonly property real radarScale: ({ small: 0.8, medium: 1, large: 1.3 })[settings["hud.gtSim.radarSize"]] ?? 1

    readonly property color plate88: "#e008090d"
    readonly property color classInk: Ui.Theme.badgeLook(classColour, "solid").fill

    function on(part) {
        return settings["hud.gtSim.show." + part] ?? true;
    }
    function band(name) {
        return ({ cold: Ui.Theme.cold, right: Ui.Theme.ideal, warm: Ui.Theme.caution, hot: Ui.Theme.hot })[name] ?? titanium;
    }

    // The window in steps of 16 px, so that dragging its edge changes the size a few times only. The settings and the time are
    // read so that a change of what is shown counts
    readonly property real stepW: Math.round(frameW / 16) * 16
    readonly property real stepH: Math.round(height / 16) * 16
    fit: (settings, games.time, games.fitOf(size, stepW, stepH, forced))
    cornerEdge: edge
    leftTaken: (pitShown ? pitPanel.height : 0) + (hurt ? damagePlate.height : 0) + (pitShown && hurt ? 8 : 0)
    rightTaken: row.visible ? row.height : 0
    menuOver: "left"
    extraX: edge
    extraY: edge + (left_.visible ? (left_.height + 10) * fit : 0)
    extraWidth: 340
    topEnd: middle.visible ? middle.y + (middle.height + 8) * fit : 0
    ownRadar: true
    ownDamage: true
    ownSplits: true
    ownCalls: banner
    ownPit: banner

    component Word: TightLabel {}
    component Lean: Slanted { width: 1; fill: "#1fffffff" }
    /// A word on a block of colour
    component Tag: Rectangle {
        id: tag

        property string text
        property string icon
        property color ink: hud.voidInk

        width: tagRow.width + 12
        height: 15
        color: hud.titanium

        Row {
            id: tagRow
            anchors.centerIn: parent
            spacing: 4
            Ui.Icon { visible: tag.icon !== ""; anchors.verticalCenter: parent.verticalCenter; name: tag.icon; size: 12; colour: tag.ink }
            Tight { anchors.verticalCenter: parent.verticalCenter; text: tag.text; size: 9; weight: 800; tracking: 0.1; font.capitalization: Font.AllUppercase; color: tag.ink }
        }
    }

    // ---- Top left: the timing over the cars about ----
    Corner {
        id: left_

        sheet: hud
        part: "top-left"
        visible: hud.on("timing") || (hud.racing && hud.on("relative"))
        width: 340
        height: leftRows.height

        Column {
            id: leftRows

            width: 340
            spacing: 10

            Rectangle {
                id: timing

                readonly property bool out: hud.model.lapWord.startsWith("Out")
                readonly property bool wrong: hud.model.lapInvalid
                readonly property bool known: !out && !hud.model.delta.startsWith("--")
                readonly property bool faster: hud.model.deltaSeconds <= 0
                readonly property bool bestKnown: !hud.model.best.startsWith("-")
                readonly property bool bestIsAll: bestKnown && (!hud.racing || hud.tables.rows.some(r => r.player && r.fastest))

                objectName: "accTiming"
                visible: hud.on("timing")
                width: 340
                height: 38 + 54 + 47
                color: hud.plate88

                Rectangle { width: 340; height: 38; color: hud.deep }
                Tile {
                    id: placeTile
                    visible: hud.racing
                    width: visible ? placeRow.width + 28 : 0
                    height: 38
                    lean: 0
                    leanRight: 6
                    fill: hud.chalk
                    Row {
                        id: placeRow
                        x: 12
                        height: 38
                        spacing: 4
                        Heading { objectName: "accPlace"; anchors.verticalCenter: parent.verticalCenter; text: "P" + (hud.racing ? hud.race.position : ""); size: 24; color: hud.voidInk }
                        Tight { anchors.verticalCenter: parent.verticalCenter; text: "/" + (hud.racing ? hud.race.field : ""); size: 13; weight: 700; color: "#9908090d" }
                    }
                }
                Word { x: placeTile.width + 12; y: 14; text: hud.games.timeLeft !== "" ? "Time left" : hud.games.lapsLeft >= 0 ? "Laps left" : "Laps" }
                Tight { x: 328 - width; y: 10; text: hud.games.timeLeft !== "" ? hud.games.timeLeft : hud.games.lapsLeft >= 0 ? hud.games.lapsLeft : hud.games.laps; size: 17 }

                Tight { objectName: "accClock"; x: 12; y: 48; text: hud.model.lapClock; size: 34; tracking: -0.02; color: timing.wrong ? hud.loss : hud.chalk }
                Tag {
                    id: lapTag
                    visible: timing.wrong || timing.out
                    x: 328 - width
                    y: 41
                    text: timing.wrong ? "Invalid" : "Out lap"
                    icon: timing.wrong ? "trackLimits" : ""
                    color: timing.wrong ? hud.loss : hud.titanium
                    ink: timing.wrong ? hud.chalk : hud.fog
                }
                Rectangle {
                    objectName: "accDelta"
                    x: 328 - width
                    y: lapTag.visible ? 60 : 53
                    width: Math.max(84, gap.width + 16)
                    height: 25
                    color: !timing.known ? hud.titanium : timing.faster ? Ui.Theme.gain : hud.loss
                    Tight { id: gap; anchors.centerIn: parent; text: timing.known ? hud.model.delta : "--.---"; size: 17; color: !timing.known ? hud.slate : timing.faster ? hud.voidInk : hud.chalk }
                }

                Rectangle { y: 92; width: 340; height: 1; color: "#12ffffff" }
                component Lap: Item {
                    id: lap
                    property int nth
                    property string word
                    property string value
                    property color ink
                    x: nth * 340 / 3
                    y: 93
                    width: 340 / 3
                    height: 46
                    Lean { visible: lap.nth > 0; y: 8; height: 30 }
                    Word { x: 12; y: 8; text: lap.word }
                    Tight { x: 12; y: 24; text: lap.value; size: 15; color: lap.ink }
                }
                Lap { nth: 0; word: "Best"; value: hud.model.best; ink: !timing.bestKnown ? hud.slate : timing.bestIsAll ? Ui.Theme.best : Ui.Theme.gain }
                Lap { nth: 1; word: "Last"; value: hud.model.last; ink: hud.model.last.startsWith("-") ? hud.slate : hud.model.lastInvalid ? hud.loss : hud.chalk }
                Lap { nth: 2; word: "Pred"; value: hud.model.predicted; ink: !timing.known || hud.model.predicted.startsWith("-") ? hud.slate : timing.wrong ? Ui.Theme.dim : timing.faster ? Ui.Theme.gain : hud.loss }
            }

            Rectangle {
                id: list

                readonly property bool road: (hud.settings["hud.gtSim.list"] ?? "relative") === "relative"

                objectName: "accList"
                visible: hud.racing && hud.on("relative")
                width: 340
                height: 24 + 7 * 25 + 26
                color: hud.plate88

                Rectangle { width: 340; height: 24; color: hud.deep }
                Word { x: 12; y: 7; text: list.road ? "Relative" : "Standings"; color: hud.fog }
                Tag { x: 328 - width; y: 4.5; text: hud.className; color: hud.classInk }
                Repeater {
                    model: hud.games.list.length

                    Rectangle {
                        id: line

                        required property int index
                        readonly property var car: hud.games.list[index] ?? ({ used: false })
                        readonly property bool mine: car.player === true
                        readonly property int laps: car.laps ?? 0

                        objectName: "accRow"
                        y: 24 + index * 25
                        width: 340
                        height: 25
                        color: mine ? "#1affffff" : "transparent"

                        Rectangle { width: 340; height: 1; color: "#0dffffff" }
                        Item {
                            visible: line.car.used === true
                            anchors.fill: parent

                            Rectangle { visible: line.mine; width: 3; height: 25; color: hud.volt }
                            Rectangle {
                                x: 5
                                y: 3
                                width: 26
                                height: 19
                                color: hud.classInk
                                Tight { anchors.centerIn: parent; text: line.car.position ?? ""; size: 12; weight: 800; color: hud.voidInk }
                            }
                            Rectangle {
                                x: 39
                                y: 3
                                width: 42
                                height: 19
                                color: hud.titanium
                                Rectangle { width: 3; height: 19; color: line.car.colour ?? "transparent" }
                                Tight { x: 3 + (39 - width) / 2; anchors.verticalCenter: parent.verticalCenter; text: line.car.code ?? ""; size: 11; weight: 700; tracking: 0.04; color: line.laps > 0 ? Ui.Theme.caution : line.laps < 0 ? Ui.Theme.info : hud.chalk }
                            }
                            Row {
                                x: 276 - width
                                height: 25
                                spacing: 8
                                Tag { visible: line.car.inPits === true; anchors.verticalCenter: parent.verticalCenter; text: "Pit"; color: hud.chalk }
                                Tag {
                                    visible: line.laps !== 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: (line.laps > 0 ? "+" : "\u2212") + Math.abs(line.laps) + "L"
                                    color: "transparent"
                                    ink: line.laps > 0 ? Ui.Theme.caution : Ui.Theme.info
                                    border.width: 1
                                    border.color: Ui.Theme.alpha(ink, 0.7)
                                }
                            }
                            Tight { visible: !line.mine; x: 330 - width; anchors.verticalCenter: parent.verticalCenter; text: line.car.gap ?? ""; size: 13; color: line.car.tone > 0 ? Ui.Theme.gain : line.car.tone < 0 ? hud.loss : hud.chalk }
                        }
                    }
                }
                Rectangle {
                    y: 199
                    width: 340
                    height: 26
                    color: hud.deep
                    Rectangle { width: 340; height: 1; color: "#12ffffff" }
                    component Foot: Row {
                        id: foot
                        property string word
                        property string value
                        property color ink: hud.chalk
                        height: 26
                        spacing: 6
                        Word { anchors.verticalCenter: parent.verticalCenter; text: foot.word }
                        Tight { anchors.verticalCenter: parent.verticalCenter; text: foot.value; size: 12; color: foot.ink }
                    }
                    Foot { id: lastFoot; x: 12; word: "Last"; value: hud.model.last; ink: hud.model.lastInvalid ? hud.loss : hud.chalk }
                    Foot { x: lastFoot.x + lastFoot.width + 12; word: "Laps"; value: hud.games.laps }
                    Foot { x: 328 - width; word: "Time"; value: hud.games.time }
                }
            }
        }
    }

    // ---- Top centre: the session, and race control's line ----
    Item {
        id: middle

        objectName: "accMiddle"
        visible: !hud.lights && (hud.on("session") || hud.banner)
        x: (hud.width - width) / 2
        y: Math.max(hud.edge, hud.mirrorEnd)
        width: 460
        // The line's place stays clear while it has nothing to say
        height: (hud.on("session") ? 30 : 0) + (hud.on("session") && hud.banner ? 8 : 0) + (hud.banner ? 34 : 0)
        transform: [
            Scale { origin.x: middle.width / 2; xScale: hud.fit; yScale: hud.fit },
            PartMove { editor: hud.editor; target: middle; part: "top-center" }
        ]

        Rectangle {
            id: session

            readonly property real hour: ((hud.day.hour % 24) + 24) % 24
            readonly property bool timed: !hud.racing && hud.model.qualifying.left !== undefined

            objectName: "accSession"
            visible: hud.on("session")
            anchors.horizontalCenter: parent.horizontalCenter
            width: cells.width
            height: 30
            color: hud.plate88

            component Cell: Item {
                default property alias parts: inner.data
                property bool first: false
                width: inner.width + 28
                height: 30
                Lean { visible: !parent.first; y: 8; height: 14 }
                Row { id: inner; x: 14; height: 30; spacing: 8 }
            }
            component Figure: Tight { anchors.verticalCenter: parent.verticalCenter; size: 15 }
            component Sign: Ui.Icon { anchors.verticalCenter: parent.verticalCenter; size: 14; colour: hud.slate }
            Row {
                id: cells

                Cell {
                    first: true
                    Rectangle { parent: cells.children[0]; z: -1; anchors.fill: parent; color: hud.deep }
                    Word { anchors.verticalCenter: parent.verticalCenter; text: hud.racing ? "Race" : hud.model.session; color: hud.fog }
                }
                Cell {
                    Sign { visible: session.timed; name: "time" }
                    Figure {
                        objectName: "accLap"
                        text: session.timed ? hud.games.time : hud.games.timeLeft !== "" ? hud.games.timeLeft
                              : "Lap " + hud.games.lap + (hud.games.lapsLeft >= 0 ? "/" + (hud.games.lap + hud.games.lapsLeft - 1) : "")
                        color: session.timed && hud.games.timeShort ? Ui.Theme.caution : hud.chalk
                    }
                    Word { visible: session.timed; anchors.verticalCenter: parent.verticalCenter; text: "Left" }
                }
                Cell {
                    visible: !hud.racing && !session.timed
                    Sign { name: "time" }
                    Figure { text: hud.games.time }
                }
                Cell {
                    Sign { name: session.hour < 5.5 || session.hour >= 20.5 ? "night" : session.hour < 7.5 ? "dawn" : session.hour < 17 ? "day" : session.hour < 19 ? "goldenHour" : "dusk" }
                    Figure { text: hud.clock(session.hour) }
                }
            }
        }
        Rectangle {
            id: call

            readonly property var now: hud.games.banner
            readonly property bool said: now.tag !== undefined
            readonly property color fill: ({ info: Ui.Theme.info, caution: Ui.Theme.caution, loss: hud.loss, gain: Ui.Theme.gain })[now.tone] ?? hud.titanium
            readonly property color ink: now.tone === "loss" || now.tone === "neutral" ? hud.chalk : hud.voidInk
            // In a narrow window it keeps to the room beside the timing
            readonly property real side: hud.edge + (340 + 16) * hud.fit

            objectName: "accBanner"
            visible: hud.banner && said
            anchors.horizontalCenter: parent.horizontalCenter
            y: session.visible ? 38 : 0
            width: Math.max(240, Math.min(460, Math.floor((hud.width - 2 * side) / hud.fit)))
            height: 34
            color: hud.plate88
            clip: true

            Tile {
                id: callTag
                width: callRow.width + 26
                height: 34
                lean: 0
                leanRight: 6
                fill: call.fill
                Row {
                    id: callRow
                    x: 10
                    height: 34
                    spacing: 6
                    Race.Flag { visible: (call.now.flag ?? "") !== ""; anchors.verticalCenter: parent.verticalCenter; kind: call.now.flag || "green"; size: 14; pole: call.ink }
                    Ui.Icon { visible: (call.now.icon ?? "") !== "" && (call.now.flag ?? "") === ""; anchors.verticalCenter: parent.verticalCenter; name: call.now.icon ?? ""; size: 14; colour: call.ink }
                    Tight { anchors.verticalCenter: parent.verticalCenter; text: call.now.tag ?? ""; size: 11; weight: 800; tracking: 0.08; font.capitalization: Font.AllUppercase; color: call.ink }
                }
            }
            Column {
                x: callTag.width + 12
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, call.width - x - 12 - (callRight.width > 0 ? callRight.width + 12 : 0) - more.width)
                spacing: 3
                Ui.UiText { objectName: "accCall"; width: parent.width; elide: Text.ElideRight; role: "title"; size: 14; lineHeightFactor: 1; text: call.now.text ?? "" }
                Tight { visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: call.now.detail ?? ""; size: 9; weight: 700; tracking: 0.1; font.capitalization: Font.AllUppercase; color: hud.slate }
            }
            Row {
                id: callRight
                x: call.width - more.width - 12 - width
                height: 34
                spacing: 4
                Tight {
                    visible: text !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: call.now.number ?? ""
                    size: 13
                    color: ({ "1": Ui.Theme.gain, "-1": hud.loss, "0": Ui.Theme.caution })[call.now.numberTone] ?? hud.fog
                }
                Tight { visible: text !== ""; anchors.verticalCenter: parent.verticalCenter; text: call.now.points ?? ""; size: 13; color: Ui.Theme.caution }
                Repeater {
                    model: call.now.of ?? 0
                    Rectangle {
                        required property int index
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 8
                        color: index < call.now.filled ? Ui.Theme.caution : "transparent"
                        border.width: index < call.now.filled ? 0 : 1.5
                        border.color: Ui.Theme.keyline
                    }
                }
            }
            Rectangle {
                id: more
                visible: (call.now.waiting ?? 0) > 0
                x: call.width - width
                width: visible ? moreText.width + 16 : 0
                height: 34
                color: hud.titanium
                Tight { id: moreText; anchors.centerIn: parent; text: "+" + (call.now.waiting ?? 0); size: 11; color: hud.fog }
            }
            Rectangle {
                visible: (call.now.bar ?? -1) >= 0
                y: 31
                width: call.width
                height: 3
                color: hud.titanium
                Rectangle { width: parent.width * Math.max(0, call.now.bar ?? 0); height: 3; color: Ui.Theme.caution }
            }
            Rectangle { visible: call.now.tone === "loss"; anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Ui.Theme.alpha(hud.loss, 0.7) }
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

    // ---- The middle: the radar, while a car is close ----
    Item {
        id: radar

        readonly property real lifted: row.visible ? hud.games.radarLift(hud.stepW, hud.fit, hud.fit * hud.radarScale) : -1
        readonly property real centre: lifted >= 0 ? Math.min(hud.height / 2, hud.height - hud.edge - lifted) : hud.height / 2

        objectName: "accRadar"
        opacity: hud.on("radar") && (hud.settings["hud.radar"] ?? true) && !hud.lights ? hud.model.closeRadarOpacity : 0
        visible: opacity > 0
        width: Math.round(170 * hud.radarScale)
        height: Math.round(width * 11 / 8)
        x: (hud.width - width) / 2
        y: centre - height / 2
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
        RadarItem {
            anchors.fill: parent
            zones: true
            detail: hud.fit * Screen.devicePixelRatio
            model: hud.model
        }
    }

    // ---- Bottom left: the pit lane and the damage, under the menu ----
    Item {
        id: leftFoot

        objectName: "accLeft"
        x: hud.edge
        y: hud.height - hud.edge - height
        width: 380
        height: hud.leftTaken
        transform: [
            Scale { origin.y: leftFoot.height; xScale: hud.fit; yScale: hud.fit },
            PartMove { editor: hud.editor; target: leftFoot; part: "bottom-left"; originY: hud.height - hud.edge }
        ]

        PitPanel { id: pitPanel; objectName: "accPit"; visible: hud.pitShown; sheet: hud; pit: hud.games.pit }
        DamagePanel { id: damagePlate; objectName: "accDamage"; visible: hud.hurt; y: leftFoot.height - height; width: implicitWidth; damage: hud.model.damage }
    }

    // ---- Bottom right: the tyres beside the instruments ----
    Corner {
        id: row

        sheet: hud
        part: "bottom-right"
        visible: hud.wheels || hud.cluster
        width: (hud.wheels ? 268 : 0) + (hud.cluster ? 432 : 0) + (hud.wheels && hud.cluster ? 8 : 0)
        height: Math.max(hud.wheels ? tyres.height : 0, hud.cluster ? instruments.height : 0)

        Rectangle {
            id: tyres

            readonly property string compound: hud.model.tyreSet.compound ?? ""
            readonly property bool wet: compound === "wet" || compound === "intermediate"

            objectName: "accTyres"
            visible: hud.wheels
            y: parent.height - height
            width: 268
            height: 25 + 12 + 2 * 68 + 12 + 10 + 18
            color: hud.plate88

            Rectangle { width: 268; height: 25; color: hud.deep }
            Garage.CompoundGlyph { x: 12; y: 5; width: 15; height: 15; compound: tyres.compound }
            Word { x: 35; y: 7.5; text: hud.model.tyreSet.word ?? ""; color: hud.chalk }
            Tag { x: 256 - width; y: 5; text: tyres.wet ? "Wet" : "Dry"; icon: tyres.wet ? "weatherRain" : ""; color: tyres.wet ? Ui.Theme.info : hud.titanium; ink: tyres.wet ? hud.voidInk : hud.fog }
            Rectangle { x: 132.5; y: 45; width: 3; height: 114; color: "#12ffffff" }
            Repeater {
                model: 4

                Item {
                    id: tyre

                    required property int index
                    readonly property var now: hud.games.bands[index] ?? ({ bands: [], wear: [], tread: [] })
                    readonly property var figures: hud.tables.tyres[index] ?? ({})
                    readonly property bool onLeft: index % 2 === 0
                    readonly property bool flat: figures.flat === true

                    x: onLeft ? 14 : 146
                    y: 37 + (index < 2 ? 0 : 80)
                    width: 108
                    height: 68

                    Item {
                        id: strips
                        x: tyre.onLeft ? 0 : 108 - 49
                        width: 49
                        height: 48
                        Repeater {
                            model: 3
                            Item {
                                id: strip
                                required property int index
                                x: index * 17
                                Rectangle { width: 15; height: 40; color: tyre.flat ? hud.loss : hud.band(tyre.now.bands[strip.index]) }
                                Rectangle {
                                    y: 45
                                    width: 15
                                    height: 3
                                    color: hud.titanium
                                    Rectangle { width: 15 * Math.max(0, Math.min(1, (tyre.now.tread[strip.index] ?? 100) / 100)); height: 3; color: hud.band(tyre.now.wear[strip.index]) }
                                }
                            }
                        }
                        Ui.Icon { visible: tyre.flat; x: 16.5; y: 12; name: "puncture"; size: 16; colour: hud.chalk }
                    }
                    Rectangle {
                        x: tyre.onLeft ? 54 : 48
                        width: 6
                        height: 40
                        color: hud.titanium
                        Rectangle { y: 40 - height; width: 6; height: 40 * (tyre.now.brakeShare ?? 0.06); color: hud.band(tyre.now.brake) }
                    }
                    Row {
                        x: tyre.onLeft ? 0 : 108 - width
                        y: 53
                        height: 15
                        spacing: 8
                        layoutDirection: tyre.onLeft ? Qt.LeftToRight : Qt.RightToLeft
                        Tight { anchors.bottom: parent.bottom; text: tyre.figures.temp ?? ""; size: 15; color: tyre.flat ? hud.loss : hud.band(tyre.now.tyre) }
                        Tight { anchors.bottom: parent.bottom; anchors.bottomMargin: 0.5; text: tyre.figures.pressure ?? "--"; size: 13; color: hud.band(tyre.now.pressure) }
                        Tight { anchors.bottom: parent.bottom; anchors.bottomMargin: 1; text: Math.round(100 - (tyre.figures.life ?? 100)) + "%"; size: 10; weight: 700; color: tyre.now.worn === "right" ? hud.slate : hud.band(tyre.now.worn) }
                    }
                }
            }
            Word { x: 14; y: parent.height - 18; text: hud.day.fahrenheit ? "°F" : "°C" }
            Word { x: 254 - width; y: parent.height - 18; text: hud.model.pressureUnit }
        }

        // ---- The instruments ----
        Rectangle {
            id: instruments

            readonly property real full: hud.model.fullRevs
            readonly property real most: Math.max(1000, Math.ceil(full * 1.04 / 1000) * 1000)
            readonly property real red: Math.round(full * 0.97 / 100) * 100
            readonly property bool shift: hud.model.shift
            readonly property var lit: (hud.model.rpm, hud.model.revLights(10))
            readonly property var pedals: hud.model.pedals
            readonly property var fuel: hud.games.fuel

            function angle(rpm) {
                return -120 + 240 * Math.max(0, Math.min(1, rpm / most));
            }

            objectName: "accCluster"
            visible: hud.cluster
            x: hud.wheels ? 276 : 0
            y: parent.height - height
            width: 432
            height: 25 + Math.max(160, 86 + aids.height) + hud.batteryH
            color: hud.plate88

            Rectangle { width: 432; height: 25; color: hud.deep }
            Row {
                x: 12
                y: 8
                spacing: 5
                Repeater {
                    model: 10
                    Item {
                        id: led
                        required property int index
                        readonly property color lamp: instruments.lit[index] ?? "transparent"
                        width: (408 - 45) / 10
                        height: 9
                        Ui.BoxShadow { visible: led.lamp.a > 0; anchors.fill: parent; blur: 8; colour: Ui.Theme.alpha(led.lamp, 0.7) }
                        Rectangle { anchors.fill: parent; color: led.lamp.a > 0 ? led.lamp : hud.titanium }
                    }
                }
            }
            component Pedal: Rectangle {
                id: pedal
                property real value: 0
                property color ink
                y: 41
                width: 7
                height: instruments.height - 57 - hud.batteryH
                color: hud.titanium
                Rectangle { readonly property real part: Math.max(0, Math.min(1, pedal.value)); y: pedal.height * (1 - part); width: 7; height: pedal.height * part; color: pedal.ink }
            }
            Pedal { x: 10.5; value: instruments.pedals.throttle ?? 0; ink: instruments.pedals.tc ? Ui.Theme.caution : Ui.Theme.throttle }
            Pedal { x: 21.5; value: instruments.pedals.brake ?? 0; ink: instruments.pedals.abs ? Ui.Theme.caution : Ui.Theme.brake }
            Pedal { x: 32.5; value: instruments.pedals.clutch ?? 0; ink: Ui.Theme.azure }

            Item {
                x: 38
                y: 25
                width: 200
                height: 160

                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    Arc { cx: 100; cy: 90; r: 74; from: -120; to: 120; strokeWidth: 7; strokeColor: hud.titanium }
                    Arc { cx: 100; cy: 90; r: 81; from: instruments.angle(instruments.red); to: 120; strokeWidth: 3; strokeColor: hud.loss }
                    Arc {
                        cx: 100; cy: 90; r: 74; from: -120; to: instruments.angle(hud.model.engineRpm)
                        strokeWidth: 7
                        strokeColor: instruments.shift ? hud.cyan : (instruments.lit[0]?.a ?? 0) > 0 ? Ui.Theme.caution : hud.chalk
                    }
                }
                Repeater {
                    model: Math.floor(instruments.most / 1000) + 1
                    Rectangle {
                        required property int index
                        readonly property bool red: index * 1000 >= instruments.red
                        x: 100 - width / 2
                        y: 90 - 65
                        width: index % 2 === 0 ? 2 : 1.2
                        height: index % 2 === 0 ? 8 : 4
                        antialiasing: true
                        color: red ? hud.loss : Ui.Theme.alpha(hud.fog, 0.55)
                        transform: Rotation { origin.x: width / 2; origin.y: 65; angle: instruments.angle(index * 1000) }
                    }
                }
                Heading { objectName: "accGear"; anchors.horizontalCenter: parent.horizontalCenter; y: 31; text: hud.model.gear; size: 70; color: instruments.shift ? hud.cyan : hud.volt }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 105
                    spacing: 4
                    Tight { objectName: "accSpeed"; text: hud.model.speed; size: 24 }
                    Word { y: 12; text: hud.model.speedUnit }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 139
                    spacing: 6
                    Tag { objectName: "accLimiter"; visible: hud.games.lamps.limiter !== undefined && hud.games.lamps.limiter !== "off"; text: "Pit limiter"; color: Ui.Theme.info }
                    FlapTag { visible: flaps.open || flaps.armed || flaps.queued || false; flaps: hud.model.flaps; height: 15; size: 9; tracking: 0.1; pad: 6 }
                    Tag {
                        readonly property bool on: Power.pushes(hud.power)
                        objectName: "accPush"
                        visible: on || hud.power.overtake === "available"
                        text: hud.power.overtake || !hud.power.of2026 ? "Overtake" : "Boost"
                        color: on ? Ui.Theme.info : "transparent"
                        ink: on ? hud.voidInk : Ui.Theme.info
                        border.width: on ? 0 : 1
                        border.color: Ui.Theme.info
                    }
                }
            }

            Lean { x: 238; y: 37; height: instruments.height - 49 - hud.batteryH }
            Item {
                x: 250
                y: 35
                width: 170

                Word { text: "Fuel" }
                Tight { id: kilos; objectName: "accFuel"; y: 16; text: (hud.tables.fuel.fuel ?? 0).toFixed(1); size: 24; color: instruments.fuel.short ? hud.loss : hud.chalk }
                Word { x: kilos.width + 4; y: 28; text: "kg" }
                Word { id: lapsWord; x: 170 - width; y: 28; text: "laps" }
                Tight { x: lapsWord.x - 4 - width; y: 24; text: instruments.fuel.laps ?? "--"; size: 15; color: instruments.fuel.laps === undefined ? hud.slate : instruments.fuel.short ? hud.loss : hud.chalk }
                Tight { id: perLap; y: 46; text: hud.tables.fuel.perLap !== undefined ? hud.tables.fuel.perLap.toFixed(2) : "--"; size: 13; color: hud.tables.fuel.perLap === undefined ? hud.slate : hud.fog }
                Word { x: perLap.width + 4; y: 48; text: "/lap" }
                Row {
                    visible: instruments.fuel.margin !== undefined
                    x: 170 - width
                    y: 46
                    spacing: 4
                    Tight { text: instruments.fuel.margin ?? ""; size: 13; color: instruments.fuel.short ? hud.loss : Ui.Theme.gain }
                    Word { y: 2; text: "flag" }
                }
            }
            Rectangle { x: 238; y: 102; width: 194; height: 1; color: "#12ffffff" }
            Rectangle {
                objectName: "accBattery"
                visible: hud.powered
                y: parent.height - 26
                width: 432
                height: 26
                color: hud.deep
                Rectangle { width: 432; height: 1; color: "#12ffffff" }
                Word { id: batteryWord; x: 12; anchors.verticalCenter: parent.verticalCenter; text: "Battery" }
                Rectangle {
                    x: batteryWord.width + 24
                    anchors.verticalCenter: parent.verticalCenter
                    width: 366 - x
                    height: 7
                    color: hud.titanium
                    Rectangle { width: parent.width * (hud.power.charge ?? 0) / 100; height: 7; color: hud.powerInk }
                }
                Tight { x: 420 - width; anchors.verticalCenter: parent.verticalCenter; text: Math.round(hud.power.charge ?? 0) + "%"; size: 13 }
            }
            Grid {
                id: aids

                x: 242
                y: 107
                columns: 3

                Repeater {
                    // The battery's mode before the wheel's force
                    model: [0, 1, 2, 3].concat(hud.power.mode ? [5] : [], hud.forced ? [4] : [])

                    Rectangle {
                        id: aid

                        required property int modelData
                        readonly property int index: modelData
                        readonly property var now: index === 5 ? ({ value: hud.power.code }) : index < 4 ? hud.model.electronics[index] ?? ({}) : ({ value: Math.round((hud.settings["wheel.ffbGain"] ?? 1) * 100) + "%" })
                        readonly property bool works: now.working === true

                        width: 62
                        height: 44
                        color: works ? Ui.Theme.caution : "transparent"
                        Word { x: 8; y: 6; text: ["TC", "ABS", "BB", "Map", "FFB", "Mode"][aid.index]; color: aid.works ? hud.voidInk : hud.slate }
                        Tight { x: 8; y: 21; height: 17; text: aid.now.off ? "Off" : aid.now.value ?? "--"; size: aid.now.off ? 13 : 17; font.capitalization: Font.AllUppercase; color: aid.works ? hud.voidInk : aid.now.off ? hud.slate : hud.chalk }
                    }
                }
            }
        }
    }
}
