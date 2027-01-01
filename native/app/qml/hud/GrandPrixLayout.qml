// After the Grand Prix layout by adamikoo (https://github.com/adamikoo, AvgSpots), who designed it for LibreCorsa and gave it
// under the MIT licence, by way of the web version's GrandPrixHud.tsx; see THIRD_PARTY_NOTICES.md.
import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "../ui" as Ui
import "power.js" as Power

// Dark glass plates. Top left the session and six of the order, or the laps in practice; top right the circuit by sectors; bottom
// left the lap with its sectors and delta; bottom centre two rings joined by the gear, the fuel's and the speed's, with the
// tyres' heat at the sides; bottom right how worn the tyres are. The left ring has a hybrid's
// battery instead. Its other face, round an open car's halo, is left out.
HudLayout {
    id: hud

    readonly property var power: model.power
    readonly property bool powered: power.charge !== undefined
    readonly property QtObject others: model.others
    readonly property color ink: Ui.Theme.chalk
    readonly property color dim: Ui.Theme.slate
    readonly property color line: "#24ffffff"
    readonly property color faint: "#1fffffff"

    edge: Math.min(24, Math.max(14, width * 0.022))
    cornerEdge: edge
    bottomTaken: cluster.height
    bottomWidth: cluster.width
    leftTaken: lap.height
    rightTaken: wear.height
    menuOver: "right"
    extraY: edge + (session.height + 8) * fit
    extraWidth: session.width
    ownRadar: true

    component Word: Text {
        property real size: 12
        property int weight: 700
        property real tracking: 0

        color: hud.ink
        font.family: Ui.Theme.sans
        font.pixelSize: size
        font.weight: weight
        font.variableAxes: ({ "wght": weight })
        font.letterSpacing: tracking * size
        font.features: ({ "tnum": 1 })
    }
    component Figure: Word { font.family: Ui.Theme.mono }
    component Mid: Word { anchors.verticalCenter: parent.verticalCenter }
    component MidFigure: Figure { anchors.verticalCenter: parent.verticalCenter }
    /// Written round a place, as in a drawing: its middle, and the line that it stands on
    component Drawn: Word {
        property real cx
        property real base

        x: cx - width / 2
        y: base - baselineOffset
    }
    component DrawnFigure: Drawn { font.family: Ui.Theme.mono }
    component Plate: Rectangle {
        radius: 5
        color: "#d60b0e14"
        border.width: 1
        border.color: hud.line
        Ui.BoxShadow { anchors.fill: parent; radius: 5; offsetY: 14; blur: 36; colour: "#73000000" }
    }
    component Hoop: Arc { capStyle: ShapePath.RoundCap }

    // ---- Top left: the session and the order ----
    component Line: Rectangle {
        id: row

        property string place
        property string name
        property string letter
        property color letterInk
        property string time
        property bool own: false
        property color nameInk: hud.ink

        x: 1
        width: session.width - 2
        height: 24
        color: own ? "#24ffffff" : "transparent"
        Mid { x: 12; text: row.place; color: hud.dim }
        Mid { x: 38; text: row.name; color: row.nameInk }
        Mid { x: parent.width - 12 - gap.width - 8 - 16; text: row.letter; weight: 900; color: row.letterInk }
        MidFigure { id: gap; x: parent.width - 12 - width; text: row.time }
    }
    Corner {
        id: session

        objectName: "grandPrixSession"
        sheet: hud
        part: "top-left"
        width: Math.min(276, Math.max(220, hud.width * 0.21))
        height: 59 + 24 * (hud.racing ? hud.others.order.length : 2)

        Plate { anchors.fill: parent }
        Rectangle {
            x: 1
            y: 1
            width: parent.width - 2
            height: 30
            topLeftRadius: 4
            topRightRadius: 4
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#f5141822" }
                GradientStop { position: 1; color: "#e00c0f16" }
            }
            Rectangle {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 14
                height: 7
                radius: 1
                antialiasing: true
                color: "#e10600"
                transform: Shear { xFactor: -Math.tan(22 * Math.PI / 180); yFactor: 0 }
            }
            Mid { x: 31; text: "GP"; size: 11; weight: 900; tracking: 0.08; font.italic: true }
            Mid { objectName: "grandPrixTitle"; x: parent.width - 12 - width; text: hud.others.session; size: 11; weight: 800; tracking: 0.1 }
        }
        Rectangle { x: 1; y: 31; width: parent.width - 2; height: 1; color: hud.line }
        Rectangle {
            x: 1
            y: 32
            width: parent.width - 2
            height: 25
            color: "#0affffff"
            Mid {
                objectName: "grandPrixLaps"
                x: 12
                text: hud.others.lap.timed ? hud.others.clock : "LAP " + (hud.others.lap.lap ?? 1) + (hud.others.lap.of > 0 ? " / " + hud.others.lap.of : "")
                size: 11
                weight: 800
                tracking: 0.08
            }
            Mid { objectName: "grandPrixPlace"; x: parent.width - 12 - width; text: hud.racing ? "P" + hud.race.position : ""; size: 11; weight: 800; tracking: 0.08; color: hud.dim }
        }
        Rectangle { x: 1; y: 57; width: parent.width - 2; height: 1; color: hud.line }
        Column {
            x: 0
            y: 58
            visible: hud.racing
            Repeater {
                model: hud.others.order.length

                Line {
                    required property int index
                    readonly property var car: hud.others.order[index] ?? ({})

                    objectName: "grandPrixRow"
                    place: car.position ?? ""
                    name: car.code ?? ""
                    letter: car.letter ?? ""
                    letterInk: car.ink ?? "transparent"
                    time: car.gap ?? ""
                    own: car.player === true
                }
            }
        }
        Column {
            y: 58
            visible: !hud.racing
            Line { place: "1"; name: "YOU"; letter: hud.others.compound.letter ?? ""; letterInk: hud.others.compound.colour ?? "transparent"; time: hud.others.best; own: true }
            Line { objectName: "grandPrixLast"; place: "2"; name: "LAST LAP"; nameInk: Ui.Theme.fog; letter: hud.others.compound.letter ?? ""; letterInk: hud.others.compound.colour ?? "transparent"; time: hud.others.last }
        }
    }

    // ---- Top right: the circuit ----
    Corner {
        objectName: "grandPrixMap"
        sheet: hud
        part: "top-right"
        visible: hud.model.mapPath !== ""
        width: 206
        height: 156

        Plate { anchors.fill: parent }
        TrackMap {
            anchors.centerIn: parent
            model: hud.model
            boxWidth: 188
            boxHeight: 138
            padUnits: 60
            localSize: 138
            lineWidth: 24 * haloUnit
            roadWidth: 40 * haloUnit
            roadShade: 0.6
            startWidth: 12 * haloUnit
            startReach: 26 * haloUnit
            startRim: false
            plainDot: 20 * haloUnit
            rim: 7 * haloUnit
            ownDot: 26 * haloUnit
            halo: true
            ring: 0.12
            numbered: () => false
            // The sector under way in its full colour
            lineColour: "transparent"
            sectorColours: [Ui.Theme.cyan, hud.volt, Ui.Theme.pink].map((c, i) => Ui.Theme.alpha(c, (hud.others.lap.sector ?? 1) === i + 1 ? 1 : 0.45))
        }
    }

    // ---- Over the cluster: the radar ----
    RadarItem {
        id: radar

        objectName: "grandPrixRadar"
        opacity: (hud.settings["hud.radar"] ?? true) ? hud.model.radarOpacity : 0
        visible: opacity > 0
        width: 168
        height: 168
        x: (hud.width - width) / 2
        // Clear of the cluster, however large that is
        y: hud.height - Math.max(112, hud.edge + cluster.height * hud.fit + 4) - height
        detail: Screen.devicePixelRatio
        model: hud.model
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }

        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutQuad } }
    }

    // ---- Bottom left: the lap ----
    Corner {
        id: lap

        objectName: "grandPrixLap"
        sheet: hud
        part: "bottom-left"
        width: Math.min(290, Math.max(230, hud.width * 0.22))
        height: 85

        Plate { anchors.fill: parent }
        Repeater {
            model: 3

            Rectangle {
                id: pip

                required property int index
                readonly property var read: hud.model.tables.sectors[index] ?? ({ state: "toCome" })

                objectName: "grandPrixSector"
                x: 5 + index * (width + 2)
                y: 5
                width: (lap.width - 14) / 3
                height: 12
                radius: 2
                color: read.state === "done" ? read.colour : read.state === "running" ? "#38bdf8" : hud.faint
                Word { anchors.centerIn: parent; text: "S" + (pip.index + 1); size: 9; weight: 800; tracking: 0.1; color: "white" }
            }
        }
        Word {
            x: 13
            y: 42.5 - baselineOffset
            text: hud.others.lap.timed ? hud.others.clock : hud.others.lap.of > 0 ? hud.others.lap.lap + "/" + hud.others.lap.of : "L" + (hud.others.lap.lap ?? 1)
            size: 13
            weight: 800
            tracking: 0.06
            color: hud.dim
        }
        Figure { objectName: "grandPrixClock"; x: parent.width - 13 - width; y: 42.5 - baselineOffset; text: hud.model.lapClock; size: 18; weight: 800; color: hud.model.lapInvalid ? Ui.Theme.loss : "#f8fafc" }
        Rectangle { x: 1; y: 56; width: parent.width - 2; height: 1; color: hud.line }
        Item {
            x: 1
            y: 57
            width: parent.width - 2
            height: 27
            Rectangle {
                objectName: "grandPrixFill"
                visible: hud.others.bar.known === true
                width: parent.width * (hud.others.bar.width ?? 0) / 100
                height: 27
                bottomLeftRadius: 4
                bottomRightRadius: width > parent.width - 4 ? 4 : 0
                opacity: 0.42
                color: hud.others.bar.gain ? Ui.Theme.gain : Ui.Theme.loss
            }
            Mid { x: 12; text: "DELTA"; weight: 800; tracking: 0.06; color: Ui.Theme.fog }
            MidFigure { objectName: "grandPrixDelta"; x: parent.width - 12 - width; text: hud.model.delta; weight: 800; tracking: 0.06; color: hud.model.deltaColor }
        }
    }

    // ---- Bottom centre: the two rings ----
    Corner {
        id: cluster

        readonly property var revs: hud.others.revs
        readonly property var fuel: hud.others.fuel
        readonly property bool shift: revs.shift === true
        readonly property color amber: "#fbbf24"
        readonly property color ink: !hud.powered ? amber : hud.power.charge > 35 ? "#d9f99d" : hud.power.charge > 15 ? "#fde047" : "#ef4444"
        readonly property bool pushes: Power.pushes(hud.power) || hud.model.flaps.open === true

        objectName: "grandPrixCluster"
        sheet: hud
        part: "bottom-center"
        width: 396
        height: 108

        // In the drawing's own places, whose left edge is at -40
        Item {
            x: 40

            component Heat: Rectangle {
                id: heat

                required property int side

                y: 29
                width: 34
                height: 48
                radius: 6
                color: "#cc0a0c10"
                border.width: 0.9
                border.color: "#2effffff"
                Drawn { cx: 17; base: 11; text: hud.day.fahrenheit ? "°F" : "°C"; size: 7; weight: 800; tracking: 0.11; color: "#e2e8f0" }
                Repeater {
                    model: 2
                    DrawnFigure {
                        required property int index
                        readonly property var tyre: hud.others.tyres[index * 2 + heat.side] ?? ({})
                        cx: 17
                        base: 24 + index * 16
                        text: tyre.temp ?? ""
                        size: 11
                        weight: 900
                        color: tyre.colour ?? "transparent"
                    }
                }
            }
            Heat { side: 0; x: -31 }
            Heat { side: 1; x: 313 }
            Shape {
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 1
                    strokeColor: "#3dffffff"
                    fillColor: "#9e0a0c10"
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: "M 54 12 A 42 42 0 1 0 88 78 L 106 78 L 116 92 L 200 92 L 210 78 L 228 78 A 42 42 0 1 0 262 12 A 42 42 0 0 0 226 32 L 202 32 L 192 22 L 124 22 L 114 32 L 90 32 A 42 42 0 0 0 54 12 Z" }
                }
            }
            Repeater {
                model: 15
                Rectangle {
                    required property int index
                    x: 128 + index * 4.28 - 1.15
                    y: 27.35
                    width: 2.3
                    height: 2.3
                    radius: 1.15
                    antialiasing: true
                    color: index >= Math.round((cluster.revs.share ?? 0) * 15) ? "#29ffffff" : index < 5 ? "#22c55e" : index < 10 ? "#ef4444" : "#38bdf8"
                }
            }
            Shape {
                id: rings

                // 0.72 of the way round, open at the bottom
                readonly property real first: -130
                readonly property real whole: 259.2
                readonly property real fuel: hud.powered ? hud.power.charge / 100 : Math.max(0, Math.min(1, parseFloat(cluster.fuel.left) / 100 || 0))
                readonly property real revs: cluster.revs.dial ?? 0

                preferredRendererType: Shape.CurveRenderer
                Hoop { cx: 54; cy: 54; r: 36; from: rings.first; to: rings.first + rings.whole; strokeWidth: 5; strokeColor: "#1fffffff" }
                // It glows
                Hoop { cx: 54; cy: 54; r: 36; from: rings.first; to: rings.first + rings.whole * rings.fuel; strokeWidth: 11; strokeColor: rings.fuel > 0 ? Ui.Theme.alpha(cluster.ink, 0.16) : "transparent" }
                Hoop { cx: 54; cy: 54; r: 36; from: rings.first; to: rings.first + rings.whole * rings.fuel; strokeWidth: 5.5; strokeColor: rings.fuel > 0 ? cluster.ink : "transparent" }
                Hoop { cx: 262; cy: 54; r: 36; from: rings.first; to: rings.first + rings.whole; strokeWidth: 2; strokeColor: "#29ffffff" }
                Hoop { cx: 262; cy: 54; r: 36; from: rings.first; to: rings.first + rings.whole * rings.revs; strokeWidth: 2.5; strokeColor: rings.revs > 0 ? "white" : "transparent" }
            }
            Drawn { cx: 54; base: 44; text: hud.powered ? "BATT" : "FUEL"; size: 8; tracking: 0.125; color: "#cbd5e1" }
            Drawn { objectName: "grandPrixFuel"; cx: 54; base: 64; text: hud.powered ? Math.round(hud.power.charge) + "%" : Math.round(parseFloat(cluster.fuel.left) || 0); size: 20; weight: 900; color: cluster.ink }
            Rectangle {
                x: 49
                y: 88
                width: 10
                height: 10
                radius: 5
                antialiasing: true
                color: "#e60a0c10"
                border.width: 1
                border.color: cluster.ink
                Rectangle { anchors.centerIn: parent; width: 3.6; height: 3.6; radius: 1.8; antialiasing: true; color: cluster.ink }
            }
            Drawn { objectName: "grandPrixGear"; cx: 158; base: 67; text: hud.model.gear; size: 38; weight: 900; color: cluster.shift ? Ui.Theme.cyan : "white" }
            Rectangle { x: 118; y: 85; width: 80; height: 2.5; radius: 1.2; color: hud.faint }
            Rectangle { x: 158; y: 85; width: cluster.pushes ? 40 : 32; height: 2.5; radius: 1.2; color: cluster.pushes ? "#22d3ee" : "#a3e635" }
            Drawn { cx: 262; base: 39; text: hud.model.speedUnit.toUpperCase(); size: 7.5; tracking: 0.133; color: "#94a3b8" }
            Drawn { objectName: "grandPrixSpeed"; cx: 262; base: 57; text: hud.model.speed; size: 21; weight: 900; color: "white" }
            Drawn { cx: 262; base: 67; text: "RPM"; size: 6.5; tracking: 0.154; color: "#94a3b8" }
            DrawnFigure { cx: 262; base: 78; text: Math.round(hud.model.engineRpm); size: 11; weight: 800; color: "#e2e8f0" }
        }
    }

    // ---- Bottom right: how worn the tyres are ----
    Corner {
        id: wear

        objectName: "grandPrixWear"
        sheet: hud
        part: "bottom-right"
        width: 210
        height: 107 + (hud.powered ? 23 : 0)

        Plate { anchors.fill: parent }
        Rectangle { width: 210; height: 2; radius: 1; color: Ui.Theme.crimson }
        Item {
            readonly property bool overtakes: Power.overtakes(hud.power)
            objectName: "grandPrixBattery"
            visible: hud.powered
            x: 1
            y: 106
            width: 208
            height: 23
            Rectangle { width: 208; height: 23; bottomLeftRadius: 4; bottomRightRadius: 4; color: Ui.Theme.alpha(Ui.Theme.carbon, 0.95) }
            Rectangle { width: 208; height: 1; color: "#1affffff" }
            Mid { x: 10; text: parent.overtakes ? "OVERTAKE" : hud.power.boosts ? "BOOST" : "DEPLOY"; size: 10; weight: 800; tracking: 0.08; color: parent.overtakes || hud.power.boosts ? Ui.Theme.caution : Ui.Theme.slate }
            MidFigure { x: 198 - width; text: "ERS " + Math.round(hud.power.charge ?? 0) + "%"; size: 10; weight: 800; tracking: 0.08 }
        }
        Rectangle { x: 1; y: 2; width: 208; height: 104; bottomLeftRadius: 4; bottomRightRadius: 4; color: Ui.Theme.alpha(Ui.Theme.void_, 0.9) }
        Item {
            x: 1
            y: 2
            scale: 208 / 196
            transformOrigin: Item.TopLeft
            Shape {
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: 1
                    strokeColor: "#47ffffff"
                    fillColor: "#0fffffff"
                    PathSvg { path: "M 86 14 L 110 14 L 112 22 L 104 24 L 106 44 L 116 54 L 114 78 L 106 86 L 90 86 L 82 78 L 80 54 L 90 44 L 92 24 L 84 22 Z" }
                }
            }
            Repeater {
                model: 4

                Item {
                    id: wheel

                    required property int index
                    readonly property bool atRight: index % 2 === 1
                    readonly property bool rear: index > 1
                    readonly property var tyre: hud.others.tyres[index] ?? ({ wear: 0, wearColour: "transparent" })
                    readonly property real life: Math.max(0, Math.min(1, (100 - tyre.wear) / 100))

                    Rectangle { x: wheel.atRight ? 114 : wheel.rear ? 74 : 75; y: wheel.rear ? 65 : 21; width: wheel.rear ? 8 : 7; height: wheel.rear ? 16 : 14; radius: 1.5; opacity: 0.85; color: wheel.tyre.wearColour }
                    Shape {
                        x: wheel.atRight ? 162 : 34
                        y: wheel.rear ? 74 : 24
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath { strokeWidth: 2.5; strokeColor: hud.faint; fillColor: "#73000000"; PathAngleArc { radiusX: 15; radiusY: 15; startAngle: 0; sweepAngle: 360 } }
                        Arc { r: 15; from: 0; to: Math.min(359.9, wheel.life * 360); strokeWidth: 2.5; strokeColor: wheel.life > 0 ? wheel.tyre.wearColour : "transparent" }
                    }
                    DrawnFigure { objectName: "grandPrixWorn"; cx: wheel.atRight ? 162 : 34; base: (wheel.rear ? 74 : 24) + 3.5; text: wheel.tyre.wear + "%"; size: 9.5; weight: 800; color: "#f8fafc" }
                }
            }
            Drawn { cx: 34; base: 52; text: "TYRE WEAR"; size: 8; weight: 800; tracking: 0.0375; color: "#94a3b8" }
            Drawn { cx: 162; base: 52; text: "TYRE WEAR"; size: 8; weight: 800; tracking: 0.0375; color: "#94a3b8" }
        }
    }
}
