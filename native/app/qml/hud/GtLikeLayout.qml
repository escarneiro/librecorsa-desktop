import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "../garage" as Garage
import "../race" as Race
import "../ui" as Ui

// The race as a road-racing game lays it out, on hard plates (the web's GtLikeHud.tsx with its `gt-like` parts). Top left
// the place and the running order, gaps with bars and arrows; top centre the lap's timer; top right the session, the circuit
// with its pit lane and the last laps. Bottom centre the instruments under the aids' lamps, with a card for a car just passed
// and the pit lane's panel over them; bottom left the tyres and the damage; arcs at the sides for a car in the blind spot.
// Each part has its switch (`hud.gtLike`). The start's ring is StartLights'.
HudLayout {
    id: hud

    readonly property QtObject tables: model.tables
    readonly property QtObject games: model.games
    readonly property bool lights: racing && race.phase === "lights"
    readonly property bool going: racing && race.phase === "racing"

    function on(part) {
        return settings["hud.gtLike." + part] ?? true;
    }

    readonly property int orderW: 300
    readonly property int timerW: 452
    readonly property int sideW: 280
    readonly property int clusterW: 690
    readonly property int clusterH: 132
    /// How far the round rev counter stands out of its plate
    readonly property int rise: 46
    readonly property bool cluster: on("cluster")
    readonly property bool analog: cluster && (settings["hud.gtLike.revCounter"] === "analog"
                                               || ((settings["hud.gtLike.revCounter"] ?? "auto") === "auto" && games.dial.round === true))

    // The timer keeps the middle where it clears the order on the left; else it goes to the right edge, and what is there
    // is left out
    readonly property real leftEnd: on("order") ? (orderW + 16) * fit : 0
    readonly property bool centred: frameW / 2 - timerW / 2 * fit >= leftEnd + 24
    readonly property bool sideFits: !on("timer") || (centred && frameW / 2 + timerW / 2 * fit + 16 * fit + sideW * fit <= frameW - 24)

    readonly property string damageKind: settings["hud.gtLike.damage"] ?? "auto"
    readonly property bool damageShown: damageKind === "always" || (damageKind === "auto" && games.lamps.broken === true)
    // By what they show, not by whether they are seen: a part of what is hidden is never `visible`
    readonly property bool tyresShown: on("tyres")
    readonly property bool pitShown: games.pit.limit !== undefined
    readonly property bool passedShown: games.overtake.id !== undefined
    readonly property bool cards: pitShown || passedShown
    /// The bottom left corner beside the instruments, or over them; it holds till the room is 8 px past the limit
    readonly property real leftRoom: frameW / 2 - (cluster ? clusterW / 2 * fit : 0) - cornerEdge - carPlates.across * fit
    property bool beside: true
    onLeftRoomChanged: beside = leftRoom >= (beside ? -8 : 8)
    readonly property int lift: clusterH + rise + 14
    readonly property int lifted: beside || !cluster ? 0 : lift

    bottomTaken: centre.height
    bottomWidth: cluster || on("aids") ? clusterW : 0
    bottomRest: lift
    leftTaken: carPlates.visible ? lifted + carPlates.height : 0
    topEnd: timer.visible && centred ? timer.y + timer.height * fit + 10 : 0
    ownRadar: on("blindSpot")
    ownDamage: true
    ownSplits: true
    ownPit: pitShown

    component Word: TightLabel {}
    /// A slanted hairline between two cells of the instruments
    component Lean: Slanted { width: 1; height: hud.clusterH - 32; fill: "#1fffffff" }

    // ---- Top left: the place, and the running order ----
    Corner {
        id: order

        objectName: "gtOrder"
        sheet: hud
        part: "top-left"
        visible: hud.on("order")
        width: hud.orderW
        height: visible ? stack.height : 0

        Column {
            id: stack

            width: parent.width
            spacing: 6

            // Alone on the road: the session and its lap
            Rectangle {
                visible: !hud.racing
                width: parent.width
                height: 44
                color: hud.plate

                Row {
                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    Tight {
                        objectName: "gtSession"
                        text: hud.model.lapWord.startsWith("Out") ? "Out lap" : hud.model.session + " · " + hud.model.lapWord
                        size: 17
                        weight: 700
                        font.capitalization: Font.AllUppercase
                    }
                    Ui.Icon {
                        visible: hud.model.lapInvalid
                        anchors.verticalCenter: parent.verticalCenter
                        name: "trackLimits"
                        size: 16
                        colour: hud.loss
                    }
                }
            }
            Rectangle {
                id: place

                property int before: 0
                readonly property bool last: hud.racing && hud.race.header.lastLap === true

                visible: hud.racing
                width: parent.width
                height: 58
                color: hud.plate

                Connections {
                    target: hud.race
                    enabled: hud.racing
                    function onChanged() {
                        const now = hud.race.position;
                        if (hud.going && place.before > 0 && now > 0 && now < place.before)
                            gained.restart();
                        else if (now !== place.before)
                            gained.stop();
                        place.before = now;
                    }
                }
                Timer {
                    id: gained
                    interval: 600
                }

                Tile {
                    width: 74
                    height: 58
                    lean: 0
                    leanRight: 12
                    fill: gained.running ? hud.chalk : hud.volt

                    Heading {
                        objectName: "gtPlace"
                        x: (74 - width) / 2
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.racing ? hud.race.position : ""
                        size: 40
                        font.letterSpacing: -0.8
                        color: hud.voidInk
                    }
                }
                Tight {
                    id: field
                    x: 82
                    anchors.verticalCenter: parent.verticalCenter
                    text: "/" + (hud.racing ? hud.race.field : "")
                    size: 17
                    color: hud.fog
                }
                Slanted { id: divider; x: field.x + field.width + 12; y: 12; width: 1; height: 34; fill: "#24ffffff" }
                Column {
                    x: divider.x + 17
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7

                    Word {
                        text: place.last ? "Final lap" : hud.games.timeLeft !== "" ? "Time left" : "Lap"
                        color: place.last ? hud.loss : hud.slate
                    }
                    Row {
                        Tight { text: hud.games.timeLeft !== "" ? hud.games.timeLeft : hud.games.lap; size: 20 }
                        Tight {
                            visible: hud.games.lapsLeft >= 0
                            text: "/" + (hud.games.lap + hud.games.lapsLeft - 1)
                            size: 20
                            color: hud.slate
                        }
                    }
                }
                Rectangle { visible: place.last; y: 55; width: parent.width; height: 3; color: hud.loss }
            }

            Column {
                visible: hud.racing
                width: parent.width
                spacing: 4

                Rectangle {
                    width: parent.width
                    height: rows.height + 8
                    color: hud.plate

                    Column {
                        id: rows

                        y: 4
                        width: parent.width

                        Repeater {
                            model: hud.games.order.length

                            Item {
                                id: line

                                required property int index
                                readonly property var here: hud.games.order[index] ?? ({ row: -1 })
                                readonly property bool gone: here.row < 0
                                readonly property var car: gone ? ({}) : hud.tables.rows[here.row] ?? ({})
                                readonly property bool mine: car.player === true
                                readonly property bool running: hud.going && !car.out && !car.finished
                                readonly property color ink: mine ? hud.voidInk : hud.chalk

                                objectName: "gtRow"
                                width: rows.width
                                height: gone ? 9 : 24

                                Rectangle { visible: line.gone; x: 10; y: 4; width: parent.width - 20; height: 1; color: "#29ffffff" }
                                Rectangle {
                                    anchors.fill: parent
                                    visible: !line.gone
                                    opacity: line.car.out ? 0.45 : 1
                                    color: line.mine ? hud.volt : "transparent"

                                    Rectangle {
                                        width: 28
                                        height: 24
                                        color: line.mine ? "#2408090d" : hud.deep
                                        Tight { anchors.centerIn: parent; text: line.car.position ?? ""; size: 12; color: line.mine ? hud.voidInk : hud.fog }
                                    }
                                    Rectangle { x: 36; y: 5; width: 3; height: 14; color: line.mine ? hud.voidInk : line.car.colour ?? "transparent" }
                                    Tight {
                                        x: 47
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: line.car.code ?? ""
                                        size: 12
                                        weight: 700
                                        tracking: 0.04
                                        color: line.ink
                                    }
                                    // Another player's connection, in five steps
                                    Row {
                                        id: net

                                        readonly property int steps: line.here.net ?? -1

                                        objectName: "gtNet"
                                        visible: steps >= 0 && !line.mine
                                        x: 84
                                        y: 6
                                        height: 12
                                        spacing: 1

                                        Repeater {
                                            model: 5

                                            Rectangle {
                                                required property int index

                                                anchors.bottom: parent.bottom
                                                width: 3
                                                height: 4 + 2 * index
                                                color: index >= net.steps ? hud.hair : net.steps >= 4 ? Ui.Theme.gain : net.steps === 3 ? Ui.Theme.caution : Ui.Theme.loss
                                            }
                                        }
                                    }
                                    Word { visible: line.car.out === true; x: parent.width - 10 - width; anchors.verticalCenter: parent.verticalCenter; text: "Out" }
                                    Ui.Icon { visible: line.car.finished === true && !line.car.out; x: parent.width - 24; anchors.verticalCenter: parent.verticalCenter; name: "chequered"; size: 14; colour: line.ink }
                                    // The player's own: how far to the leader
                                    Tight { visible: line.running && line.mine && line.car.position > 1; x: parent.width - 10 - width; anchors.verticalCenter: parent.verticalCenter; text: line.here.gap ?? ""; size: 12; color: hud.voidInk }
                                    Word { visible: line.running && line.mine && line.car.position === 1; x: parent.width - 10 - width; anchors.verticalCenter: parent.verticalCenter; text: "Leader"; color: "#b308090d" }
                                    // The others': the gap, a bar of its size, and which way it has gone since a lap ago
                                    Item {
                                        visible: line.running && !line.mine
                                        anchors.fill: parent

                                        Tight { x: parent.width - 72 - width; anchors.verticalCenter: parent.verticalCenter; text: line.here.gap ?? ""; size: 12; color: line.here.ahead ? hud.chalk : hud.fog }
                                        Rectangle {
                                            x: parent.width - 64
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 36
                                            height: 5
                                            color: hud.hair
                                            Rectangle { width: 36 * (line.here.bar ?? 0); height: 5; color: line.here.ahead ? Ui.Theme.info : "#b3c5cbd8" }
                                        }
                                        Race.Trend {
                                            visible: line.here.trend === "closing" || line.here.trend === "opening"
                                            x: parent.width - 19
                                            anchors.verticalCenter: parent.verticalCenter
                                            size: 8
                                            up: line.here.trend === "opening"
                                            colour: line.here.good ? Ui.Theme.gain : hud.loss
                                        }
                                        Rectangle { visible: line.here.trend === "steady"; x: parent.width - 19; y: 12; width: 8; height: 1; color: hud.slate }
                                    }
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    readonly property var quickest: hud.going ? hud.tables.rows.find(r => r.fastest) : undefined

                    objectName: "gtFastest"
                    visible: quickest !== undefined
                    width: parent.width
                    height: 24
                    color: hud.plate

                    Rectangle {
                        width: 28
                        height: 24
                        color: Ui.Theme.best
                        Tight { anchors.centerIn: parent; text: "FL"; size: 10; weight: 800; color: hud.voidInk }
                    }
                    Tight { x: 36; anchors.verticalCenter: parent.verticalCenter; text: parent.quickest?.code ?? ""; size: 12; weight: 700 }
                    Tight { x: parent.width - 10 - width; anchors.verticalCenter: parent.verticalCenter; text: parent.quickest?.best ?? ""; size: 12; color: Ui.Theme.bestInk }
                }
            }
        }
    }

    // ---- Top centre: the lap's timer ----
    Item {
        id: timer

        readonly property var event: hud.games.timing
        readonly property bool told: event.id !== undefined
        readonly property bool good: told && event.mark !== "slower"
        readonly property bool wrong: !told && hud.model.lapInvalid
        readonly property bool out: hud.model.lapWord.startsWith("Out")
        readonly property int sector: Math.max(0, hud.model.sectors.findIndex(s => s.lit && !s.done)) + 1
        readonly property bool gapKnown: told ? event.gap !== "" : (hud.settings["hud.deltaBar"] ?? true) && !out && !hud.model.delta.startsWith("--")

        objectName: "gtTimer"
        visible: hud.on("timer") && !hud.lights
        x: hud.centred ? (hud.width - width) / 2 : hud.width - hud.edge - width
        y: Math.max(hud.edge, hud.mirrorEnd)
        width: hud.timerW
        height: 62
        transform: [
            Scale { origin.x: hud.centred ? timer.width / 2 : timer.width; xScale: hud.fit; yScale: hud.fit },
            PartMove { editor: hud.editor; target: timer; part: "top-center" }
        ]

        Rectangle { anchors.fill: parent; color: hud.plate }
        Row {
            spacing: 2

            Repeater {
                model: 3

                Rectangle {
                    id: third

                    required property int index
                    readonly property var now: hud.model.sectors[index] ?? ({})

                    width: (hud.timerW - 4) / 3
                    height: 6
                    color: now.done ? now.colour : hud.titanium

                    Rectangle { visible: third.now.lit === true && !third.now.done; width: parent.width * (third.now.fill ?? 0); height: 6; color: hud.fog }
                    SequentialAnimation on opacity {
                        running: timer.visible && timer.told && timer.event.sector === third.index + 1
                        loops: Animation.Infinite
                        onRunningChanged: if (!running) third.opacity = 1
                        NumberAnimation { to: 0.5; duration: 1000; easing.type: Easing.InOutQuad }
                        NumberAnimation { to: 1; duration: 1000; easing.type: Easing.InOutQuad }
                    }
                }
            }
        }
        // What was just driven, else the sector under way
        Rectangle {
            y: 6
            width: 112
            height: 56
            color: timer.good ? timer.event.colour : timer.wrong ? hud.loss : hud.deep

            Column {
                visible: timer.told
                anchors.centerIn: parent
                spacing: 4

                Word { anchors.horizontalCenter: parent.horizontalCenter; text: timer.event.sector ? "S" + timer.event.sector : "Lap"; color: timer.good ? hud.voidInk : Ui.Theme.caution }
                Tight { visible: timer.good; anchors.horizontalCenter: parent.horizontalCenter; text: timer.event.mark === "best" ? "Best" : "PB"; size: 15; weight: 800; font.capitalization: Font.AllUppercase; color: hud.voidInk }
            }
            Ui.Icon { visible: timer.wrong; anchors.centerIn: parent; name: "trackLimits"; size: 20; colour: hud.voidInk }
            Word { visible: !timer.told && !timer.wrong; anchors.centerIn: parent; text: timer.out ? "Out lap" : "S" + timer.sector; color: timer.out ? hud.slate : hud.fog }
        }
        Tight {
            objectName: "gtClock"
            x: 112 + (hud.timerW - 232 - width) / 2
            y: 6 + (56 - height) / 2
            text: timer.told ? timer.event.time : hud.model.lapClock
            size: 34
            tracking: -0.01
            color: timer.wrong ? hud.loss : hud.chalk
        }
        Rectangle {
            x: hud.timerW - 120
            y: 6
            width: 120
            height: 56
            color: hud.deep

            Column {
                x: 104 - width
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Word { x: parent.width - width; text: "To best" }
                Tight {
                    x: parent.width - width
                    text: !timer.gapKnown ? "--" : timer.told ? timer.event.gap : hud.model.delta
                    size: 17
                    color: !timer.gapKnown ? hud.slate : (timer.told ? timer.event.better : hud.model.deltaSeconds <= 0) ? Ui.Theme.gain : hud.loss
                }
            }
        }
    }

    // ---- Top right: the session, the circuit, the last laps ----
    Corner {
        id: side

        objectName: "gtSide"
        sheet: hud
        part: "top-right"
        visible: hud.sideFits
        width: hud.sideW
        height: sideStack.height

        Column {
            id: sideStack

            width: parent.width
            spacing: 6

            Rectangle {
                id: session

                readonly property real hour: ((hud.day.hour % 24) + 24) % 24

                objectName: "gtWeather"
                visible: hud.on("session")
                width: parent.width
                height: 62
                color: hud.plate

                Row {
                    x: 12
                    y: 8
                    height: 14
                    spacing: 6
                    Ui.Icon { name: "time"; size: 14; colour: hud.slate }
                    Tight { anchors.verticalCenter: parent.verticalCenter; text: hud.games.time; size: 13; color: hud.games.timeShort ? Ui.Theme.caution : hud.chalk }
                }
                Row {
                    x: parent.width - 12 - width
                    y: 8
                    height: 14
                    spacing: 6
                    Ui.Icon {
                        name: session.hour < 5.5 || session.hour >= 20.75 ? "night" : session.hour < 7 ? "dawn" : session.hour < 17.25 ? "day" : session.hour < 19.25 ? "goldenHour" : "dusk"
                        size: 14
                        colour: hud.fog
                    }
                    Tight {
                        readonly property int minutes: Math.floor(session.hour * 60)
                        anchors.verticalCenter: parent.verticalCenter
                        text: String(Math.floor(minutes / 60)).padStart(2, "0") + ":" + String(minutes % 60).padStart(2, "0")
                        size: 13
                    }
                }
                Rectangle { x: 12; y: 30; width: parent.width - 24; height: 1; color: hud.hair }
                Ui.Icon { x: 12; y: 38; name: hud.games.weather; size: 16; colour: hud.day.raining ? Ui.Theme.info : hud.fog }
                Row {
                    x: 40
                    y: 40
                    spacing: 6
                    Word { anchors.verticalCenter: parent.verticalCenter; text: "Air" }
                    Tight { text: hud.warmth(hud.day.airTemperature); size: 12 }
                }
                Row {
                    x: parent.width - 12 - width
                    y: 40
                    spacing: 6
                    Word { anchors.verticalCenter: parent.verticalCenter; text: "Track" }
                    Tight { text: hud.warmth(hud.day.roadTemperature); size: 12 }
                }
            }
            WeatherPlate {
                visible: !hud.on("session")
                x: parent.width - width
                sheet: hud
            }
            Rectangle {
                objectName: "gtMap"
                visible: hud.on("map")
                width: parent.width
                height: map.height + 24
                color: hud.plate

                TrackMap {
                    id: map

                    anchors.centerIn: parent
                    model: hud.model
                    boxWidth: 252
                    boxHeight: 200
                    padUnits: 60
                    localSize: 200
                    square: true
                    roadWidth: 10
                    roadShade: 0.8
                    lineWidth: 3.6
                    pitWidth: 2
                    startWidth: 2.4
                    startReach: 8
                    startColour: hud.volt
                    startRim: false
                    dot: 3.5
                    plainDot: 3.5
                    rim: 1.4
                    numbered: () => false
                    arrow: true
                }
            }
            Rectangle {
                objectName: "gtLaps"
                visible: hud.on("lapList") && hud.tables.laps.length > 0
                width: parent.width
                height: lapRows.height
                color: hud.plate

                Column {
                    id: lapRows

                    width: parent.width

                    Repeater {
                        model: Math.min(5, hud.tables.laps.length)

                        Item {
                            id: done

                            required property int index
                            readonly property var lap: hud.tables.laps[index] ?? ({})
                            readonly property bool mine: lap.best === true
                            /// Nobody has a better one
                            readonly property bool best: mine && (!hud.racing || hud.tables.rows.some(r => r.player && r.fastest))

                            width: lapRows.width
                            height: 24

                            Rectangle { visible: done.index > 0; width: parent.width; height: 1; color: "#0fffffff" }
                            Rectangle {
                                width: 32
                                height: 24
                                color: hud.deep
                                Tight { anchors.centerIn: parent; text: done.lap.lap ?? ""; size: 11; color: hud.fog }
                            }
                            Tight {
                                x: 42
                                anchors.verticalCenter: parent.verticalCenter
                                text: done.lap.time ?? ""
                                size: 13
                                font.strikeout: done.lap.valid === false
                                color: done.lap.valid === false ? hud.loss : done.best ? Ui.Theme.bestInk : done.mine ? Ui.Theme.gain : hud.chalk
                            }
                            Ui.Icon { visible: done.lap.valid === false; x: parent.width - 26; anchors.verticalCenter: parent.verticalCenter; name: "trackLimits"; size: 14; colour: hud.loss }
                            Rectangle {
                                visible: done.best && done.lap.valid !== false
                                x: parent.width - 12 - width
                                anchors.verticalCenter: parent.verticalCenter
                                width: bestWord.width + 8
                                height: 14
                                color: Ui.Theme.best
                                Word { id: bestWord; anchors.centerIn: parent; text: "Best"; color: hud.voidInk }
                            }
                            Word { visible: done.mine && !done.best && done.lap.valid !== false; x: parent.width - 12 - width; anchors.verticalCenter: parent.verticalCenter; text: "PB"; color: Ui.Theme.gain }
                        }
                    }
                }
            }
        }
    }

    // ---- The braking point ----
    Tile {
        id: brakeCue

        objectName: "gtBrake"
        visible: hud.on("brakeCue") && hud.settings["hud.gtLike.brakeCue"] === true && !hud.lights && hud.games.brakeNow
        x: (hud.width - width) / 2
        y: hud.height * 0.46 - height / 2
        width: brakeRow.width + 32
        height: 36
        lean: 8
        fill: hud.loss
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: brakeCue; part: "center" }

        Row {
            id: brakeRow

            x: 16
            height: 36
            spacing: 8
            Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: "brake"; size: 20; colour: hud.voidInk }
            Heading { anchors.verticalCenter: parent.verticalCenter; text: "Brake"; size: 18; font.letterSpacing: 1.8; color: hud.voidInk }
        }
    }

    // ---- A car in the blind spot: arcs at the sides, between the panels over and under them ----
    Item {
        id: blind

        readonly property int atLeft: hud.on("blindSpot") && !hud.lights ? hud.games.blind.left ?? 0 : 0
        readonly property int atRight: hud.on("blindSpot") && !hud.lights ? hud.games.blind.right ?? 0 : 0
        readonly property bool lit: atLeft > 0 || atRight > 0
        readonly property real sideEdge: Math.min(16, Math.max(6, hud.width * 0.008))
        property var bands: [null, null]

        anchors.fill: parent
        onLitChanged: measure()

        function measure() {
            if (!lit)
                return;
            const boxes = [];
            for (const panel of [order, timer, side, carPlates, centre, hud.menuPanel])
                if (panel?.visible && panel.height > 0)
                    boxes.push(hud.mapFromItem(panel, 0, 0, panel.width, panel.height));
            const want = 240 * hud.fit;
            const reach = 16 + want * 64 / 240;
            bands = [hud.games.arcBand(boxes, 0, reach, hud.height, want),
                     hud.games.arcBand(boxes, hud.width - reach, hud.width, hud.height, want)];
        }
        Timer {
            interval: 250
            repeat: true
            running: blind.lit && blind.visible
            onTriggered: blind.measure()
        }

        component Bow: ShapePath {
            property int nth
            property int step
            property color lamp
            property string bow
            readonly property bool on: step > 2 - nth

            strokeColor: on ? Ui.Theme.alpha(lamp, 0.95) : "#1ff5f7fa"
            strokeWidth: 7
            fillColor: "transparent"
            capStyle: ShapePath.FlatCap
            PathSvg { path: bow }
        }
        component Arcs: Item {
            id: arcs

            required property int step
            required property var band
            property bool mirrored: false
            readonly property color lamp: ["transparent", Ui.Theme.caution, Ui.Theme.hot, Ui.Theme.loss][step]
            readonly property bool placed: band?.height !== undefined

            visible: opacity > 0 && placed
            opacity: step > 0 ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
            x: mirrored ? blind.width - blind.sideEdge - width : blind.sideEdge
            y: band?.top ?? 0
            width: height * 64 / 240
            height: band?.height ?? 0

            Shape {
                width: 64
                height: 240
                preferredRendererType: Shape.CurveRenderer
                transform: [
                    Scale { origin.x: 32; xScale: arcs.mirrored ? -1 : 1 },
                    Scale { xScale: arcs.height / 240; yScale: arcs.height / 240 }
                ]
                Bow { nth: 0; step: arcs.step; lamp: arcs.lamp; bow: "M 30 20 Q 6 120 30 220" }
                Bow { nth: 1; step: arcs.step; lamp: arcs.lamp; bow: "M 44 34 Q 22 120 44 206" }
                Bow { nth: 2; step: arcs.step; lamp: arcs.lamp; bow: "M 58 48 Q 38 120 58 192" }
            }
        }
        Arcs { objectName: "gtBlindLeft"; step: blind.atLeft; band: blind.bands[0] }
        Arcs { objectName: "gtBlindRight"; step: blind.atRight; band: blind.bands[1]; mirrored: true }
    }

    // ---- Bottom left: the tyres and the damage ----
    Item {
        id: carPlates

        readonly property real across: (hud.tyresShown ? 236 : 0) + (hud.damageShown ? 104 : 0) + (hud.tyresShown && hud.damageShown ? 6 : 0)

        objectName: "gtCar"
        // Lifted in a narrow window it would meet the cards over the instruments
        visible: (hud.tyresShown || hud.damageShown) && !(hud.lifted > 0 && hud.frameW < 1000 && hud.cards)
        x: hud.cornerEdge
        y: hud.height - hud.edge - hud.lifted * hud.fit - height
        width: hud.lifted > 0 ? Math.max(hud.tyresShown ? 236 : 0, hud.damageShown ? 104 : 0) : across
        height: hud.lifted > 0 ? (hud.tyresShown ? tyreCard.height : 0) + (hud.damageShown ? damageCard.height : 0) + (hud.tyresShown && hud.damageShown ? 6 : 0)
                : Math.max(hud.tyresShown ? tyreCard.height : 0, hud.damageShown ? damageCard.height : 0)
        transform: [
            Scale { origin.y: carPlates.height; xScale: hud.fit; yScale: hud.fit },
            PartMove { editor: hud.editor; target: carPlates; part: "bottom-left"; originY: hud.height - hud.edge }
        ]

        Rectangle {
            id: tyreCard

            readonly property bool pressure: hud.settings["hud.gtLike.tyrePressure"] ?? false

            objectName: "gtTyres"
            visible: hud.tyresShown
            y: parent.height - height
            width: 236
            height: 37 + tyreRows.height + 12
            color: hud.plate

            Word { x: 14; y: 12; text: "Tyres" }
            Row {
                x: 222 - width
                y: 10
                height: 15
                spacing: 8
                Garage.CompoundGlyph { width: 15; height: 15; compound: hud.model.tyreSet.compound }
                Tight { anchors.verticalCenter: parent.verticalCenter; text: hud.model.tyreSet.word; size: 12; weight: 700; font.capitalization: Font.AllUppercase }
                Word { visible: tyreCard.pressure; anchors.verticalCenter: parent.verticalCenter; text: hud.model.pressureUnit }
            }
            Grid {
                id: tyreRows

                x: 14
                y: 35
                columns: 2
                columnSpacing: 12
                rowSpacing: 12

                Repeater {
                    model: 4

                    Item {
                        id: corner

                        required property int index
                        readonly property var tyre: hud.tables.tyres[index] ?? ({ strips: [] })
                        readonly property var tread: hud.games.tread[index] ?? [100, 100, 100]
                        readonly property bool onLeft: index % 2 === 0
                        readonly property real worn: 100 - (tyre.life ?? 100)

                        width: 98
                        height: 52

                        Column {
                            x: corner.onLeft ? 98 - 35 - 10 - width : 45
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4

                            Item {
                                x: corner.onLeft ? parent.width - width : 0
                                width: corner.tyre.flat ? 16 : warmth.width
                                height: 15
                                Ui.Icon { visible: corner.tyre.flat === true; name: "puncture"; size: 16; colour: hud.loss }
                                Tight {
                                    id: warmth
                                    visible: !corner.tyre.flat
                                    text: corner.tyre.temp ?? ""
                                    size: 15
                                    color: (corner.tyre.outside ?? 0) !== 0 ? hud.model.tyres[corner.index]?.heat ?? hud.chalk : hud.chalk
                                }
                            }
                            Word { x: corner.onLeft ? parent.width - width : 0; text: (corner.tyre.life ?? 100) + "%"; color: corner.worn >= 75 ? hud.loss : corner.worn >= 55 ? Ui.Theme.caution : hud.slate }
                            Tight { visible: tyreCard.pressure; x: corner.onLeft ? parent.width - width : 0; text: corner.tyre.pressure ?? ""; size: 11; color: hud.fog }
                        }
                        Rectangle {
                            x: corner.onLeft ? 63 : 0
                            width: 35
                            height: 52
                            color: corner.tyre.flat ? "#66ff2a3c" : hud.hair

                            Repeater {
                                model: 3

                                Rectangle {
                                    id: band

                                    required property int index

                                    x: 3 + index * 10
                                    y: 3
                                    width: 9
                                    height: 46
                                    color: "#cc08090d"
                                    Rectangle {
                                        y: 46 - height
                                        width: 9
                                        height: 46 * Math.max(0, Math.min(1, (corner.tread[band.index] ?? 100) / 100))
                                        color: corner.tyre.flat ? hud.loss : corner.tyre.strips[band.index]?.heat ?? "transparent"
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            id: damageCard

            readonly property var now: hud.tables.damage

            function level(v) {
                return v >= 0.75 ? hud.loss : v >= 0.4 ? Ui.Theme.hot : v > 0.02 ? Ui.Theme.caution : hud.chalk;
            }
            function shade(v, colour) {
                return Ui.Theme.alpha(colour ?? level(v), v > 0.02 ? 1 : 0.16);
            }

            objectName: "gtDamage"
            visible: hud.damageShown
            x: hud.lifted > 0 || !hud.tyresShown ? 0 : 242
            y: hud.lifted > 0 ? 0 : parent.height - height
            width: 104
            height: 152
            color: hud.plate

            Word { anchors.horizontalCenter: parent.horizontalCenter; y: 10; text: "Damage"; color: damageCard.now.out || damageCard.now.overall >= 0.4 ? hud.loss : hud.slate }
            Shape {
                readonly property real sides: Math.max(damageCard.now.left ?? 0, damageCard.now.right ?? 0)

                x: 17
                y: 26
                width: 100
                height: 170
                scale: 0.694
                transformOrigin: Item.TopLeft
                preferredRendererType: Shape.CurveRenderer

                ShapePath {
                    strokeColor: Ui.Theme.alpha(damageCard.level(parent.sides), parent.sides > 0.02 ? 0.9 : 0.35)
                    strokeWidth: 2
                    fillColor: "#0ff5f7fa"
                    PathSvg { path: "M 50 8 C 40 8 34 18 33 34 L 30 66 C 22 70 20 80 20 92 L 20 140 C 20 152 30 160 50 160 C 70 160 80 152 80 140 L 80 92 C 80 80 78 70 70 66 L 67 34 C 66 18 60 8 50 8 Z" }
                }
                ShapePath {
                    strokeColor: "#4df5f7fa"
                    strokeWidth: 1.2
                    fillColor: hud.voidInk
                    PathSvg { path: "M 42 74 L 58 74 L 61 100 L 39 100 Z" }
                }
                Rectangle { x: 14; y: 2; width: 72; height: 9; color: damageCard.shade(damageCard.now.front ?? 0) }
                Rectangle { x: 16; y: 156; width: 68; height: 10; color: damageCard.shade(damageCard.now.rear ?? 0) }
                Rectangle { x: 38; y: 108; width: 24; height: 30; color: damageCard.now.out ? "#f2ff2a3c" : "#24f5f7fa" }
                Repeater {
                    model: 4

                    Item {
                        id: leg

                        required property int index
                        readonly property bool onLeft: index % 2 === 0
                        readonly property real broken: damageCard.now.corners?.[index] ?? 0

                        x: onLeft ? 6 : 82
                        y: index < 2 ? 38 : 118
                        width: 12
                        height: 26

                        Rectangle { anchors.fill: parent; color: damageCard.now.flats?.[leg.index] ? "#f2ff2a3c" : damageCard.shade(leg.broken) }
                        Rectangle { x: leg.onLeft ? 12 : -16; y: 11.8; width: 16; height: 2.4; color: Ui.Theme.alpha(damageCard.level(leg.broken), leg.broken > 0.02 ? 1 : 0.25) }
                    }
                }
            }
        }
    }

    // ---- Bottom centre: the cards, the lamps and the instruments ----
    Corner {
        id: centre

        objectName: "gtCentre"
        sheet: hud
        part: "bottom-center"
        width: hud.clusterW
        height: (cardColumn.visible ? cardColumn.height : 0) + (hud.analog ? hud.rise - 22 : 8) + (hud.on("aids") ? 30 : 0) + (hud.cluster ? hud.clusterH : 0)

        Column {
            id: cardColumn

            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.cards
            spacing: 6

            Rectangle {
                id: overtakeCard

                readonly property var now: hud.games.overtake

                objectName: "gtOvertake"
                visible: hud.passedShown
                width: 380
                height: 60
                color: hud.plate

                Rectangle { width: 6; height: 60; color: overtakeCard.now.colour ?? "transparent" }
                Rectangle {
                    x: 6
                    width: 132
                    height: 60
                    color: hud.voidInk

                    Shape {
                        x: 6
                        width: 120
                        height: 60
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeWidth: -1
                            fillColor: Ui.Theme.alpha(hud.slate, 0.35)
                            PathSvg { path: "M8 42 L14 32 L38 28 L52 18 L82 18 L98 30 L112 34 L114 42 Z" }
                        }
                    }
                    Rectangle { x: 28; y: 36; width: 16; height: 16; radius: 8; antialiasing: true; color: hud.slate }
                    Rectangle { x: 92; y: 36; width: 16; height: 16; radius: 8; antialiasing: true; color: hud.slate }
                }
                Column {
                    x: 152
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Word { text: "Passed"; color: Ui.Theme.gain }
                    Tight { text: overtakeCard.now.code ?? ""; size: 17; weight: 700 }
                }
            }
            PitPanel {
                objectName: "gtPit"
                visible: hud.pitShown
                sheet: hud
                pit: hud.games.pit
            }
        }

        component Lamp: Tile {
            id: lamp

            property string lampState: "off"
            property string icon
            readonly property color ink: ({ on: hud.chalk, off: Ui.Theme.dim })[lampState] ?? hud.voidInk

            width: 28
            height: 24
            lean: 5
            fill: ({ on: hud.plate, working: Ui.Theme.caution, warning: hud.loss })[lampState] ?? "#cc08090d"
            edge: lampState === "on" ? "#2effffff" : "transparent"

            Ui.Icon { visible: lamp.icon !== ""; anchors.centerIn: parent; name: lamp.icon; size: 14; colour: lamp.ink }
            // The engine, which the set of icons has not
            Shape {
                visible: lamp.icon === ""
                x: 7
                y: 5
                width: 16
                height: 16
                scale: 14 / 16
                transformOrigin: Item.TopLeft
                preferredRendererType: Shape.CurveRenderer
                ShapePath { strokeColor: lamp.ink; strokeWidth: 1.5; fillColor: "transparent"; joinStyle: ShapePath.MiterJoin; PathSvg { path: "M4 6h7l1.5 1.5H14V11h-1.5L11 12.5H5.5L4 11Z" } }
                ShapePath { strokeColor: lamp.ink; strokeWidth: 1.5; fillColor: "transparent"; joinStyle: ShapePath.MiterJoin; PathSvg { path: "M4 8.75H2M2 7v3.5M6.5 6V4h3v2M5 4h5" } }
            }
        }
        Item {
            objectName: "gtLamps"
            visible: hud.on("aids")
            x: 20
            y: parent.height - (hud.cluster ? hud.clusterH : 0) - 30
            width: hud.clusterW - 40
            height: 24

            readonly property var now: hud.games.lamps

            Row {
                spacing: 4
                Lamp { icon: "abs"; lampState: parent.parent.now.abs ?? "off" }
                Lamp { icon: "tractionControl"; lampState: parent.parent.now.tc ?? "off" }
                Lamp { icon: "assists"; lampState: parent.parent.now.steer ?? "off" }
                Lamp { icon: "pitLane"; lampState: parent.parent.now.limiter ?? "off" }
            }
            Row {
                x: parent.width - width
                spacing: 4
                Lamp { icon: "headlights"; lampState: hud.day.headlightsFlash ? "working" : hud.day.headlights ? "on" : "off" }
                Lamp { lampState: parent.parent.now.engine ?? "off" }
                Lamp { icon: "damage"; lampState: parent.parent.now.damage ?? "off" }
                Lamp { icon: "weatherRain"; lampState: parent.parent.now.rain ?? "off" }
                Lamp { visible: icon !== ""; icon: parent.parent.now.device ?? ""; lampState: "on" }
            }
        }

        // ---- The instruments ----
        Item {
            id: dials

            readonly property bool shift: hud.model.shift
            readonly property string hint: hud.games.hint > 0 ? hud.games.hint : ""

            objectName: "gtCluster"
            visible: hud.cluster
            y: parent.height - height
            width: hud.clusterW
            height: hud.clusterH

            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: hud.plate
                    startX: 18
                    startY: 0
                    PathLine { x: 672; y: 0 }
                    PathLine { x: 690; y: 132 }
                    PathLine { x: 0; y: 132 }
                    PathLine { x: 18; y: 0 }
                }
            }

            component Pedal: Item {
                id: pedal

                property real asked: 0
                property real got: 0
                property color colour
                property bool works: false
                property string tag

                visible: hud.on("pedals")
                y: 12
                width: 22
                height: 108

                Rectangle {
                    x: 7
                    width: 8
                    height: 92
                    color: hud.hair
                    Rectangle { y: 92 - height; width: 8; height: 92 * pedal.got; color: pedal.colour }
                    Rectangle { visible: pedal.asked - pedal.got > 0.005; y: 92 * (1 - pedal.asked); width: 8; height: 92 * Math.max(0, pedal.asked - pedal.got); color: Ui.Theme.caution }
                }
                Word { anchors.horizontalCenter: parent.horizontalCenter; y: 98; text: pedal.tag; color: pedal.works ? Ui.Theme.caution : hud.slate }
            }
            Pedal { x: 18; asked: hud.model.pedals.brake; got: hud.model.pedals.brakeOut; works: hud.model.pedals.abs; colour: Ui.Theme.brake; tag: "Brk" }
            Pedal { x: 650; asked: hud.model.pedals.throttle; got: hud.model.pedals.throttleOut; works: hud.model.pedals.tc; colour: Ui.Theme.throttle; tag: "Thr" }

            // The fuel, of what the run began with
            Item {
                id: fuel

                readonly property var now: hud.tables.fuel
                readonly property real share: Math.max(0, Math.min(1, now.share ?? 0))
                readonly property bool low: share < 0.12 || (now.laps !== undefined && now.laps < 1.5)
                readonly property real at: -62 + 124 * share

                x: 42.5
                width: 150
                height: hud.clusterH

                function point(radius, angle) {
                    const a = angle * Math.PI / 180;
                    return Qt.point(70 + radius * Math.sin(a), 64 - radius * Math.cos(a));
                }

                Item {
                    x: 5
                    y: 8
                    width: 140
                    height: 74

                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        Arc { cx: 70; cy: 64; r: 46; from: -62; to: 62; strokeWidth: 6; strokeColor: "#24f5f7fa" }
                        Arc { cx: 70; cy: 64; r: 46; from: -62; to: fuel.at; strokeWidth: 6; strokeColor: fuel.share <= 0.005 ? "transparent" : fuel.low ? hud.loss : hud.chalk }
                    }
                    Repeater {
                        model: 5

                        Rectangle {
                            required property int index

                            x: 70 - width / 2
                            y: 64 - 48
                            width: index === 2 ? 2 : 1.5
                            height: 8
                            antialiasing: true
                            color: hud.voidInk
                            transform: Rotation { origin.x: width / 2; origin.y: 48; angle: -62 + 31 * index }
                        }
                    }
                    Rectangle {
                        x: 70 - 1.2
                        y: 64 - 44
                        width: 2.4
                        height: 44
                        antialiasing: true
                        color: fuel.low ? hud.loss : hud.volt
                        transform: Rotation { origin.x: 1.2; origin.y: 44; angle: fuel.at }
                    }
                    Rectangle { x: 66.5; y: 60.5; width: 7; height: 7; radius: 3.5; antialiasing: true; color: hud.titanium }
                    Mono { readonly property point spot: fuel.point(58, -62); x: spot.x - width / 2; y: spot.y + 4 - baselineOffset; text: "E"; size: 11; weight: 700; color: fuel.low ? hud.loss : hud.slate }
                    Mono { readonly property point spot: fuel.point(58, 62); x: spot.x - width / 2; y: spot.y + 4 - baselineOffset; text: "F"; size: 11; weight: 700; color: hud.slate }
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 78
                    height: 14
                    spacing: 6
                    Ui.Icon { name: "fuel"; size: 14; colour: fuel.low ? hud.loss : hud.slate }
                    Tight {
                        objectName: "gtFuel"
                        anchors.verticalCenter: parent.verticalCenter
                        text: fuel.now.laps !== undefined ? fuel.now.laps.toFixed(1) + " laps" : (fuel.now.fuel ?? 0).toFixed(1) + " kg"
                        size: 13
                        color: fuel.low ? hud.loss : hud.chalk
                    }
                }
            }
            Lean { x: 194; y: 16 }
            Lean { x: 495; y: 16 }

            // The gear, and the one for the corner ahead
            component Gear: Row {
                id: gear

                property real size: 76
                property real figure: 62

                spacing: 6

                Tile {
                    width: gear.size
                    height: gear.size
                    lean: 10
                    fill: dials.shift ? hud.cyan : hud.volt
                    Heading { objectName: "gtGear"; anchors.centerIn: parent; text: hud.model.gear; size: gear.figure; color: hud.voidInk }
                }
                Rectangle {
                    objectName: "gtHint"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 44
                    color: dials.hint !== "" ? hud.loss : "#0dffffff"

                    Ui.Icon { anchors.horizontalCenter: parent.horizontalCenter; y: 6; name: "shiftDown"; size: 12; colour: dials.hint !== "" ? hud.voidInk : Ui.Theme.dim }
                    Heading { anchors.horizontalCenter: parent.horizontalCenter; y: 20; text: dials.hint; size: 18; color: hud.voidInk }
                }
            }

            // Revs in steps over the speed
            Item {
                visible: !hud.analog
                x: 203
                width: 284
                height: hud.clusterH

                Row {
                    id: steps

                    readonly property var lit: hud.analog ? [] : (hud.model.rpm, hud.model.revLights(22))

                    y: 18
                    spacing: 3
                    Repeater {
                        model: 22
                        Slanted {
                            required property int index
                            readonly property color lamp: steps.lit[index] ?? "transparent"
                            width: (284 - 63) / 22
                            height: 10
                            fill: lamp.a > 0 ? lamp : "#1affffff"
                        }
                    }
                }
                Column {
                    id: speeds
                    x: 104 - width
                    y: 42
                    spacing: 4
                    Tight { objectName: "gtSpeed"; x: parent.width - width; text: hud.model.speed; size: 56; tracking: -0.03 }
                    Word { x: parent.width - width; text: hud.model.speedUnit }
                }
                Gear { x: 284 - width; y: 38 }
            }

            // Or round
            Item {
                id: round

                readonly property var plan: hud.games.dial
                readonly property real most: plan.top ?? 8000
                readonly property real red: plan.red ?? 7000
                readonly property bool over: hud.model.engineRpm >= red
                readonly property color needle: dials.shift ? hud.cyan : over ? Ui.Theme.crimson : hud.volt

                function angle(rpm) {
                    return -135 + 270 * Math.max(0, Math.min(1, rpm / most));
                }

                visible: hud.analog
                x: 195
                width: 300
                height: hud.clusterH

                Item {
                    id: face

                    // Of 200 units, drawn 178 wide
                    x: (300 - 178 - 8 - roundGear.width) / 2
                    y: hud.clusterH + 4 - 178
                    width: 200
                    height: 200
                    scale: 0.89
                    transformOrigin: Item.TopLeft

                    Rectangle { x: 4; y: 4; width: 192; height: 192; radius: 96; antialiasing: true; color: "#eb08090d"; border.width: 1; border.color: "#24f5f7fa" }
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        Arc { cx: 100; cy: 100; r: 89; from: round.angle(round.red); to: 135; strokeWidth: 5; strokeColor: Ui.Theme.crimson }
                        Arc { cx: 100; cy: 100; r: 95; from: 0; to: 360; strokeWidth: 3; strokeColor: dials.shift ? hud.cyan : "transparent" }
                    }
                    Repeater {
                        model: hud.analog ? Math.floor(round.most / ((round.plan.step ?? 1000) / 2) + 1e-6) + 1 : 0

                        Rectangle {
                            required property int index
                            readonly property real rpm: index * (round.plan.step ?? 1000) / 2
                            readonly property bool major: index % 2 === 0
                            readonly property bool hot: rpm >= round.red - 1e-3

                            x: 100 - width / 2
                            y: 14
                            width: major ? 2.2 : 1.2
                            height: major ? 12 : 7
                            antialiasing: true
                            color: Ui.Theme.alpha(hot ? Ui.Theme.crimson : hud.chalk, major ? 0.9 : 0.35)
                            transform: Rotation { origin.x: width / 2; origin.y: 86; angle: round.angle(rpm) }
                        }
                    }
                    Repeater {
                        model: hud.analog ? round.plan.marks ?? [] : []

                        Mono {
                            required property var modelData
                            readonly property real turn: round.angle(modelData.at) * Math.PI / 180

                            x: 100 + 61 * Math.sin(turn) - width / 2
                            y: 104 - 61 * Math.cos(turn) - baselineOffset
                            text: modelData.text
                            size: 12
                            weight: 700
                            color: modelData.at >= round.red - 1e-3 ? Ui.Theme.crimson : hud.fog
                        }
                    }
                    Mono { x: 100 - width / 2; y: 74 - baselineOffset; text: "×1000 rpm"; size: 9; weight: 700; tracking: 0.12; color: hud.slate }
                    Mono { x: 100 - width / 2; y: 144 - baselineOffset; text: hud.model.speed; size: 30 }
                    Mono { x: 100 - width / 2; y: 160 - baselineOffset; text: hud.model.speedUnit; size: 9; weight: 700; tracking: 0.12; font.capitalization: Font.AllUppercase; color: hud.slate }
                    Rectangle {
                        x: 98.5
                        y: 16
                        width: 3
                        height: 98
                        antialiasing: true
                        color: round.needle
                        transform: Rotation { origin.x: 1.5; origin.y: 84; angle: round.angle(hud.model.engineRpm) }
                    }
                    Rectangle { x: 92; y: 92; width: 16; height: 16; radius: 8; antialiasing: true; color: hud.titanium; border.width: 2; border.color: round.needle }
                }
                Gear { id: roundGear; x: face.x + 178 + 8; y: hud.clusterH - 16 - 60; size: 60; figure: 48 }
            }

            // The engine's revs, and its boost
            Column {
                x: 513
                anchors.verticalCenter: parent.verticalCenter
                width: 126
                spacing: 10

                Row {
                    spacing: 6
                    Tight {
                        text: Math.round(hud.model.engineRpm)
                        size: 22
                        color: dials.shift ? hud.cyan : hud.model.engineRpm >= 0.94 * (hud.games.dial.red ?? 1e9) ? Ui.Theme.crimson : hud.chalk
                    }
                    Word { y: 10; text: "rpm" }
                }
                Column {
                    id: boost

                    readonly property real bar: hud.games.boost.bar ?? 0
                    readonly property real zero: 1 / 3.5
                    readonly property real at: Math.max(0, Math.min(1, (bar + 1) / 3.5))

                    objectName: "gtBoost"
                    visible: hud.games.boost.bar !== undefined
                    width: parent.width
                    spacing: 6

                    Item {
                        width: parent.width
                        height: 13
                        Word { y: 3; text: "Boost" }
                        Row {
                            x: parent.width - width
                            spacing: 4
                            Tight { text: hud.games.boost.text ?? ""; size: 13 }
                            Tight { y: 3; text: "×100 kPa"; size: 10; color: hud.slate }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 5
                        color: hud.titanium
                        Rectangle { x: parent.width * Math.min(boost.zero, boost.at); width: parent.width * Math.abs(boost.at - boost.zero); height: 5; color: boost.at >= boost.zero ? Ui.Theme.info : "#99c5cbd8" }
                        Rectangle { x: parent.width * boost.zero; y: -3; width: 1; height: 11; color: hud.chalk }
                    }
                }
            }
        }
    }
}
