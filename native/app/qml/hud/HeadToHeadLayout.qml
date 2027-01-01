// After h2h-iracing by emilioSp and contributors (https://github.com/emilioSp/h2h-iracing), under the MIT licence, by way of the
// web version's HeadToHeadHud.tsx; see THIRD_PARTY_NOTICES.md.
import QtQuick
import LibreCorsa.Native
import "../ui" as Ui
import "power.js" as Power

// The two cars that matter. Top left the car ahead, the player between the gap and the last lap's difference to each, and the car
// behind; in practice the player with the running lap. Top centre the delta; top right the weather; bars at the sides while a car
// is alongside; bottom left the fuel; bottom centre the electronics round the gear, under fifteen rev lights.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property QtObject tables: model.tables
    readonly property bool roomy: width >= 1280
    readonly property bool strip: racing && width >= 768 && (settings["hud.deltaBar"] ?? true)
    readonly property color ground: "#e60d0d0d"
    readonly property color card: "#e6161616"
    readonly property color line: "#2a2a2a"
    readonly property color dim: "#888888"
    readonly property color yellow: "#facc15"

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: cells.height
    bottomWidth: cells.width
    leftTaken: fuel.visible ? fuel.height : 0
    topEnd: strip ? middle.y + (middle.height + 5) * fit : 0
    extraY: edge + (corner.height + 8) * fit
    extraWidth: corner.width
    ownRadar: true

    component Word: Text {
        property real size: 12
        property int weight: Font.Bold
        property real tracking: 0

        color: "white"
        font.family: "Courier New"
        font.pixelSize: size
        font.weight: weight
        font.letterSpacing: tracking * size
    }
    component Caption: Word { size: hud.roomy ? 10 : 9; tracking: 0.2; color: hud.dim; font.capitalization: Font.AllUppercase }

    // ---- Top left: the duel, or the player alone ----
    readonly property real lap_: roomy ? 124 : 80
    /// A figure over its caption. A new one is yellow for 8 s, unless it is another driver's
    component Stat: Item {
        id: stat

        property string value
        property string word
        property color ink: "white"
        /// Whose it is: with another one the value is no news
        property var whose
        property bool pulses: false
        property bool fresh: false
        property string before: ""
        property var whoseBefore

        function look() {
            if (whose !== whoseBefore) {
                news.stop();
                fresh = false;
            } else if (pulses && value !== before) {
                fresh = !value.startsWith("-") && value !== "N/A" && value !== "";
                if (fresh)
                    news.restart();
            }
            whoseBefore = whose;
            before = value;
        }
        onValueChanged: look()
        onWhoseChanged: look()
        Component.onCompleted: {
            whoseBefore = whose;
            before = value;
            fresh = false;
        }

        width: hud.lap_
        Timer { id: news; interval: 8000; onTriggered: stat.fresh = false }
        Item {
            anchors.centerIn: parent
            width: parent.width
            height: (hud.roomy ? 20 : 14) + 4 + (hud.roomy ? 10 : 9)
            Word {
                id: figure
                anchors.horizontalCenter: parent.horizontalCenter
                y: (hud.roomy ? 10 : 7) - height / 2
                size: hud.roomy ? 20 : 14
                text: stat.value
                color: stat.fresh && stat.pulses && stat.word !== "Delta lap" ? hud.yellow : stat.ink
                SequentialAnimation on opacity {
                    running: stat.fresh
                    loops: Animation.Infinite
                    alwaysRunToEnd: true
                    NumberAnimation { to: 0.5; duration: 1000; easing.type: Easing.InOutQuad }
                    NumberAnimation { to: 1; duration: 1000; easing.type: Easing.InOutQuad }
                }
            }
            Caption { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height - (hud.roomy ? 5 : 4.5) - height / 2; text: stat.word }
        }
    }
    /// Name and place, best and last lap
    component Driver: Item {
        id: driver

        property var car: ({})
        property string place
        width: parent ? parent.width : 0
        Word { x: hud.roomy ? 14 : 10; y: parent.height / 4 - height / 2; text: driver.car.code ?? ""; size: hud.roomy ? 19 : 14 }
        Word { x: hud.roomy ? 14 : 10; y: parent.height * 3 / 4 - height / 2; text: driver.place; size: hud.roomy ? 17 : 13 }
        Stat { x: parent.width - 2 * hud.lap_; height: parent.height; word: "Best"; value: driver.car.best ?? ""; whose: driver.car.code; pulses: true }
        Stat { x: parent.width - hud.lap_; height: parent.height; word: "Last"; value: driver.car.last ?? ""; whose: driver.car.code; pulses: true }
    }
    /// The gap to a neighbour, and what the last lap brought
    component Gap: Item {
        id: gap

        property var car: ({})
        readonly property string told: car?.gap ?? "N/A"
        readonly property string delta: car?.delta ?? "N/A"
        width: parent ? parent.width : 0
        Stat { objectName: "h2hGap"; x: parent.width - 2 * hud.lap_; height: parent.height; word: "Gap"; value: gap.told; ink: gap.told === "N/A" ? hud.dim : hud.yellow }
        Stat { x: parent.width - hud.lap_; height: parent.height; word: "Delta lap"; value: gap.delta; whose: gap.car?.code; pulses: true; ink: gap.delta === "N/A" ? hud.dim : gap.car?.slower > 0 ? Ui.Theme.loss : Ui.Theme.gain }
    }
    component Card: Rectangle {
        id: rival

        property var car
        property string nobody
        width: corner.width
        height: hud.roomy ? 64 : 52
        color: hud.card
        Driver { visible: rival.car !== undefined && rival.car !== null; height: parent.height; car: rival.car ?? ({}); place: "P" + (rival.car?.place ?? "") }
        Word { visible: rival.car === undefined || rival.car === null; anchors.centerIn: parent; text: rival.nobody; size: hud.roomy ? 15 : 12; weight: Font.Normal; tracking: 0.25; color: hud.dim; font.capitalization: Font.AllUppercase }
    }

    Corner {
        id: corner

        sheet: hud
        part: "top-left"
        width: hud.roomy ? 420 : 264
        height: stack.height

        Column {
            id: stack

            readonly property var duel: hud.others.duel

            width: parent.width

            Rectangle {
                objectName: "h2hClock"
                visible: hud.racing && stack.duel.timeLeft !== undefined
                width: parent.width
                height: hud.roomy ? 40 : 32
                color: hud.ground
                Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: hud.line }
                Caption { x: hud.roomy ? 14 : 10; anchors.verticalCenter: parent.verticalCenter; text: "Time left" }
                Word { x: parent.width - (hud.roomy ? 14 : 10) - width; anchors.verticalCenter: parent.verticalCenter; text: stack.duel.timeLeft ?? ""; size: hud.roomy ? 20 : 14 }
            }
            Card { objectName: "h2hAhead"; visible: hud.racing; car: stack.duel.ahead; nobody: "Race leader" }
            Rectangle {
                id: band

                objectName: "h2hOwn"
                /// Its two lines at the ends are its own
                readonly property real part: (height - 10) / (hud.racing ? 4 : 3)

                width: parent.width
                height: hud.racing ? (hud.roomy ? 136 : 112) : (hud.roomy ? 104 : 88)
                color: "#eb1a1a2e"
                Rectangle { width: parent.width; height: 1; color: "#3a3a6a" }
                Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: "#3a3a6a" }
                Gap { visible: hud.racing; y: 5; height: band.part; car: stack.duel.ahead }
                Driver {
                    y: 5 + (hud.racing ? band.part : 0)
                    height: 2 * band.part
                    car: hud.racing ? { code: stack.duel.code ?? "You", best: stack.duel.best, last: stack.duel.last } : { code: "You", best: hud.others.best, last: hud.others.last }
                    place: hud.racing ? "P" + (stack.duel.place ?? "") : "Lap " + (hud.others.lap.lap ?? 1)
                }
                Gap { visible: hud.racing; y: 5 + 3 * band.part; height: band.part; car: stack.duel.behind }
                Stat { objectName: "h2hRunning"; visible: !hud.racing; x: parent.width - 2 * hud.lap_; y: 5 + 2 * band.part; height: band.part; word: hud.model.lapInvalid ? "Invalid" : "Lap"; value: hud.others.running; ink: hud.model.lapInvalid ? Ui.Theme.loss : "white" }
                Stat { visible: !hud.racing; x: parent.width - hud.lap_; y: 5 + 2 * band.part; height: band.part; word: "Delta"; value: hud.others.delta; ink: hud.others.delta === "N/A" ? hud.dim : hud.others.bar.gain ? Ui.Theme.gain : Ui.Theme.loss }
            }
            Card { objectName: "h2hBehind"; visible: hud.racing; car: stack.duel.behind; nobody: "Last place" }
        }
    }

    // ---- Top centre: the delta in a race ----
    Corner {
        id: middle

        objectName: "h2hDelta"
        sheet: hud
        part: "top-center"
        visible: hud.strip
        width: 228
        height: 38
        Rectangle { anchors.fill: parent; color: hud.ground; border.width: 1; border.color: hud.line }
        component Told: Word { y: 13 - height / 2 }
        Told { id: word; x: 11; text: hud.model.lapInvalid ? "Invalid" : "Delta"; tracking: 0.12; color: hud.dim; font.capitalization: Font.AllUppercase }
        Told { x: word.x + word.width + (206 - word.width - width - best.width) / 2; text: hud.others.delta; color: hud.model.lapInvalid ? Ui.Theme.loss : hud.others.delta === "N/A" ? hud.dim : hud.others.bar.gain ? Ui.Theme.gain : Ui.Theme.loss }
        Told { id: best; x: 217 - width; text: hud.others.best; color: hud.dim }
        Rectangle {
            readonly property var bar: hud.others.bar
            x: 11
            y: 25
            width: 206
            height: 6
            color: hud.card
            border.width: 1
            border.color: hud.line
            Rectangle { x: 102.5; y: 1; width: 1; height: 4; color: hud.line }
            Rectangle {
                visible: parent.bar.known === true && parent.bar.width > 0.2
                x: 1 + 204 * (parent.bar.from ?? 50) / 100
                y: 1
                width: 204 * (parent.bar.width ?? 0) / 100
                height: 4
                color: parent.bar.gain ? Ui.Theme.gain : Ui.Theme.loss
            }
        }
    }

    // ---- Top right: the weather ----
    component Head: Row {
        id: head

        property string icon
        property alias text: said.text
        height: 14
        spacing: 6
        Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: head.icon; size: 14 }
        Word { id: said; anchors.verticalCenter: parent.verticalCenter; size: 11; weight: Font.Normal; tracking: 0.2; color: "#ccffffff"; font.capitalization: Font.AllUppercase }
    }
    Corner {
        objectName: "h2hWeather"
        sheet: hud
        part: "top-right"
        visible: hud.width >= 768
        width: 236
        height: 91
        Rectangle { anchors.fill: parent; color: hud.ground; border.width: 1; border.color: hud.line }
        component Warmth: Item {
            id: warm
            property string icon
            property string word
            property string value
            width: 117
            height: 50
            Head { anchors.horizontalCenter: parent.horizontalCenter; y: 8; icon: warm.icon; text: warm.word }
            Word { anchors.horizontalCenter: parent.horizontalCenter; y: 34 - height / 2; text: warm.value; size: 16 }
        }
        Warmth { x: 1; y: 1; icon: hud.others.weather.icon ?? ""; word: "Air"; value: hud.warmth(hud.day.airTemperature) }
        Warmth { x: 118; y: 1; icon: "conditions"; word: "Track"; value: hud.warmth(hud.day.roadTemperature) }
        Rectangle { x: 118; y: 1; width: 1; height: 50; color: hud.line }
        Rectangle { x: 1; y: 50; width: 234; height: 1; color: hud.line }
        Row {
            id: foot

            readonly property bool lights: hud.day.headlights || hud.day.headlightsFlash
            x: 1
            y: 51
            component Fact: Rectangle {
                id: fact
                property string word
                property string value
                property color ink: "white"
                width: foot.lights ? 78 : 117
                height: 39
                color: hud.card
                Rectangle { visible: fact.x > 0; width: 1; height: 39; color: hud.line }
                Word { anchors.horizontalCenter: parent.horizontalCenter; y: 11 - height / 2; text: fact.word; size: 10; weight: Font.Normal; tracking: 0.15; color: hud.dim; font.capitalization: Font.AllUppercase }
                Word { anchors.horizontalCenter: parent.horizontalCenter; y: 26 - height / 2; text: fact.value; color: fact.ink; font.capitalization: Font.AllUppercase }
            }
            Fact { word: "Surface"; value: hud.day.roadSurface; ink: value === "dry" ? "white" : value === "damp" ? hud.yellow : Ui.Theme.info }
            Fact { word: hud.others.weather.falls ? "Rain" : "Time"; value: hud.others.weather.falls ? hud.others.weather.rain + "%" : hud.day.timePasses ? hud.clock(hud.day.hour) : "Fixed" }
            Fact { visible: foot.lights; word: "Lights"; value: hud.day.headlightsFlash ? "Flash" : "On"; ink: hud.day.headlightsFlash ? hud.yellow : "white" }
        }
    }

    // ---- The sides: who is alongside, and how far up the car ----
    Row {
        id: spotter

        readonly property var sides: hud.others.sides
        objectName: "h2hSpotter"
        visible: (hud.settings["hud.radar"] ?? true) && ((sides.left ?? null) !== null || (sides.right ?? null) !== null)
        anchors.horizontalCenter: parent.horizontalCenter
        y: hud.mirrorEnd > 0 ? hud.mirrorEnd + (hud.strip ? 52 : 0) : hud.height * 0.18
        spacing: Math.min(hud.width * 0.46, 560)
        transform: PartMove { editor: hud.editor; target: spotter; part: "center" }

        component Side: Item {
            id: side

            property string word
            property var car
            readonly property bool there: (car ?? null) !== null
            width: name.width + 26
            height: 146
            Rectangle {
                width: parent.width
                height: 22
                radius: 11
                antialiasing: true
                color: side.there ? hud.yellow : hud.card
                border.width: 1
                border.color: side.there ? hud.yellow : "#1affffff"
                Word { id: name; anchors.centerIn: parent; text: side.word; color: side.there ? "#0d0d0d" : hud.dim }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 34
                width: 14
                height: 112
                radius: 7
                antialiasing: true
                color: "#cc000000"
                border.width: 1
                border.color: "#1affffff"
                Rectangle {
                    visible: side.there
                    x: 1
                    y: 1 + 110 * (1 - (side.car?.to ?? 0) / 100)
                    width: 12
                    height: 110 * ((side.car?.to ?? 0) - (side.car?.from ?? 0)) / 100
                    radius: 6
                    antialiasing: true
                    color: hud.yellow
                }
            }
        }
        Side { objectName: "h2hLeft"; word: "Left"; car: spotter.sides.left }
        Side { objectName: "h2hRight"; word: "Right"; car: spotter.sides.right }
    }

    // ---- Bottom left: the fuel ----
    Corner {
        id: fuel

        readonly property var now: hud.others.fuel
        readonly property bool flagged: now.flag !== undefined
        objectName: "h2hFuel"
        sheet: hud
        part: "bottom-left"
        visible: hud.width >= 1024 && now.some === true
        width: 288
        height: 129
        Rectangle { anchors.fill: parent; color: hud.ground; border.width: 1; border.color: hud.line }
        Rectangle { x: 1; y: 68; width: 286; height: 60; color: hud.card }
        Rectangle { x: 1; y: 67; width: 286; height: 1; color: hud.line }
        component Read: Item {
            id: read
            property string icon
            property string word
            property string value
            property string unit
            property color ink: "white"
            property real size: 20
            property int weight: Font.Black
            height: 60
            Head { anchors.horizontalCenter: parent.horizontalCenter; y: 10; icon: read.icon; text: read.word }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 30 + read.size / 2 - height / 2
                spacing: 2
                Word { id: big; text: read.value; size: read.size; weight: read.weight; color: read.ink }
                Word { visible: read.unit !== ""; anchors.baseline: big.baseline; text: read.unit; size: 11; color: hud.dim }
            }
        }
        Read { x: 1; y: 1; width: 143; icon: "fuel"; word: "Fuel level"; value: fuel.now.left ?? ""; unit: "kg"; size: 26 }
        Read { x: 144; y: 1; width: 143; icon: "time"; word: "Remaining"; value: fuel.now.remaining ?? ""; size: 18; weight: Font.Bold }
        Row {
            x: 1
            y: 68
            readonly property real part: fuel.flagged ? 286 / 3 : 143
            Read { width: parent.part; icon: "restart"; word: "Per lap"; value: fuel.now.perLap || "-.--"; unit: "kg" }
            Read { width: parent.part; icon: "flyingLap"; word: "Laps"; value: fuel.now.laps || "-.-" }
            Read { visible: fuel.flagged; width: parent.part; icon: "chequered"; word: "At flag"; value: fuel.now.flag ?? ""; unit: "kg"; ink: fuel.now.flagGood ? Ui.Theme.gain : Ui.Theme.loss }
        }
    }

    // ---- Bottom centre: the electronics round the gear ----
    component Metric: Rectangle {
        id: metric

        property string icon
        property string word
        property string value
        property string unit
        property color ink: "white"
        property color light: "transparent"
        property bool works: false
        property bool blinks: false
        width: 132
        height: 72
        color: works ? light : "transparent"
        border.width: 1
        border.color: works ? ink : hud.line
        SequentialAnimation on opacity {
            running: metric.works && metric.blinks
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { to: 0.5; duration: 1000; easing.type: Easing.InOutQuad }
            NumberAnimation { to: 1; duration: 1000; easing.type: Easing.InOutQuad }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 15
            height: 14
            spacing: 6
            Ui.Icon { anchors.verticalCenter: parent.verticalCenter; name: metric.icon; size: 14; colour: metric.ink }
            Word { anchors.verticalCenter: parent.verticalCenter; text: metric.word; size: 13; tracking: 0.25; color: metric.ink; font.capitalization: Font.AllUppercase }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 45 - height / 2
            spacing: 2
            Word { id: big; text: metric.value; size: 24; weight: Font.Black; color: metric.ink }
            Word { visible: metric.unit !== ""; anchors.baseline: big.baseline; text: metric.unit; size: 11; color: hud.dim }
        }
    }
    Corner {
        id: cells

        objectName: "h2hCells"
        sheet: hud
        part: "bottom-center"
        width: 402
        height: 163
        Rectangle { anchors.fill: parent; color: hud.ground; border.width: 1; border.color: hud.line }
        Row {
            id: lights

            readonly property var lit: (hud.model.rpm, hud.model.revLights(15))
            x: 9
            y: 9
            spacing: 3
            Repeater {
                model: 15
                Rectangle {
                    required property int index
                    readonly property color lit: lights.lit[index] ?? "transparent"
                    width: 342 / 15
                    height: 5
                    color: lit.a > 0 ? lit : hud.line
                }
            }
        }
        Row {
            id: metrics

            readonly property var tc: hud.model.electronics[0]
            readonly property var abs: hud.model.electronics[1]
            x: 1
            y: 18
            Column {
                Metric { objectName: "h2hAbs"; icon: "abs"; word: "ABS"; value: metrics.abs.off ? "Off" : metrics.abs.value; ink: "#ff1744"; light: "#33ff1744"; works: metrics.abs.working }
                Metric { icon: "brake"; word: "BB"; value: hud.tables.car.bias + "%" }
            }
            Rectangle {
                width: 136
                height: 144
                color: "transparent"
                border.width: 1
                border.color: hud.line
                readonly property color ink: hud.model.shift ? Ui.Theme.cyan : "white"
                Word { anchors.horizontalCenter: parent.horizontalCenter; y: 28 - height / 2; text: "Gear"; size: 13; tracking: 0.25; color: parent.ink; font.capitalization: Font.AllUppercase }
                Word { objectName: "h2hGear"; anchors.horizontalCenter: parent.horizontalCenter; y: 65 - height / 2; text: hud.model.gear; size: 56; weight: Font.Black; color: parent.ink }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: (flapWord.visible ? 104 : 107) - height / 2
                    spacing: 4
                    Word { id: speed; objectName: "h2hSpeed"; text: hud.model.speed; size: 22; weight: Font.Black }
                    Word { anchors.baseline: speed.baseline; text: hud.model.speedUnit; size: 11; color: hud.dim }
                }
                Word {
                    id: flapWord
                    readonly property var flaps: hud.model.flaps
                    objectName: "h2hFlaps"
                    visible: flaps.label !== undefined
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 119
                    text: flaps.label ?? ""
                    size: 10
                    tracking: 0.15
                    color: flaps.open || flaps.armed ? Ui.Theme.info : hud.dim
                }
            }
            Column {
                Metric { icon: "tractionControl"; word: "TC"; value: metrics.tc.off ? "Off" : metrics.tc.value; ink: "#448aff"; light: "#40448aff"; works: metrics.tc.working }
                Metric { objectName: "h2hBattery"; visible: hud.powered; icon: "ers"; word: "ERS"; value: Math.round(hud.power.charge ?? 0) + "%"; ink: hud.yellow; light: "#33facc15"; works: Power.pushes(hud.power) }
                Metric { visible: hud.others.fuel.some === true && !hud.powered; icon: "fuel"; word: "Fuel"; value: hud.others.fuel.left ?? ""; unit: "kg"; ink: hud.yellow; light: "#33facc15"; works: hud.others.fuel.last === true; blinks: true }
            }
        }
    }
}
