import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import LibreCorsa.Native
import "ui" as Ui
import "garage" as Garage
import "race" as Race

// The web version's default HUD layout, Blade (BladeHud.tsx), the instrument across the bottom centre
// (tyres, fuel, speed, the raised gear tile with the rev lights closing in on it, the delta to the best lap, the revs,
// the electronics), the lap timing with its three sectors top right, the order window and the circuit's map top left.
// Hard plates only: no radius, no blur. Sizes are the web's CSS pixels, scaled as its
// `useBladeFit` scales them; colours are its palette (globals.css). The readings are HudModel's (hud_model.hpp).
Item {
    id: hud

    required property QtObject model
    /// The in-car menu's (MfdModel), and the keys and buttons that it shows (ControlBindings)
    required property QtObject mfd
    required property QtObject bindings
    /// The player's settings (SceneControls::settingValues)
    required property var settings
    /// The race against the computer's drivers (RaceModel), while `racing`
    required property QtObject race
    property bool racing: false
    property bool paused: false
    /// The hour and the weather are SceneControls'
    required property QtObject day
    /// The odometer, for testing (SceneControls::odometerShown)
    property bool odometerShown: false
    /// The strength that the force's meter suggests, for this car
    signal forceTaken

    /// The car's class, in words and as a badge's colour
    property string className
    property string classColour: "amber"
    /// Where the top centre is free from (px): under what else is drawn there
    property real topTaken: 0
    /// The mirror at the top of the screen, which the scene draws (SceneControls::mirrorPlace)
    property rect mirror
    /// Down to where a race's start has the top centre (px)
    property real startEnd: 0
    /// Under the mirror
    readonly property real mirrorEnd: mirror.height > 0 ? mirror.y + mirror.height + 10 : 0

    /// Of the odometer
    readonly property real odometerTop: Math.max(edge, mirrorEnd)

    // useBladeFit: past 2.4:1 the HUD keeps to a centred frame, and it shrinks with a smaller screen to 0.9
    readonly property real frameW: Math.min(width, height * 2.4)
    // Times the player's own size
    readonly property real fit: Math.round(Math.min(1, Math.max(0.9, Math.min(frameW / 1920, height / 900))) * 50) / 50
                                * settings["hud.scale"]
    // EDGE: clamp(14px, 1.67cqw, 32px)
    readonly property real edge: Math.min(32, Math.max(14, width * 0.0167))

    // CORNER_EDGE: the bottom corners sit a little closer to the side
    readonly property real cornerEdge: Math.min(20, Math.max(10, width * 0.0104))

    readonly property color volt: "#ccff00"
    readonly property color cyan: "#00e5ff"
    readonly property color voidInk: "#08090d"
    readonly property color plate: "#e608090d" // void at 90 %
    readonly property color deep: "#f508090d" // void at 96 %
    readonly property color titanium: "#1b1f2b"
    readonly property color slate: "#8e96aa"
    readonly property color chalk: "#f5f7fa"
    readonly property color fog: "#c5cbd8"
    readonly property color loss: "#ff2a3c"
    // The skew of every slanted part: -12°
    readonly property real slant: Math.tan(12 * Math.PI / 180)

    readonly property string monoFamily: mono.name

    FontLoader {
        id: mono
        source: "qrc:/fonts/geist-mono.woff2"
    }
    FontLoader {
        id: display
        source: "qrc:/fonts/chakra-petch-700-italic.woff2"
    }

    readonly property var viewNames: ({ cockpit: "Cockpit", dash: "Dash", tv_pod: "T-cam", hood: "Hood", nose: "Nose",
                                        chase_close: "Chase close", chase: "Chase", chase_far: "Chase far", around: "Around the car",
                                        cockpit_shoulder: "Shoulder", chase_low: "Chase low", helicopter: "Helicopter" })

    function clock(hour) {
        const minutes = Math.round(hour * 60) % (24 * 60);
        return String(Math.floor(minutes / 60)).padStart(2, "0") + ":" + String(minutes % 60).padStart(2, "0");
    }
    function warmth(degrees) {
        return Math.round(day.fahrenheit ? degrees * 9 / 5 + 32 : degrees) + "°";
    }

    // Text in the HUD's mono face (lc-mono, tabular figures) at a weight of its variable font
    component Mono: Text {
        property int weight: 600
        property real tracking: 0
        font.family: mono.name
        property real size: 16
        font.pixelSize: size
        font.variableAxes: ({ "wght": weight })
        font.features: ({ "tnum": 1 })
        font.letterSpacing: size * tracking
        color: hud.chalk
    }
    // A label: 10 px, bold, tracked 0.16 em, upper case, slate (LBL)
    component Label: Mono {
        size: 10
        weight: 700
        tracking: 0.16
        font.capitalization: Font.AllUppercase
        color: hud.slate
    }
    // Text whose box is only as high as its size (leading-none)
    component Tight: Mono {
        height: size
        verticalAlignment: Text.AlignVCenter
    }
    component TightLabel: Label {
        height: size
        verticalAlignment: Text.AlignVCenter
    }
    // A pedal: what the electronics let through, and above it, striped, what they took (PedalBars' Bar)
    component PedalBar: Column {
        id: pedal
        property string name
        property real asked
        property real through
        property bool works
        property color ink
        spacing: 4

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 12
            height: 64
            radius: 2
            color: "#12ffffff"
            border.width: 1
            border.color: "#0dffffff"
            clip: true
            Rectangle {
                width: parent.width
                height: parent.height * pedal.through
                y: parent.height - height
                color: pedal.ink
            }
            Item {
                id: taken
                objectName: "hudPedalCut"
                visible: pedal.asked - pedal.through > 0.005
                width: parent.width
                height: parent.height * Math.max(0, pedal.asked - pedal.through)
                y: parent.height * (1 - pedal.asked)
                clip: true
                Shape {
                    // Bands of 3 px at 135°, the other ones at 60 %
                    ShapePath {
                        strokeWidth: -1
                        fillColor: "#99ffb300"
                        PathRectangle { width: 12; height: 64 }
                    }
                    ShapePath {
                        strokeColor: "#ffb300"
                        strokeWidth: 3
                        fillColor: "transparent"
                        PathMultiline {
                            paths: Array.from({ length: 10 }, (_, i) => [Qt.point(-2, i * 8.485), Qt.point(14, i * 8.485 - 16)])
                        }
                    }
                }
                // As the pump of an ABS, 2.5 a second
                Timer {
                    interval: 200
                    repeat: true
                    running: taken.visible && pedal.works
                    onTriggered: taken.opacity = taken.opacity < 1 ? 1 : 0.6
                    onRunningChanged: if (!running) taken.opacity = 1
                }
            }
        }
        Label {
            objectName: "hudPedalName"
            anchors.horizontalCenter: parent.horizontalCenter
            text: pedal.name
            size: 9
            tracking: 0.06
            color: pedal.works ? "#ffb300" : hud.slate
        }
    }
    // The last five seconds of the pedals and the steering, and the pedals now (BladeInputs)
    component InputsPlate: Rectangle {
        readonly property var pedals: hud.model.pedals
        width: legend.width > 0 ? inputsRow.width + 28 : 0
        height: inputsColumn.height + 22
        color: hud.plate

        Column {
            id: inputsColumn
            x: 14
            y: 10
            spacing: 6
            // In a line as high as the web's
            Row {
                id: legend
                height: 22
                topPadding: 8
                spacing: 10
                Label { text: "Thr"; size: 9; tracking: 0.12; color: "#00e676" }
                Label { text: "Brk"; size: 9; tracking: 0.12; color: hud.loss }
                Row {
                    spacing: 4
                    Label { text: "Str"; size: 9; tracking: 0.12; color: hud.cyan }
                    Label {
                        objectName: "hudSteerAngle"
                        width: Math.max(implicitWidth, 27)
                        horizontalAlignment: Text.AlignRight
                        text: pedals.angle
                        size: 9
                        tracking: 0.12
                        color: hud.cyan
                    }
                }
            }
            Row {
                id: inputsRow
                spacing: 10
                InputTraceItem {
                    objectName: "hudTrace"
                    anchors.bottom: parent.bottom
                    width: 216
                    height: 64
                    detail: hud.fit * Screen.devicePixelRatio
                    model: hud.model
                }
                Column {
                    spacing: 6
                    Row {
                        spacing: 8
                        PedalBar { name: "ABS"; asked: pedals.brake; through: pedals.brakeOut; works: pedals.abs; ink: hud.loss }
                        PedalBar { name: "TC"; asked: pedals.throttle; through: pedals.throttleOut; works: pedals.tc; ink: "#00e676" }
                    }
                    Rectangle {
                        width: parent.width
                        height: 5
                        color: "#12ffffff"
                        clip: true
                        Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: "#66f5f7fa" }
                        Rectangle {
                            objectName: "hudSteerBar"
                            x: parent.width / 2 * (1 + Math.min(0, pedals.steer))
                            width: parent.width / 2 * Math.abs(pedals.steer)
                            height: parent.height
                            color: hud.cyan
                        }
                    }
                }
            }
        }
    }
    // How much of the wheel's force is in use, and the strength that would suit it (FfbMeter)
    component ForcePlate: Rectangle {
        id: forcePlate
        readonly property var now: hud.model.force
        readonly property color ink: now.clips ? hud.loss : hud.cyan
        width: 256
        height: forceColumn.height + 26
        color: hud.plate
        border.width: 1
        border.color: "#14ffffff"

        Column {
            id: forceColumn
            x: 15
            y: 13
            width: parent.width - 30
            spacing: 8
            Item {
                width: parent.width
                height: 16
                Label { anchors.verticalCenter: parent.verticalCenter; text: "Force feedback"; size: 9 }
                Rectangle {
                    anchors.right: parent.right
                    width: clipText.implicitWidth + 14
                    height: 16
                    color: forcePlate.now.clips ? hud.loss : "transparent"
                    border.width: forcePlate.now.clips ? 0 : 1
                    border.color: hud.titanium
                    Label {
                        id: clipText
                        objectName: "hudForceClips"
                        anchors.centerIn: parent
                        text: forcePlate.now.clips ? "Clipping" : "In range"
                        size: 9
                        tracking: 0.1
                        color: forcePlate.now.clips ? hud.voidInk : hud.slate
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: 10
                color: hud.titanium
                clip: true
                Rectangle {
                    objectName: "hudForceBar"
                    x: parent.width / 2 * (1 + Math.min(0, forcePlate.now.force || 0))
                    width: parent.width / 2 * Math.abs(forcePlate.now.force || 0)
                    height: parent.height
                    color: forcePlate.ink
                }
                Repeater {
                    model: [-1, 1]
                    Rectangle {
                        required property int modelData
                        visible: forcePlate.now.peak > 0
                        x: parent.width / 2 * (1 + modelData * (forcePlate.now.peak || 0))
                        width: 1
                        height: parent.height
                        color: "#ccffffff"
                    }
                }
                Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: "#80f5f7fa" }
            }
            Item {
                width: parent.width
                height: 18
                Tight {
                    objectName: "hudForce"
                    text: forcePlate.now.amount || ""
                    size: 18
                    color: forcePlate.now.clips ? hud.loss : hud.chalk
                }
                Row {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 4
                    TightLabel { anchors.bottom: parent.bottom; text: "Peak"; size: 9 }
                    Tight { text: forcePlate.now.peakText || ""; size: 11; color: hud.fog }
                }
            }
            Ui.Button {
                objectName: "hudTakeForce"
                visible: (forcePlate.now.suggested || 0) > 0
                anchors.right: parent.right
                size: "sm"
                activeFocusOnTab: false
                text: forcePlate.now.suggestion || ""
                onClicked: hud.forceTaken()
            }
        }
    }
    // The slanted hairline between two cells (Rule): top-3 bottom-3, skewed -12°
    component Rule: Shape {
        width: 1
        height: parent.height
        ShapePath {
            strokeColor: "#1fffffff"
            strokeWidth: 1
            fillColor: "transparent"
            startX: (parent.height - 24) / 2 * hud.slant
            startY: 12
            PathLine {
                x: -(parent.height - 24) / 2 * hud.slant
                y: parent.height - 12
            }
        }
    }
    // A box skewed -12° about its centre, as CSS's -skew-x-12
    component Slanted: Shape {
        id: slanted
        property color fill: "transparent"
        ShapePath {
            strokeWidth: -1
            fillColor: slanted.fill
            startX: slanted.height / 2 * hud.slant
            startY: 0
            PathLine { x: slanted.width + slanted.height / 2 * hud.slant; y: 0 }
            PathLine { x: slanted.width - slanted.height / 2 * hud.slant; y: slanted.height }
            PathLine { x: -slanted.height / 2 * hud.slant; y: slanted.height }
            PathLine { x: slanted.height / 2 * hud.slant; y: 0 }
        }
    }

    // A car before or behind the player's: its gap, and how that moved (SplitGaps' Split)
    component SplitRow: Item {
        id: splitRow
        required property var modelData
        readonly property color ink: modelData.trend > 0 ? Ui.Theme.gain : modelData.trend < 0 ? Ui.Theme.loss : hud.chalk

        width: parent ? parent.width : 0
        height: 20

        Ui.UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "hudLbl"
            text: splitRow.modelData.ahead ? "Ahead" : "Behind"
        }
        Rectangle {
            x: 60
            anchors.verticalCenter: parent.verticalCenter
            width: 4
            height: 14
            radius: 2
            color: splitRow.modelData.colour
        }
        Ui.UiText {
            objectName: "hudSplitCode"
            x: 72
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 12
            font.letterSpacing: 1.2
            text: splitRow.modelData.code
        }
        Ui.UiText {
            objectName: "hudSplitGap"
            anchors.right: parent.right
            anchors.rightMargin: 52
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 13
            color: splitRow.ink
            text: splitRow.modelData.gap
        }
        Row {
            x: parent.width - 44
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            visible: splitRow.modelData.change !== ""

            Race.Trend {
                visible: splitRow.modelData.trend !== 0
                anchors.verticalCenter: parent.verticalCenter
                size: 8
                up: splitRow.modelData.trend > 0
                colour: splitRow.ink
            }
            Rectangle {
                visible: splitRow.modelData.trend === 0
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 2
                radius: 0.5
                color: hud.slate
            }
            Ui.UiText {
                role: "data"
                size: 10
                color: splitRow.modelData.trend !== 0 ? splitRow.ink : hud.slate
                text: splitRow.modelData.change
            }
        }
    }

    // A name over another car: its place, and whether it has the fastest lap (.lc-nameplate)
    component NamePlate: Rectangle {
        id: plate
        required property int index
        readonly property var car: hud.model.names[index] ?? null
        readonly property color medal: [Ui.Theme.alpha(hud.chalk, 0.16), Ui.Theme.podiumGold, Ui.Theme.podiumSilver, Ui.Theme.podiumBronze][car?.podium ?? 0]

        objectName: "hudName"
        visible: car !== null
        x: Math.round((car?.x ?? 0) * 2 - width) / 2
        y: (car?.y ?? 0) - height
        // The nearest over the others
        z: -index
        opacity: car?.opacity ?? 0
        width: plateRow.width + 16
        height: Math.max(plateRow.height, 13) + 8
        radius: height / 2
        color: Ui.Theme.alpha(Ui.Theme.void_, 0.76)
        border.width: 1
        border.color: medal

        Row {
            id: plateRow
            anchors.centerIn: parent
            spacing: 5

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: (plate.car?.place ?? "") !== ""
                width: rankText.implicitWidth + (plate.car?.podium ? 10 : 0)
                height: plate.car?.podium ? 13 : 9
                radius: height / 2
                color: plate.car?.podium ? plate.medal : "transparent"

                Tight {
                    id: rankText
                    objectName: "hudNamePlace"
                    anchors.centerIn: parent
                    size: 9
                    weight: 800
                    tracking: 0.06
                    color: plate.car?.podium ? hud.voidInk : hud.slate
                    text: plate.car?.place ?? ""
                }
            }
            Tight {
                objectName: "hudNameText"
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 148)
                elide: Text.ElideRight
                size: 11
                weight: 700
                tracking: 0.04
                color: plate.car?.podium ? plate.medal : hud.chalk
                text: plate.car?.label ?? ""
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: plate.car?.fastest ?? false
                width: fastestText.implicitWidth + 12
                height: 15
                radius: height / 2
                color: Ui.Theme.alpha(Ui.Theme.best, 0.22)
                border.width: 1
                border.color: Ui.Theme.alpha(Ui.Theme.best, 0.55)

                Tight {
                    id: fastestText
                    anchors.centerIn: parent
                    size: 9
                    weight: 800
                    tracking: 0.08
                    color: Ui.Theme.bestInk
                    text: "FL"
                }
            }
        }
    }
    // A warning at the top centre (WrongWayNotice, LowFuelNotice): a glass pill with its badge and a word beside it,
    // ringed in its tone; an urgent one glows and pulses (lc-alert)
    component Notice: Item {
        id: notice

        property string tone: "bad"
        property string icon
        property string title
        property string detail
        /// What the slim line keeps of it
        property string slimDetail
        property bool urgent: false
        readonly property color ring: tone === "bad" ? Ui.Theme.alpha(Ui.Theme.loss, 0.7) : Ui.Theme.alpha(Ui.Theme.caution, 0.6)

        /// One slim line (the web's `compact`): no detail, 28 px high
        readonly property bool slim: hud.model.noticesCompact

        width: noticeRow.width + (slim ? 16 : 22)
        height: slim ? 28 : 36

        Race.NoticeGlass {
            anchors.fill: parent
            ring: notice.ring
            urgent: notice.urgent
        }
        Row {
            id: noticeRow

            x: notice.slim ? 5 : 7
            anchors.verticalCenter: parent.verticalCenter
            spacing: notice.slim ? 6 : 8

            Ui.Badge {
                anchors.verticalCenter: parent.verticalCenter
                tone: notice.tone
                variant: "solid"
                size: "sm"
                icon: notice.icon
                text: notice.title
            }
            Mono {
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                text: notice.slim ? notice.slimDetail : notice.detail
                size: 9
                weight: 700
                tracking: 0.18
                font.capitalization: Font.AllUppercase
                color: hud.fog
            }
        }
    }
    // A cell of the lap timing's grid: its label left, its value right
    component TimeCell: Item {
        property string label
        property string value
        property color tone: hud.chalk
        property bool ruled: false
        property int trend: 0
        property bool mark: false
        width: 196
        height: 33
        Rectangle {
            width: parent.width
            height: 1
            color: "#12ffffff"
        }
        Rectangle {
            visible: parent.ruled
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: "#12ffffff"
        }
        Mono {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label
            size: 11
            weight: 700
            tracking: 0.18
            font.capitalization: Font.AllUppercase
            color: hud.slate
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            // Trend: an arrow, up for gaining
            Mono {
                visible: parent.parent.trend !== 0
                anchors.verticalCenter: parent.verticalCenter
                text: parent.parent.trend > 0 ? "\u25b2" : "\u25bc"
                size: 9
                color: parent.parent.tone
            }
            // The track limits' mark on a lap that didn't count
            Mono {
                visible: parent.parent.mark
                anchors.verticalCenter: parent.verticalCenter
                text: "\u26a0"
                size: 11
                color: parent.parent.tone
            }
            Mono {
                text: parent.parent.value
                size: 16
                color: parent.parent.tone
            }
        }
    }

    // ---- Over the road, under everything else: the names of the cars and the radar ----
    Item {
        anchors.fill: parent
        clip: true

        Repeater {
            // As many as can show at once (CarNames), so that none is made anew
            model: 12

            NamePlate {}
        }
    }
    RadarItem {
        objectName: "hudRadar"
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.58 - height / 2
        width: 168
        height: 168
        scale: hud.fit
        detail: hud.fit * Screen.devicePixelRatio
        model: hud.model
        opacity: hud.model.radarOpacity
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation {
                duration: 150
                easing.type: Easing.OutQuad
            }
        }
    }

    // ---- Top left: the order window's header, and the circuit under it ----
    Column {
        id: topLeft
        x: hud.edge
        y: hud.edge
        width: 408
        transform: Scale {
            xScale: hud.fit
            yScale: hud.fit
        }

        Race.OrderWindow {
            objectName: "hudRace"
            visible: hud.racing
            width: parent.width
            race: hud.race
        }
        // OrderHeader: the session, the lap, and the chip of a lap that won't count
        Rectangle {
            objectName: "hudOrderHeader"
            visible: !hud.racing
            width: parent.width
            height: 36
            color: hud.plate

            Item {
                id: sessionCell
                width: sessionWord.implicitWidth + 28
                height: parent.height
                Text {
                    id: sessionWord
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.model.session
                    font.family: display.name
                    font.pixelSize: 17
                    font.bold: true
                    font.italic: true
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 17 * 0.01
                    color: hud.chalk
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: "#1fffffff" // white at 12 %
                }
            }
            Mono {
                objectName: "hudLapWord"
                anchors.left: sessionCell.right
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: hud.model.lapWord
                size: 16
                weight: 700
                font.capitalization: Font.AllUppercase
            }
            Rectangle {
                visible: hud.model.lapInvalid
                anchors.right: parent.right
                height: parent.height
                width: invalidRow.implicitWidth + 28
                color: hud.loss
                Row {
                    id: invalidRow
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Ui.Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "trackLimits"
                        size: 14
                        colour: hud.voidInk
                    }
                    Mono {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Invalid"
                        size: 11
                        weight: 800
                        tracking: 0.14
                        font.capitalization: Font.AllUppercase
                        color: hud.voidInk
                    }
                }
            }
        }

        // OrderFooter: the weather, of which what doesn't fit goes, the last first; and the track limits
        Rectangle {
            objectName: "hudWeather"
            width: parent.width
            height: 26
            color: hud.deep

            Rectangle {
                width: parent.width
                height: 1
                color: "#1fffffff"
            }
            Flow {
                x: 12
                y: 1
                width: parent.width - 36 - limits.width
                height: 25
                spacing: 12
                clip: true

                component Cell: Item {
                    default property alias parts: cells.data
                    width: cells.implicitWidth
                    height: 25
                    Row {
                        id: cells
                        height: parent.height
                        spacing: 6
                    }
                }
                component Reading: Cell {
                    property alias name: word.text
                    property alias value: figure.text
                    Label {
                        id: word
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Mono {
                        id: figure
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12
                        weight: 700
                        tracking: 0.04
                    }
                }

                Cell {
                    visible: hud.day.timePasses
                    Mono {
                        objectName: "hudClock"
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.clock(hud.day.hour)
                        size: 12
                        weight: 700
                        tracking: 0.04
                    }
                }
                Cell {
                    Ui.Icon {
                        visible: hud.day.raining
                        anchors.verticalCenter: parent.verticalCenter
                        name: hud.day.rainingHard ? "weatherStorm" : "weatherRain"
                        size: 12
                        colour: hud.cyan
                    }
                    Label {
                        objectName: "hudSurface"
                        anchors.verticalCenter: parent.verticalCenter
                        text: hud.day.roadSurface
                        color: hud.day.raining ? hud.cyan : hud.slate
                    }
                }
                Reading {
                    objectName: "hudAir"
                    name: "Air"
                    value: hud.warmth(hud.day.airTemperature)
                }
                Reading {
                    objectName: "hudTrack"
                    name: "Track"
                    value: hud.warmth(hud.day.roadTemperature)
                }
            }
            Row {
                id: limits

                readonly property var foot: hud.model.limitsFoot

                objectName: "hudLimits"
                anchors.right: parent.right
                anchors.rightMargin: 12
                y: 1
                height: 25
                spacing: 6

                Mono {
                    visible: text !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: limits.foot.penalty
                    size: 12
                    weight: 700
                    color: hud.loss
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Limits"
                }
                Mono {
                    objectName: "hudLimitsCount"
                    anchors.verticalCenter: parent.verticalCenter
                    text: limits.foot.count
                    size: 12
                    weight: 700
                    tracking: 0.04
                    color: limits.foot.any ? Ui.Theme.caution : hud.chalk
                }
                Row {
                    visible: limits.foot.squares > 0
                    anchors.verticalCenter: parent.verticalCenter
                    leftPadding: 2
                    spacing: 3

                    Repeater {
                        model: limits.foot.squares

                        Rectangle {
                            required property int index

                            width: 8
                            height: 8
                            color: index < limits.foot.filled ? Ui.Theme.caution : Ui.Theme.line
                        }
                    }
                }
            }
        }
        // The map's margin
        Item {
            width: 1
            height: 24
        }

        // BladeMap: the circuit in map units, shown through its viewBox; zoomed, turned about the car and cut to
        // a circle round it
        Item {
            id: map
            objectName: "hudMap"
            x: 8
            width: hud.model.mapWidth
            height: hud.model.mapHeight

            readonly property real u: hud.model.mapUnit
            readonly property rect box: hud.model.mapViewBox
            readonly property point car: hud.model.mapCar
            readonly property bool local: hud.model.mapLocal
            readonly property var start: hud.model.mapStart

            // From map units to the box: the viewBox's corner to 0, then pixels
            component InMap: Item {
                id: inMap
                property bool turned: false
                transform: [
                    Rotation {
                        origin.x: map.car.x
                        origin.y: map.car.y
                        angle: inMap.turned && map.local ? hud.model.mapRotation : 0
                    },
                    Translate {
                        x: -map.box.x
                        y: -map.box.y
                    },
                    Scale {
                        xScale: 1 / map.u
                        yScale: 1 / map.u
                    }
                ]
            }
            component Road: ShapePath {
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathSvg {
                    path: hud.model.mapPath
                }
            }
            component StartLine: ShapePath {
                fillColor: "transparent"
                capStyle: ShapePath.FlatCap
                startX: map.start[0]
                startY: map.start[1]
                PathLine {
                    x: map.start[2]
                    y: map.start[3]
                }
            }

            Item {
                id: drawing
                width: map.width
                height: map.height
                // Zoomed, only the circle round the car shows
                layer.enabled: map.local
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: circleMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }

                // The road's dark edge: one stroke at 72 %, its overlaps not darker (as an SVG path's). The strokes
                // are triangles drawn at 4 times the size and shrunk, for smooth edges: the curve renderer leaves
                // specks where the path's many short pieces meet, and Qt's multisampled layers trip Vulkan's
                // synchronisation checks when redrawn every frame
                Item {
                    width: map.width
                    height: map.height
                    opacity: 0.72
                    layer.enabled: true
                    layer.textureSize: Qt.size(width * 4, height * 4)
                    layer.mipmap: true
                    layer.smooth: true
                    InMap {
                        turned: true
                        Shape {
                            Road {
                                strokeColor: hud.voidInk
                                strokeWidth: 11 * map.u
                            }
                        }
                    }
                }
                Item {
                    width: map.width
                    height: map.height
                    layer.enabled: true
                    layer.textureSize: Qt.size(width * 4, height * 4)
                    layer.mipmap: true
                    layer.smooth: true
                InMap {
                    turned: true
                    Shape {
                        Road {
                            strokeColor: hud.chalk
                            strokeWidth: 4 * map.u
                        }
                        StartLine {
                            strokeColor: hud.voidInk
                            strokeWidth: 7 * map.u
                        }
                        StartLine {
                            strokeColor: hud.chalk
                            strokeWidth: 4 * map.u
                        }
                    }
                }
                }
            }
            Item {
                id: circleMask
                width: map.width
                height: map.height
                visible: false
                layer.enabled: true
                Rectangle {
                    // r × 0.98 round the car, which is in the middle
                    readonly property real d: 2 * map.u > 0 ? 2 * hud.model.mapRadius * 0.98 / map.u : 0
                    x: (map.width - d) / 2
                    y: (map.height - d) / 2
                    width: d
                    height: d
                    radius: d / 2
                    antialiasing: true
                    color: "black"
                }
            }

            InMap {
                Shape {
                    preferredRendererType: Shape.CurveRenderer
                    // Zoomed: the ring round what is shown
                    ShapePath {
                        fillColor: "transparent"
                        strokeColor: map.local ? Qt.rgba(0xf5 / 255, 0xf7 / 255, 0xfa / 255, 0.16) : "transparent"
                        strokeWidth: 1.5 * map.u
                        PathAngleArc {
                            centerX: map.car.x
                            centerY: map.car.y
                            radiusX: hud.model.mapRadius * 0.98
                            radiusY: hud.model.mapRadius * 0.98
                            startAngle: 0
                            sweepAngle: 360
                        }
                    }
                }
            }
            // The race's other cars, the leader over the rest, and the player's over all
            component Dot: Rectangle {
                id: dot

                property point at
                property real reach: 10.5
                property string number
                property real numberSize: 10.5
                property color ink: hud.voidInk

                x: (at.x - map.box.x) / map.u - reach
                y: (at.y - map.box.y) / map.u - reach
                width: 2 * reach
                height: width
                radius: reach
                antialiasing: true
                border.color: hud.voidInk

                Mono {
                    anchors.centerIn: parent
                    text: dot.number
                    size: dot.numberSize
                    weight: 800
                    color: dot.ink
                }
            }
            Repeater {
                model: hud.model.mapCars.length

                Dot {
                    required property int index
                    readonly property var car: hud.model.mapCars[index] ?? ({ x: 0, y: 0 })

                    objectName: "hudMapCar"
                    visible: car.shown === true
                    opacity: car.out ? 0.45 : 1
                    at: Qt.point(car.x, car.y)
                    color: car.colour ?? "transparent"
                    border.width: 2
                    number: car.position ?? ""
                    numberSize: car.size ?? 10.5
                    ink: car.dark ? hud.voidInk : hud.chalk
                }
            }
            Dot {
                objectName: "hudMapPlayer"
                at: map.car
                reach: 13.25
                color: hud.volt
                border.width: 2.5
                number: hud.model.mapPlace > 0 ? hud.model.mapPlace : ""
                numberSize: hud.model.mapPlaceSize
            }
        }
        // The cars before and behind in the race (SplitGaps)
        Item {
            width: 1
            height: 12
            visible: splitGaps.visible
        }
        Rectangle {
            id: splitGaps

            objectName: "hudSplits"
            visible: hud.settings["hud.splitGaps"] && splitRows.count > 0
            width: parent.width
            height: splitColumn.height + 22
            color: Ui.Theme.alpha(Ui.Theme.void_, 0.84)
            border.width: 1
            border.color: Ui.Theme.alpha("white", 0.1)

            Column {
                id: splitColumn
                x: 15
                y: 11
                width: parent.width - 30
                spacing: 6

                Repeater {
                    id: splitRows
                    model: hud.model.splits

                    SplitRow {}
                }
            }
        }
        Item {
            width: 1
            height: 12
            visible: damagePanel.visible
        }
        DamagePanel {
            id: damagePanel

            objectName: "damagePanel"
            width: parent.width
            damage: hud.model.damage
        }
    }

    // A frame round the mirror, so that its sky is never taken for the real one
    Item {
        objectName: "mirrorFrame"
        visible: hud.mirror.height > 0
        x: hud.mirror.x
        y: hud.mirror.y
        width: hud.mirror.width
        height: hud.mirror.height

        Ui.BoxShadow { anchors.fill: parent; radius: 6; offsetY: 14; blur: 40; colour: "#80000000" }
        Ui.BoxShadow { anchors.fill: parent; radius: 6; spread: 4; colour: "#24ffffff" }
        Ui.BoxShadow { anchors.fill: parent; radius: 6; spread: 3; colour: hud.voidInk }
    }

    // ---- Top right: lap timing ----
    Rectangle {
        id: timing
        width: 392
        height: header.height + 66 + sectorRow.height
        color: hud.plate
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: hud.edge
        anchors.rightMargin: hud.edge
        transform: Scale {
            origin.x: timing.width
            origin.y: 0
            xScale: hud.fit
            yScale: hud.fit
        }

        Item {
            id: header
            width: parent.width
            height: 13 + 36 + 11
            Tight {
                x: 16
                y: 13
                text: hud.model.lapClock
                size: 40
                height: 36
                tracking: -0.02
                color: hud.model.lapInvalid ? hud.loss : hud.chalk
            }
            Column {
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                spacing: 7
                Tight {
                    anchors.right: parent.right
                    text: "Lap time"
                    size: 11
                    weight: 700
                    tracking: 0.18
                    font.capitalization: Font.AllUppercase
                    color: hud.slate
                }
                Tight {
                    anchors.right: parent.right
                    text: hud.model.tag === "" ? " " : hud.model.tag
                    size: 11
                    weight: 700
                    tracking: 0.18
                    color: hud.model.tagColor
                }
            }
        }
        // The lap's three sectors: a bar in the colour of how it went, or filling up as the car runs through it
        Rectangle {
            id: sectorRow

            y: header.height + 66
            width: parent.width
            height: 1 + 5 + 7 + 13 + 7
            color: hud.deep

            Rectangle {
                width: parent.width
                height: 1
                color: "#12ffffff"
            }
            Repeater {
                model: 3

                Item {
                    id: sectorCell

                    required property int index
                    readonly property var now: hud.model.sectors[index]

                    objectName: "hudSector"
                    x: index * (width + 2)
                    y: 1
                    width: (sectorRow.width - 4) / 3
                    height: 32

                    Rectangle {
                        width: parent.width
                        height: 5
                        color: sectorCell.now.done ? sectorCell.now.colour : hud.titanium

                        Rectangle {
                            visible: !sectorCell.now.done
                            width: parent.width * sectorCell.now.fill
                            height: parent.height
                            color: hud.fog
                        }
                    }
                    Tight {
                        id: sectorTime
                        x: 10
                        y: 12
                        text: sectorCell.now.time
                        size: 13
                        color: sectorCell.now.done ? sectorCell.now.colour : sectorCell.now.lit ? hud.chalk : Ui.Theme.dim
                    }
                    Tight {
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.baseline: sectorTime.baseline
                        text: sectorCell.now.tag
                        size: 10
                        weight: 800
                        tracking: 0.06
                        font.capitalization: Font.AllUppercase
                        color: sectorCell.now.done ? sectorCell.now.colour : hud.slate
                    }
                }
            }
        }
        Grid {
            anchors.top: header.bottom
            columns: 2
            TimeCell {
                label: "Last"
                value: hud.model.last
                tone: hud.model.lastInvalid ? hud.loss : hud.chalk
                mark: hud.model.lastMark
                ruled: true
            }
            TimeCell {
                label: "Best"
                value: hud.model.best
                tone: hud.model.bestColor
            }
            TimeCell {
                label: "Optimal"
                value: hud.model.optimal
                tone: hud.model.optimalColor
                ruled: true
            }
            TimeCell {
                label: "Pred"
                value: hud.model.predicted
                tone: hud.model.predictedColor
                trend: hud.model.predictedTrend
            }
        }
    }

    // ---- Bottom centre: the blade ----
    Item {
        id: blade
        objectName: "hudBlade"
        // The cells, with the gear at the centre
        readonly property real tyresW: 238
        readonly property real fuelW: 150
        readonly property real speedW: 152
        readonly property real gearGap: 112
        readonly property real deltaW: 152
        readonly property real rpmW: 162
        readonly property real electronicsW: 226
        readonly property real speedX: tyresW + fuelW
        readonly property real deltaX: speedX + speedW + gearGap
        width: deltaX + deltaW + rpmW + electronicsW
        height: 132
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hud.edge
        transform: Scale {
            origin.x: blade.width / 2
            origin.y: blade.height
            xScale: hud.fit
            yScale: hud.fit
        }

        // Rev lights: two strips that fill from the ends in towards the gear
        Row {
            anchors.right: parent.horizontalCenter
            anchors.rightMargin: 62
            y: parent.height - 87 - 10
            spacing: 4
            Repeater {
                model: 8
                Slanted {
                    required property int index
                    width: 31
                    height: 10
                    fill: hud.model.leds[index] !== undefined && hud.model.leds[index].a > 0 ? hud.model.leds[index] : "#cc08090d"
                }
            }
        }
        Row {
            anchors.left: parent.horizontalCenter
            anchors.leftMargin: 72
            y: parent.height - 87 - 10
            spacing: 4
            layoutDirection: Qt.RightToLeft
            Repeater {
                model: 8
                Slanted {
                    required property int index
                    width: 31
                    height: 10
                    fill: hud.model.leds[index] !== undefined && hud.model.leds[index].a > 0 ? hud.model.leds[index] : "#cc08090d"
                }
            }
        }

        // The plate: slanted ends
        Shape {
            id: bar
            y: parent.height - 80
            width: parent.width
            height: 80
            ShapePath {
                strokeWidth: -1
                fillColor: hud.plate
                startX: 17
                startY: 0
                PathLine { x: bar.width; y: 0 }
                PathLine { x: bar.width - 17; y: bar.height }
                PathLine { x: 0; y: bar.height }
                PathLine { x: 17; y: 0 }
            }

            // Tyres: the set and what is left of it, and each one's temperature
            Item {
                width: blade.tyresW
                height: parent.height

                Row {
                    x: 30
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        Row {
                            spacing: 6

                            Garage.CompoundGlyph {
                                width: 17
                                height: 17
                                compound: hud.model.tyreSet.compound
                            }
                            Tight {
                                objectName: "hudCompound"
                                anchors.verticalCenter: parent.verticalCenter
                                text: hud.model.tyreSet.word
                                size: 13
                                weight: 700
                                font.capitalization: Font.AllUppercase
                            }
                        }
                        TightLabel {
                            objectName: "hudTyreLife"
                            text: hud.model.tyreSet.life
                            color: hud.model.tyreSet.lifeColour
                        }
                    }
                    Grid {
                        anchors.verticalCenter: parent.verticalCenter
                        columns: 2
                        columnSpacing: 11
                        rowSpacing: 6

                        Repeater {
                            model: 4

                            Row {
                                id: corner

                                required property int index
                                readonly property var tyre: hud.model.tyres[index]

                                spacing: 6

                                Rectangle {
                                    width: 9
                                    height: 22
                                    color: corner.tyre.heat
                                }
                                Tight {
                                    objectName: "hudTyreTemp"
                                    visible: !corner.tyre.flat
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: corner.tyre.temp
                                    size: 16
                                    color: corner.tyre.outside ? corner.tyre.heat : hud.chalk
                                }
                                Ui.Icon {
                                    objectName: "hudFlatTyre"
                                    visible: corner.tyre.flat
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "puncture"
                                    size: 16
                                    colour: hud.loss
                                }
                            }
                        }
                    }
                }
            }
            // Fuel: what is in the tank, the laps that it lasts, and in a race how many of them are past the flag
            Item {
                x: blade.tyresW
                width: blade.fuelW
                height: parent.height
                Rule {}
                TightLabel {
                    x: 16
                    y: 10
                    text: "Fuel"
                }
                Tight {
                    id: fuelKg
                    objectName: "hudFuel"
                    x: 16
                    y: 10 + 10 + 7
                    text: hud.model.fuel.kg
                    size: 27
                    color: hud.model.fuel.short ? hud.loss : hud.chalk
                }
                Tight {
                    anchors.left: fuelKg.right
                    anchors.leftMargin: 5
                    anchors.baseline: fuelKg.baseline
                    text: "kg"
                    size: 11
                    font.capitalization: Font.AllUppercase
                    color: hud.slate
                }
                Row {
                    x: 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    spacing: 8

                    Tight {
                        objectName: "hudFuelLaps"
                        text: hud.model.fuel.laps
                        size: 11
                        weight: 700
                        font.capitalization: Font.AllUppercase
                        color: hud.model.fuel.known ? hud.chalk : hud.slate
                    }
                    Tight {
                        objectName: "hudFuelMargin"
                        visible: text !== ""
                        text: hud.model.fuel.margin
                        size: 11
                        weight: 700
                        color: hud.model.fuel.marginShort ? hud.loss : Ui.Theme.gain
                    }
                }
            }
            // Speed
            Item {
                x: blade.speedX
                width: blade.speedW
                height: parent.height
                Rule {}
                Column {
                    anchors.right: parent.right
                    anchors.rightMargin: 22
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    Tight {
                        anchors.right: parent.right
                        text: hud.model.speed
                        size: 52
                        tracking: -0.03
                    }
                    TightLabel {
                        anchors.right: parent.right
                        text: hud.model.speedUnit
                    }
                }
            }
            // Delta to the best lap
            Item {
                x: blade.deltaX
                width: blade.deltaW
                height: parent.height
                TightLabel {
                    x: 24
                    y: 10
                    text: "\u0394 best lap"
                }
                Tight {
                    x: 24
                    y: 10 + 10 + 5
                    text: hud.model.delta
                    size: 33
                    tracking: -0.02
                    color: hud.model.deltaColor
                }
                Rectangle {
                    objectName: "hudDeltaBar"
                    visible: hud.settings["hud.deltaBar"]
                    x: 24
                    y: parent.height - 10 - height
                    width: 112
                    height: 4
                    color: hud.titanium
                    Rectangle {
                        visible: hud.model.deltaBar > 0
                        width: parent.width / 2 * hud.model.deltaBar
                        height: parent.height
                        x: hud.model.deltaGaining ? parent.width / 2 - width : parent.width / 2
                        color: hud.model.deltaColor
                    }
                    Rectangle {
                        x: parent.width / 2
                        y: -3
                        width: 1
                        height: 10
                        color: hud.fog
                    }
                }
            }
            // Revs: a car without a hybrid shows them in the energy's place
            Item {
                x: blade.deltaX + blade.deltaW
                width: blade.rpmW
                height: parent.height
                Rule {}
                TightLabel {
                    x: 16
                    y: 10
                    text: "RPM"
                }
                Tight {
                    x: 16
                    y: 10 + 10 + 7
                    text: hud.model.rpm
                    size: 27
                }
                Rectangle {
                    x: 16
                    y: parent.height - 10 - height
                    width: parent.width - 32
                    height: 5
                    color: hud.titanium
                    clip: true
                    Rectangle {
                        width: parent.width * hud.model.rpmBar
                        height: parent.height
                        color: hud.model.rpmColor
                    }
                }
            }
            // The driver's aids, the brakes' balance and the engine's map: an aid's name lights while it works
            Item {
                x: blade.deltaX + blade.deltaW + blade.rpmW
                width: blade.electronicsW
                height: parent.height
                Rule {}
                Item {
                    id: dialRow

                    // Of each dial, for spreading them over the row (justify-between)
                    property var widths: [0, 0, 0, 0]
                    readonly property real slack: (width - widths.reduce((sum, w) => sum + w, 0)) / 3

                    x: 20
                    width: parent.width - 20 - 34
                    height: 10 + 7 + 22
                    anchors.verticalCenter: parent.verticalCenter

                    Repeater {
                        model: 4

                        Item {
                            id: dial

                            required property int index
                            readonly property var now: hud.model.electronics[index]

                            objectName: "hudDial"
                            x: dialRow.widths.slice(0, index).reduce((sum, w) => sum + w + dialRow.slack, 0)
                            onWidthChanged: dialRow.widths = dialRow.widths.map((w, i) => i === index ? width : w)
                            width: Math.max(dialName.width, dialValue.width)
                            height: parent.height

                            Rectangle {
                                visible: dial.now.working
                                x: -4
                                y: -2
                                width: dialName.width + 8
                                height: 14
                                color: Ui.Theme.caution
                            }
                            TightLabel {
                                id: dialName
                                text: dial.now.name
                                color: dial.now.working ? hud.voidInk : hud.slate
                            }
                            Tight {
                                id: dialValue
                                y: 17
                                height: 22
                                verticalAlignment: Text.AlignVCenter
                                text: dial.now.value
                                size: dial.now.off ? 15 : 22
                                font.capitalization: Font.AllUppercase
                                color: dial.now.off ? hud.slate : hud.chalk
                            }
                        }
                    }
                }
            }
        }

        // The gear: a raised slanted tile, volt, the shift colour at the shift point
        Slanted {
            x: parent.width / 2 - 58
            width: 116
            height: 132
            fill: hud.model.shift ? hud.cyan : hud.volt
            Text {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -2
                text: hud.model.gear
                font.family: display.name
                font.pixelSize: 116
                font.bold: true
                font.italic: true
                color: hud.voidInk
            }
        }
    }
    // Bottom right: the in-car menu, beside the blade where there is room for it (its end slants away), else above.
    // Which of them holds until the room is 8 px past the limit, so a line that grows doesn't make it hop
    Mfd {
        id: mfdPanel

        objectName: "mfd"
        model: hud.mfd
        bindings: hud.bindings

        readonly property real widest: Math.max(width, suspensionPlate.visible ? suspensionPlate.width : 0)
        readonly property real room: hud.width / 2 - hud.cornerEdge - blade.width / 2 * hud.fit - widest * hud.fit
        property bool beside: true
        onRoomChanged: beside = room >= (beside ? -8 : 8)

        anchors.right: parent.right
        anchors.rightMargin: hud.cornerEdge
        anchors.bottom: parent.bottom
        readonly property real floor: hud.edge + (beside ? 0 : Math.round(108 * hud.fit))
        anchors.bottomMargin: floor + (suspensionPlate.visible ? (suspensionPlate.height + 8) * hud.fit : 0)
        transform: Scale {
            origin.x: mfdPanel.width
            origin.y: mfdPanel.height
            xScale: hud.fit
            yScale: hud.fit
        }
    }
    // Under it, for whoever asked to see how the suspension works
    SuspensionPlate {
        id: suspensionPlate

        objectName: "suspensionPlate"
        now: hud.model.suspension
        className: hud.className
        classColour: hud.classColour
        anchors.right: parent.right
        anchors.rightMargin: hud.cornerEdge
        anchors.bottom: parent.bottom
        anchors.bottomMargin: mfdPanel.floor
        transform: Scale {
            origin.x: suspensionPlate.width
            origin.y: suspensionPlate.height
            xScale: hud.fit
            yScale: hud.fit
        }
    }
    // The lap just driven, above what it would cover at the bottom right
    LapSummary {
        id: lapSummary

        objectName: "lapSummary"
        // In the window's own pixels: over the menu, and over the blade where it reaches so far
        readonly property real overMenu: mfdPanel.visible ? mfdPanel.y + mfdPanel.height * (1 - hud.fit) : hud.height
        readonly property bool overBlade: hud.width - 16 - width < hud.width / 2 + blade.width / 2 * hud.fit
        readonly property real bottomAt: Math.min(hud.height - 16, overMenu - 10, overBlade ? hud.height - hud.edge - blade.height * hud.fit - 10 : hud.height)

        lap: hud.model.lap
        open: hud.model.lapOpen
        waiting: hud.paused || !hud.visible
        // It covers what is above it, not the timing at the top of a window that leaves no room
        room: Math.max(280, bottomAt - 16)
        x: hud.width - 16 - width
        width: Math.min(440, hud.width - 32)
        y: Math.max(16, bottomAt - height)
        z: 2
        onOpened: hud.model.lapOpen = true
        onFolded: hud.model.lapOpen = false
        onClosed: hud.model.closeLap()
    }

    // Bottom left: the driver's inputs, the steering wheel's force in their place where it has one, or both
    Column {
        id: inputs

        objectName: "hudInputs"
        readonly property bool forceShown: hud.model.force.amount !== undefined
        readonly property real room: Math.min(hud.width, hud.height * 2.4) / 2 - hud.cornerEdge - blade.width / 2 * hud.fit - width * hud.fit
        property bool beside: true
        onRoomChanged: beside = room >= (beside ? -8 : 8)

        anchors.left: parent.left
        anchors.leftMargin: hud.cornerEdge
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hud.edge + (beside ? 0 : Math.round(108 * hud.fit))
        spacing: 8
        transform: Scale {
            origin.y: inputs.height
            xScale: hud.fit
            yScale: hud.fit
        }

        InputsPlate {
            visible: !inputs.forceShown || hud.settings["hud.inputTrace"]
        }
        ForcePlate {
            visible: inputs.forceShown
        }
    }

    // The frame rate, in the corner itself (FpsCounter)
    Rectangle {
        objectName: "hudFrameRate"
        visible: hud.settings["hud.showFps"]
        anchors.right: parent.right
        anchors.rightMargin: 6
        y: 6
        width: rateText.implicitWidth + 12
        height: 15
        radius: 8
        color: "#b308090d" // void at 70 %

        Tight {
            id: rateText
            anchors.centerIn: parent
            text: hud.model.frameRate
            size: 11
        }
    }

    // What happens in the race, clear of the order window; nothing is used up while the car waits
    Race.Broadcast {
        objectName: "hudBroadcast"
        visible: hud.racing && !hud.paused
        race: hud.race
        anchors.right: parent.right
        anchors.rightMargin: Math.min(24, Math.max(14, hud.width * 0.022))
        y: parent.height * 0.38
        transformOrigin: Item.TopRight
        scale: hud.fit
    }

    // The odometer, for finding a place on the circuit while testing: not the web's, top centre
    Rectangle {
        objectName: "hudOdometer"
        visible: hud.odometerShown
        anchors.horizontalCenter: parent.horizontalCenter
        y: hud.odometerTop
        width: odometerText.implicitWidth + 28
        height: 36
        color: hud.plate
        transformOrigin: Item.Top
        scale: hud.fit

        Mono {
            id: odometerText
            anchors.centerIn: parent
            text: hud.model.odometer
            size: 16
            weight: 600
        }
    }

    // The warnings, one under another, below the odometer and what else has the top centre
    Column {
        objectName: "hudNotices"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(20, hud.topTaken, hud.mirrorEnd, hud.startEnd, hud.odometerShown ? hud.odometerTop + 44 * hud.fit : 0)
        spacing: 12
        transformOrigin: Item.Top
        scale: hud.fit

        Race.QualifyingClock {
            objectName: "qualifyingClock"
            anchors.horizontalCenter: parent.horizontalCenter
            now: hud.model.qualifying
        }
        Race.QualifyingGrid {
            objectName: "qualifyingGrid"
            anchors.horizontalCenter: parent.horizontalCenter
            rows: hud.race.qualifiers
        }
        // The race's last lap, as the leader starts it
        Rectangle {
            objectName: "finalLapNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.racing && hud.race.finalLap
            width: lastLap.width + 26
            height: 40
            radius: Ui.Theme.rowRadius
            color: Ui.Theme.alpha(Ui.Theme.void_, 0.84)
            border.width: 1
            border.color: Ui.Theme.alpha(Ui.Theme.caution, 0.7)

            Row {
                id: lastLap

                x: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Race.Flag {
                    anchors.verticalCenter: parent.verticalCenter
                    kind: "white"
                    size: 22
                }
                Ui.UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "disp"
                    size: 17
                    lineHeightFactor: 1
                    color: Ui.Theme.caution
                    text: "Final lap"
                }
            }
        }
        Race.ControlNotice {
            objectName: "limitsNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.model.limits
            slim: hud.model.noticesCompact
        }
        Notice {
            objectName: "wrongWayNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.model.wrongWay
            icon: "warning"
            title: "Wrong way"
            detail: "Turn around"
            urgent: true
        }
        PitPill {
            objectName: "pitPill"
            anchors.horizontalCenter: parent.horizontalCenter
            pit: hud.model.pit
        }
        Notice {
            objectName: "lowFuelNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.model.lowFuel !== ""
            tone: urgent ? "bad" : "warn"
            icon: "fuel"
            title: urgent ? "Fuel critical" : "Low fuel"
            detail: hud.model.fuelLeft
            urgent: hud.model.lowFuel === "critical"
        }
        RecoveryPrompt {
            objectName: "recoveryPrompt"
            anchors.horizontalCenter: parent.horizontalCenter
            recovery: hud.model.recovery
            bindings: hud.bindings
            slim: hud.model.noticesCompact
            onTowAsked: hud.day.askTow()
        }
        Race.FlagNotice {
            objectName: "safetyCarPlate"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.race.safetyCar
            slim: hud.model.noticesCompact
        }
        Race.FlagNotice {
            objectName: "flagNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.race.flag
            slim: hud.model.noticesCompact
        }
        Race.ControlNotice {
            objectName: "raceCall"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.race.call
            slim: hud.model.noticesCompact
        }
        // Why the car doesn't follow the player's hands
        Notice {
            objectName: "inputOffNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: title !== ""
            tone: "warn"
            icon: "warning"
            title: hud.model.inputOff.title ?? ""
            detail: hud.model.inputOff.detail ?? ""
            slimDetail: hud.model.inputOff.how ?? ""
        }
        // The road asks for other tyres
        Item {
            objectName: "tyreCall"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.model.tyreCall.words !== undefined
            width: Math.max(240, tyreCallRow.width + 20)
            height: 34

            Race.NoticeGlass {
                anchors.fill: parent
                ring: Ui.Theme.alpha(Ui.Theme.info, 0.6)
            }
            Row {
                id: tyreCallRow

                x: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12

                Ui.Badge {
                    anchors.verticalCenter: parent.verticalCenter
                    tone: "info"
                    variant: "solid"
                    size: "sm"
                    text: "Tyres"
                }
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Garage.CompoundGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        compound: hud.model.tyreCall.compound ?? "soft"
                        width: 15
                        height: 15
                    }
                    Ui.UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "disp"
                        size: 15
                        lineHeightFactor: 1
                        text: hud.model.tyreCall.words ?? ""
                    }
                }
            }
        }
        DamageAlert {
            objectName: "damageAlert"
            anchors.horizontalCenter: parent.horizontalCenter
            alert: hud.model.damageAlert
        }
        // A preset of the car's dials put on, or saved: one line, for a moment
        Rectangle {
            objectName: "presetNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.mfd.notice.name !== undefined
            width: presetRow.width + 28
            height: 32
            radius: height / 2
            color: Ui.Theme.alpha(Ui.Theme.carbon, 0.95)
            border.width: 1
            border.color: Ui.Theme.line

            Row {
                id: presetRow

                anchors.centerIn: parent
                spacing: 6

                Ui.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "ers"
                    size: 16
                    colour: Ui.Theme.slate
                }
                Ui.UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    weight: 400
                    color: Ui.Theme.fog
                    text: hud.mfd.notice.label ?? ""
                }
                Ui.UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    weight: 600
                    text: hud.mfd.notice.name ?? ""
                }
            }
        }
        // The view just changed to
        Rectangle {
            id: viewNotice

            property string view: hud.day.seat
            property bool told: false

            objectName: "viewNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: told && !hud.paused
            width: viewRow.width + 28
            height: 32
            radius: height / 2
            color: Ui.Theme.alpha(Ui.Theme.carbon, 0.95)
            border.width: 1
            border.color: Ui.Theme.line
            onViewChanged: {
                told = hud.visible && !hud.paused;
                if (told)
                    viewTold.restart();
            }

            Timer {
                id: viewTold

                interval: 2200
                onTriggered: viewNotice.told = false
            }
            Connections {
                target: hud

                function onVisibleChanged() {
                    if (!hud.visible)
                        viewNotice.told = false;
                }
            }
            Row {
                id: viewRow

                anchors.centerIn: parent
                spacing: 6

                Ui.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "camera"
                    size: 16
                    colour: Ui.Theme.slate
                }
                Ui.UiText {
                    objectName: "viewName"
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    weight: 600
                    text: hud.viewNames[viewNotice.view] ?? viewNotice.view
                }
            }
        }
    }
}
