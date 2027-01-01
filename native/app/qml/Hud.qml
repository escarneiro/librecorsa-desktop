import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import LibreCorsa.Native
import "hud"
import "ui" as Ui
import "garage" as Garage
import "race" as Race
import "hud/layouts.js" as Layouts
import "settings/rows.js" as Defs

// The HUD: one of the layouts in hud/ (`hud.preset`), and what is the same over all of them (F1TelemetryHud.tsx): the names
// and the radar over the road, the gaps in the race, the damage, the in-car menu, the notices. The layout says where it
// leaves room (HudLayout.qml).
Item {
    id: hud

    required property QtObject model
    /// The in-car menu's (MfdModel), and the keys and buttons that it shows (ControlBindings)
    required property QtObject mfd
    required property QtObject bindings
    /// Where the player has put its groups, and their editing (HudEditorModel)
    required property QtObject editor
    /// The player's settings (SceneControls::settingValues)
    required property var settings
    /// The race against the computer's drivers (RaceModel), while `racing`
    required property QtObject race
    property bool racing: false
    property bool paused: false
    /// The hour and the weather are SceneControls'
    required property QtObject day
    /// The free camera's key, or ""
    property string freeKey: ""
    /// The odometer, for testing (SceneControls::odometerShown)
    property bool odometerShown: false
    /// The strength that the force's meter suggests, for this car
    signal forceTaken
    /// A layout's own choice, for the settings file: the page that its box has open
    signal settingAsked(string key, var value)
    /// The last lap is wanted as a file
    signal lapSaveAsked
    signal telemetryAsked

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

    /// Under what the layout has at the top centre
    readonly property real layoutEnd: layout.item?.topEnd ?? 0
    /// Of the odometer
    readonly property real odometerTop: Math.max(edge, mirrorEnd, layoutEnd)

    /// By what the layout has at the bottom centre
    readonly property real centreTaken: edge + (layout.item?.bottomTaken ?? 0) * fit

    // As the layout shown has them
    readonly property real fit: layout.item?.fit ?? 1
    readonly property real edge: layout.item?.edge ?? 14
    readonly property real cornerEdge: layout.item?.cornerEdge ?? 10

    /// A group's size, of its own and the HUD's
    function fitOf(part) {
        return fit * (editor.parts[part]?.scale ?? 1);
    }
    // The layout that is moved is the one shown
    Binding {
        target: hud.editor
        property: "layout"
        value: Layouts.shown(hud.settings["hud.preset"])
    }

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
    readonly property string monoFamily: Ui.Theme.mono

    readonly property var viewNames: ({ cockpit: "Cockpit", dash: "Dash", tv_pod: "T-cam", hood: "Hood", nose: "Nose",
                                        chase_close: "Chase close", chase: "Chase", chase_far: "Chase far", around: "Around the car",
                                        cockpit_shoulder: "Shoulder", chase_low: "Chase low", helicopter: "Helicopter",
                                        tv_side: "Trackside TV", free: "Free camera" })

    /// A text of the free camera's notice, with its gamepad button as printed there
    function withButton(text) {
        const n = model.inputOff.button ?? -1;
        return (text ?? "").replace("{button}", Defs.texts.padButtonNames[Ui.Navigation.family]?.[n] || Defs.texts.padButtonLabels[n] || "");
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
        readonly property color ring: tone === "neutral" ? Ui.Theme.line : tone === "bad" ? Ui.Theme.alpha(Ui.Theme.loss, 0.7) : Ui.Theme.alpha(Ui.Theme.caution, 0.6)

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
        id: radar

        objectName: "hudRadar"
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.58 - height / 2
        width: 168
        height: 168
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: radar; part: "center" }
        detail: hud.fit * Screen.devicePixelRatio
        model: hud.model
        // Shown to be placed too, with no car near
        opacity: hud.editor.editing ? 1 : hud.model.radarOpacity
        visible: opacity > 0 && (!hud.editor.editing || hud.settings["hud.radar"]) && !layout.item?.ownRadar && !hud.mfd.radarOpen

        Behavior on opacity {
            NumberAnimation {
                duration: 150
                easing.type: Easing.OutQuad
            }
        }
    }


    Loader {
        id: layout

        /// By the web's names (layouts.js)
        readonly property var kinds: ({ blade: blade, trackside: trackside, "pit-wall": pitWall, endurance: endurance, "racing-line": racingLine, bare: minimal, touring: gtLike, formula: f1Like, "gt-sim": accLike,
                                          tinypedal: tinyPedal, irdashies: irDashies, racevision: raceVision, h2h: headToHead, retro: retro, blocks: blocks, "grand-prix": grandPrix })

        objectName: "hudLayout"
        anchors.fill: parent
        sourceComponent: kinds[Layouts.shown(hud.settings["hud.preset"])]

        Component {
            id: blade

            BladeLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: trackside

            TracksideLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: pitWall

            PitWallLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
                onChosen: (key, value) => hud.settingAsked(key, value)
            }
        }
        Component {
            id: endurance

            EnduranceLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
                onChosen: (key, value) => hud.settingAsked(key, value)
            }
        }
        Component {
            id: racingLine

            RacingLineLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
                onChosen: (key, value) => hud.settingAsked(key, value)
            }
        }
        Component {
            id: gtLike

            GtLikeLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: f1Like

            F1LikeLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: accLike

            AccLikeLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
                className: hud.className
                classColour: hud.classColour
            }
        }
        Component {
            id: tinyPedal

            TinyPedalLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: irDashies

            IrDashiesLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: raceVision

            RaceVisionLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
                className: hud.className
            }
        }
        Component {
            id: headToHead

            HeadToHeadLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: retro

            RetroLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: blocks

            BlocksLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: grandPrix

            GrandPrixLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
        Component {
            id: minimal

            MinimalLayout {
                model: hud.model
                race: hud.race
                day: hud.day
                settings: hud.settings
                racing: hud.racing
                mirrorEnd: hud.mirrorEnd
                editor: hud.editor
            }
        }
    }

    // What the layout goes on under
    Binding {
        target: layout.item
        property: "menuPanel"
        value: mfdPanel
    }
    Binding {
        target: layout.item
        property: "extraTaken"
        value: leftExtra.height * hud.fit
    }
    // Under what the layout has at the top left
    Column {
        id: leftExtra

        x: layout.item?.extraX ?? 0
        y: layout.item?.extraY ?? 0
        width: layout.item?.extraWidth ?? 0
        transform: [
            Scale {
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: leftExtra; part: "top-left"; originX: hud.edge; originY: hud.edge }
        ]

        // The cars before and behind in the race (SplitGaps)
        Item {
            width: 1
            height: 12
            visible: splitGaps.visible
        }
        Rectangle {
            id: splitGaps

            objectName: "hudSplits"
            visible: hud.settings["hud.splitGaps"] && splitRows.count > 0 && !layout.item?.ownSplits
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
            open: hud.model.openCar
            visible: damage.overall !== undefined && !layout.item?.ownDamage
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


    // Bottom right: the in-car menu, beside the layout's instrument where there is room for it, else above; or at the top
    // right, under what the layout has there; or over the box that the layout has in a bottom corner.
    // Which of them holds until the room is 8 px past the limit, so a line that grows doesn't make it hop
    Mfd {
        id: mfdPanel

        objectName: "mfd"
        model: hud.mfd
        hud: hud.model
        bindings: hud.bindings

        readonly property real widest: Math.max(width, suspensionPlate.visible ? suspensionPlate.width : 0)
        readonly property real room: hud.width / 2 - hud.cornerEdge - (layout.item?.bottomWidth ?? 0) / 2 * hud.fitOf("bottom-center")
                                      - widest * hud.fitOf("bottom-right")
        readonly property bool atTop: (layout.item?.menuTop ?? 0) > 0
        readonly property string over: layout.item?.menuOver ?? ""
        readonly property bool atLeft: over === "left"
        readonly property string corner: atTop ? "top-right" : atLeft ? "bottom-left" : "bottom-right"
        property bool beside: true
        onRoomChanged: beside = room >= (beside ? -8 : 8)

        // The inputs' column has the bottom of that corner
        readonly property real inputsUnder: atLeft && !layout.item.forceAtRight && inputs.height > 0 ? inputs.height + 8 : 0

        readonly property real floor: hud.edge + (over !== "" ? ((atLeft ? layout.item.leftTaken + (layout.item.leftTaken > 0 ? 8 : 0) + inputsUnder : layout.item.rightTaken + 8)) * hud.fit
                                                  : beside ? 0 : Math.round((layout.item?.bottomRest ?? 0) * hud.fitOf("bottom-center")))
        readonly property real ceiling: atTop ? layout.item.menuTop + (visible ? (height + 8) * hud.fit : 0) : 0
        x: atLeft ? hud.cornerEdge : hud.width - hud.cornerEdge - width
        y: atTop ? layout.item.menuTop : hud.height - floor - (suspensionPlate.visible ? (suspensionPlate.height + 8) * hud.fit : 0) - height
        transform: [
            Scale {
                origin.x: mfdPanel.atLeft ? 0 : mfdPanel.width
                origin.y: mfdPanel.atTop ? 0 : mfdPanel.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: mfdPanel; part: mfdPanel.corner
                       originY: mfdPanel.atTop ? hud.edge : hud.height - (mfdPanel.over !== "" ? hud.edge : mfdPanel.floor) }
        ]
    }
    // Under it, for whoever asked to see how the suspension works
    SuspensionPlate {
        id: suspensionPlate

        objectName: "suspensionPlate"
        now: hud.model.suspension
        className: hud.className
        classColour: hud.classColour
        x: mfdPanel.atLeft ? hud.cornerEdge : hud.width - hud.cornerEdge - width
        y: mfdPanel.atTop ? mfdPanel.ceiling : hud.height - mfdPanel.floor - height
        transform: [
            Scale {
                origin.x: mfdPanel.atLeft ? 0 : suspensionPlate.width
                origin.y: mfdPanel.atTop ? 0 : suspensionPlate.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: suspensionPlate; part: mfdPanel.corner
                       originY: mfdPanel.atTop ? hud.edge : hud.height - (mfdPanel.over !== "" ? hud.edge : mfdPanel.floor) }
        ]
    }
    // The lap just driven, above what it would cover at the bottom right
    LapSummary {
        id: lapSummary

        objectName: "lapSummary"
        // In the window's own pixels: over the menu or what the layout has in that corner, and over the bottom's middle
        // where it reaches so far
        readonly property real overCorner: mfdPanel.visible && mfdPanel.corner === "bottom-right" ? mfdPanel.y + mfdPanel.height * (1 - hud.fit)
                                           : (layout.item?.rightTaken ?? 0) > 0 ? hud.height - hud.edge - layout.item.rightTaken * hud.fit : hud.height
        readonly property bool overMiddle: hud.width - 16 - width < hud.width / 2 + (layout.item?.bottomWidth ?? 0) / 2 * hud.fit
        readonly property real bottomAt: Math.min(hud.height - 16, overCorner - 10, overMiddle ? hud.height - hud.edge - (layout.item?.bottomTaken ?? 0) * hud.fit - 10 : hud.height)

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
        onSavedAsked: hud.lapSaveAsked()
        onTelemetryAsked: hud.telemetryAsked()
    }

    // Bottom left: the driver's inputs (where the layout keeps them there), the steering wheel's force in their place where
    // it has one, or both
    Column {
        id: inputs

        objectName: "hudInputs"
        readonly property bool forceShown: hud.model.force.amount !== undefined
        readonly property real room: Math.min(hud.width, hud.height * 2.4) / 2 - hud.cornerEdge - (layout.item?.bottomWidth ?? 0) / 2 * hud.fitOf("bottom-center")
                                      - width * hud.fitOf("bottom-left")
        property bool beside: true
        onRoomChanged: beside = room >= (beside ? -8 : 8)

        /// In the other corner, over what the layout has there
        readonly property bool atRight: layout.item?.forceAtRight ?? false
        readonly property real taken: (atRight ? layout.item?.rightTaken : layout.item?.leftTaken) ?? 0

        x: atRight ? hud.width - hud.cornerEdge - width : hud.cornerEdge
        y: hud.height - height - hud.edge - (beside ? 0 : Math.round((layout.item?.bottomRest ?? 0) * hud.fitOf("bottom-center")))
           - (taken > 0 ? (taken + 8) * hud.fit : 0)
        spacing: 8
        transform: [
            Scale {
                origin.x: inputs.atRight ? inputs.width : 0
                origin.y: inputs.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: inputs; part: inputs.atRight ? "bottom-right" : "bottom-left"; originY: inputs.taken > 0 ? hud.height - hud.edge : inputs.y + inputs.height }
        ]

        InputsPlate {
            visible: (layout.item?.inputsAtLeft ?? false) && (!inputs.forceShown || hud.settings["hud.inputTrace"])
        }
        ForcePlate {
            visible: inputs.forceShown
        }
    }

    // The inputs over the bottom's middle, for whoever asked for them
    InputsPlate {
        id: middleInputs

        objectName: "hudInputsMiddle"
        visible: hud.settings["hud.inputTrace"] && layout.item !== null && !layout.item.inputsAtLeft && !layout.item.ownInputs
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hud.edge + ((layout.item?.bottomTaken ?? 0) + 40) * hud.fit
        transformOrigin: Item.Bottom
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: middleInputs; part: "bottom-center" }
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
        id: notices

        objectName: "hudNotices"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(20, hud.topTaken, hud.mirrorEnd, hud.startEnd, hud.layoutEnd, hud.odometerShown ? hud.odometerTop + 44 * hud.fit : 0)
        spacing: 12
        transformOrigin: Item.Top
        scale: hud.fit
        transform: PartMove { editor: hud.editor; target: notices; part: "top-center" }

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
            call: layout.item?.ownCalls ? ({}) : hud.model.limits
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
            pit: layout.item?.ownPit ? ({}) : hud.model.pit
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
        // The moving wing and the overtake mode: what race control says, a straight ahead, a press that is kept
        Rectangle {
            id: flapNotice

            readonly property var said: hud.model.flapNotice

            objectName: "flapNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: said.text !== undefined
            width: flapRow.width + 24
            height: 40
            radius: Ui.Theme.rowRadius
            color: Ui.Theme.alpha(Ui.Theme.void_, 0.84)
            border.width: 1
            border.color: "#1affffff"

            Row {
                id: flapRow

                x: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                Ui.Badge {
                    anchors.verticalCenter: parent.verticalCenter
                    size: "lg"
                    tone: flapNotice.said.tone ?? "info"
                    variant: flapNotice.said.variant ?? "solid"
                    icon: flapNotice.said.icon ?? ""
                    text: flapNotice.said.badge ?? ""
                }
                Ui.UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "disp"
                    size: 16
                    lineHeightFactor: 1
                    text: flapNotice.said.text ?? ""
                }
            }
        }
        // A new piece of music
        Notice {
            objectName: "musicNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            visible: hud.day.music.announced
            tone: "neutral"
            icon: "music"
            title: hud.day.music.title
            detail: hud.day.music.composer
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
            call: layout.item?.ownCalls ? ({}) : hud.race.safetyCar
            slim: hud.model.noticesCompact
        }
        Race.FlagNotice {
            objectName: "directorFlag"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.race.director
            slim: hud.model.noticesCompact
        }
        Race.FlagNotice {
            objectName: "toServe"
            anchors.horizontalCenter: parent.horizontalCenter
            call: hud.race.toServe
            slim: hud.model.noticesCompact
        }
        Race.FlagNotice {
            objectName: "flagNotice"
            anchors.horizontalCenter: parent.horizontalCenter
            call: layout.item?.ownCalls ? ({}) : hud.race.flag
            slim: hud.model.noticesCompact
        }
        Race.ControlNotice {
            objectName: "raceCall"
            anchors.horizontalCenter: parent.horizontalCenter
            call: layout.item?.ownCalls ? ({}) : hud.race.call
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
            detail: hud.withButton(hud.model.inputOff.detail)
            slimDetail: hud.withButton(hud.model.inputOff.how)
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
            height: viewHint.visible ? 46 : 32
            radius: 16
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

                interval: viewNotice.view === "free" ? 4600 : 2200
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
                Column {
                    anchors.verticalCenter: parent.verticalCenter

                    Ui.UiText {
                        objectName: "viewName"
                        size: 13
                        weight: 600
                        text: hud.viewNames[viewNotice.view] ?? viewNotice.view
                    }
                    Ui.UiText {
                        id: viewHint

                        objectName: "viewHint"
                        visible: viewNotice.view === "free"
                        role: "data"
                        size: 11
                        color: Ui.Theme.fog
                        text: Defs.texts.display.camera.freeCameraHint + (hud.freeKey !== "" ? ` · ${hud.freeKey} exit` : "")
                    }
                }
            }
        }
    }
}
