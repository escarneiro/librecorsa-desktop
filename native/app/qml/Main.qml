import QtQuick
import QtQuick.Controls.Basic
import "ui" as Ui
import "settings" as Settings
import "garage" as Garage
import "conditions" as Conditions
import "race" as Race
import "show" as Show
import "career" as Career
import "online" as Online

// Laid over the 3D scene: the title screen, the HUD while driving, the pause menu, and with --dev the test panel
// (the scene's own controls, the devices, the sound and force tests) in place of the title screen. Where nothing here
// takes a click or a key, the scene gets it.
Item {
    id: root

    // SceneControls (scene_controls.hpp)
    required property QtObject scene
    // InputStatus (input_status.hpp)
    required property QtObject input
    // SoundTest (sound_test.hpp)
    required property QtObject sound
    // ForceTest (force_test.hpp)
    required property QtObject force
    /// What the title screen says of the circuit and the car (title_content.hpp)
    readonly property var content: root.scene.content
    /// The test panel in place of the title screen
    property bool dev: false
    /// What an action's key is, for a button's name: " (C)"
    function keyFor(action) {
        const keys = scene.bindings.keys[action];
        return keys.length > 0 ? ` (${keys[0]})` : "";
    }
    readonly property var actionWords: ({
        throttle: "throttle", brake: "brake", steerLeft: "left", steerRight: "right", shiftUp: "gear up", shiftDown: "gear down",
        neutral: "neutral", handbrake: "handbrake", camera: "view", freeCamera: "free camera", tvCamera: "trackside TV", restart: "grid start", autopilot: "autopilot", hud: "HUD",
        racingLine: "racing line", headlights: "headlights"
    })
    /// A page lies over the drive
    readonly property bool pageOpen: settingsScreen.visible || garageScreen.visible || conditionsScreen.visible || telemetryScreen.visible || raceSettingsScreen.visible || careerScreen.visible || multiplayerScreen.visible
    /// No settings were kept yet
    property bool firstRun: false

    // The HUD while a car is driven, under the panel
    Hud {
        id: hud

        freeKey: (root.scene.bindings.keys["freeCamera"] ?? [])[0] ?? ""

        objectName: "hud"

        anchors.fill: parent
        model: root.scene.hud
        mfd: root.scene.mfd
        bindings: root.scene.bindings
        editor: root.scene.hudEditor
        settings: root.scene.settingValues
        onForceTaken: root.scene.takeSuggestedForce()
        onLapSaveAsked: root.scene.saveLap()
        // The drive waits meanwhile, and goes on from the pause menu
        onTelemetryAsked: {
            root.scene.paused = true;
            telemetryScreen.openLaps();
        }
        onSettingAsked: (key, value) => root.scene.setSettings({ [key]: value })
        day: root.scene
        className: titleScreen.classNames[titleScreen.car.classId] || "Road"
        classColour: titleScreen.classColours[titleScreen.car.classId] || "amber"
        race: root.scene.race
        racing: root.scene.racing
        paused: root.scene.paused
        odometerShown: root.scene.odometerShown
        mirror: root.scene.mirrorPlace
        startEnd: raceBoard.visible && raceBoard.reach > 0 ? raceBoard.reach + 8 : 0
        topTaken: usagePlate.visible ? usagePlate.y + (usagePlate.height + 8) * fit : 0
        // The editor opens on all of it
        visible: model.shown && (hudEditor.visible || (root.scene.hudShown && !root.scene.forPictures && !root.scene.seatPanel && !root.scene.replaying && !root.scene.watching
                                                       && !root.scene.preRaceShow.playing && !raceBoard.podiumShown && !raceBoard.resultsShown))
        // Under the Settings screen only the scene shows, blurred (the interface isn't): hidden by opacity, so the
        // focus to go back to stays where it was
        opacity: root.pageOpen ? 0 : 1
    }

    RaceBoard {
        id: raceBoard

        objectName: "raceBoard"
        anchors.fill: parent
        history: root.scene.recentRaces
        race: root.scene.race
        show: root.scene.raceShow
        topTaken: Math.max(hud.topTaken, hud.mirrorEnd, hud.layoutEnd)
        bottomTaken: hud.centreTaken
        fit: hud.fit
        editor: root.scene.hudEditor
        bindings: root.scene.bindings
        autopilot: root.scene.autopilot
        circuit: (root.content.circuit || {}).name || ""
        ring: root.scene.settingValues["hud.preset"] === "touring" && root.scene.settingValues["hud.gtLike.countdown"] ? root.scene.hud.games : null
        onRestartAsked: root.scene.restartRace()
        onReplayAsked: root.scene.openReplay(true, true)
        // Looked at as the result opens
        replays: resultsShown && root.scene.hasReplay()
        onMenuAsked: root.scene.toTitle()
        career: root.scene.careerRound
        canRestart: root.scene.canRestart
        onPauseAsked: root.scene.paused = true
        visible: root.scene.racing && !root.scene.preRaceShow.playing && !root.scene.forPictures && !root.scene.seatPanel && !root.scene.replaying
                 && (!root.scene.paused || (hudEditor.visible && root.scene.race.phase === "lights"))
    }

    // The HUD just hidden, and how to have it back
    Rectangle {
        id: hiddenNote

        property bool told: false

        objectName: "hudHiddenNote"
        visible: told && root.scene.live && !root.scene.forPictures && !root.pageOpen && !root.scene.paused
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: hiddenText.width + 32
        height: 36
        radius: Ui.Theme.rowRadius
        color: Ui.Theme.alpha(Ui.Theme.void_, 0.84)
        border.width: 1
        border.color: Ui.Theme.white(0.1)

        Connections {
            target: root.scene

            function onHudShownChanged() {
                hiddenNote.told = !root.scene.hudShown;
                hiddenTold.restart();
            }
        }
        Timer {
            id: hiddenTold

            interval: 2500
            onTriggered: hiddenNote.told = false
        }
        Ui.UiText {
            id: hiddenText

            readonly property string key: (root.scene.bindings.keys["hud"] ?? [])[0] ?? ""

            anchors.centerIn: parent
            role: "title"
            size: 13
            text: key !== "" ? "HUD off · " + key + " to show" : "HUD off"
        }
    }

    // Before a career's round
    Loader {
        objectName: "preRaceShow"
        anchors.fill: parent
        active: root.scene.preRaceShow.playing && !root.scene.forPictures
        visible: !root.scene.paused && !root.pageOpen
        sourceComponent: Show.PreRaceShow {
            show: root.scene.preRaceShow
        }
    }

    // Under the notices of a drive alone
    CalibrationChip {
        objectName: "calibrationChip"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(20, hud.topTaken + 10, hud.mirrorEnd + 10, hud.layoutEnd + 10)
        transformOrigin: Item.Top
        scale: hud.fit
        calibration: root.scene.live && hud.visible && !root.pageOpen && !root.scene.paused ? root.scene.calibration : ({})
    }

    // Without the HUD the car that can't go on still says so
    RecoveryPrompt {
        objectName: "recoveryAlone"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 20
        recovery: root.scene.live && !root.scene.watching && !root.scene.hudShown && !root.scene.forPictures && !root.scene.seatPanel && !root.scene.replaying && !root.scene.paused
                    && !raceBoard.podiumShown && !root.scene.preRaceShow.playing
                  ? root.scene.hud.recovery : ({})
        bindings: root.scene.bindings
        onTowAsked: root.scene.askTow()
    }

    // The computer's use, for testing: with or without the HUD, under the odometer's place at the top centre. The
    // screens that cover the scene cover it too.
    Rectangle {
        id: usagePlate

        objectName: "usagePlate"
        visible: root.scene.usageShown && !root.scene.title && !root.scene.forPictures
        opacity: root.pageOpen ? 0 : 1
        anchors.horizontalCenter: parent.horizontalCenter
        y: hud.odometerTop + (hud.visible && hud.odometerShown ? 44 * hud.fit : 0)
        width: usageText.implicitWidth + 28
        height: usageText.implicitHeight + 16
        color: hud.plate
        transformOrigin: Item.Top
        scale: hud.fit

        Text {
            id: usageText

            anchors.centerIn: parent
            // Its spaces keep the columns in place
            textFormat: Text.PlainText
            text: root.scene.usage
            color: hud.chalk
            font.family: hud.monoFamily
            font.pixelSize: 14
            font.variableAxes: ({ "wght": 600 })
        }
    }

    Title {
        id: titleScreen

        objectName: "titleScreen"
        anchors.fill: parent
        scene: root.scene
        content: root.content
        firstRun: root.firstRun
        visible: root.scene.title && !root.scene.forPictures
        opacity: settingsScreen.visible || telemetryScreen.visible || careerScreen.visible ? 0 : 1
        onSettingsAsked: settingsScreen.open()
        onTelemetryAsked: telemetryScreen.openLaps()
        onCareerAsked: careerScreen.open()
        onProfileAsked: settingsScreen.open("profile")
    }

    Rectangle {
        visible: root.dev && !root.scene.title && !root.scene.forPictures
        // The keys go to its first button, as when it was the whole interface
        onVisibleChanged: if (visible)
            spinButton.forceActiveFocus()
        x: 24
        y: 24
        width: column.width + 32
        height: column.height + 32
        radius: 8
        color: "#b0101820"

        Column {
            id: column
            x: 16
            y: 16
            spacing: 12

            Text {
                color: "white"
                font.pixelSize: 18
                text: root.scene.status
            }
            Button {
                id: spinButton

                objectName: "spinButton"
                focus: root.dev
                text: root.scene.spinning ? "Stop" : "Spin"
                onClicked: root.scene.spinning = !root.scene.spinning
            }
            Button {
                objectName: "flyButton"
                text: root.scene.flying ? "Back to the car" : "Fly round the lap"
                onClicked: root.scene.flying = !root.scene.flying
            }
            // Wraps: the lap timing has the top right corner
            Flow {
                width: 660
                spacing: 12

                Button {
                    objectName: "driveButton"
                    visible: root.scene.hasRecording
                    text: root.scene.driving ? "Stop the recorded lap" : "Play the recorded lap"
                    onClicked: root.scene.driving = !root.scene.driving
                }
                Button {
                    objectName: "liveButton"
                    enabled: root.scene.canAutopilot
                    text: root.scene.live ? "Leave the car" : "Drive it yourself"
                    onClicked: root.scene.live = !root.scene.live
                }
                Button {
                    objectName: "autopilotButton"
                    enabled: root.scene.canAutopilot
                    text: root.scene.autopilot ? "Take the controls" : "Let the autopilot drive"
                    onClicked: root.scene.autopilot = !root.scene.autopilot
                }
                Button {
                    visible: root.scene.driving || root.scene.live
                    text: "View: " + root.scene.seat + root.keyFor("camera")
                    onClicked: root.scene.changeSeat()
                }
                Button {
                    objectName: "pauseButton"
                    visible: root.scene.live
                    text: "Pause (Esc)"
                    onClicked: root.scene.paused = true
                }
                Button {
                    objectName: "gridStartButton"
                    visible: root.scene.live
                    text: "Grid start" + root.keyFor("restart")
                    onClicked: root.scene.restart()
                }
                Button {
                    objectName: "speedUnitButton"
                    text: root.scene.speedUnit === "mph" ? "Speed: mph" : "Speed: km/h"
                    onClicked: root.scene.speedUnit = root.scene.speedUnit === "mph" ? "kmh" : "mph"
                }
                // Until the browsers come (step 5.5, part 3): each listed in turn
                Button {
                    objectName: "nextCarButton"
                    enabled: !root.scene.loading
                    text: root.scene.loading ? "Loading…" : "Car: " + (root.content.car || {}).title + " — next"
                    onClicked: root.scene.nextCar()
                }
                Button {
                    objectName: "nextCircuitButton"
                    enabled: !root.scene.loading
                    text: root.scene.loading ? "Loading…" : "Circuit: " + (root.content.circuit || {}).name + " — next"
                    onClicked: root.scene.nextCircuit()
                }
                Button {
                    objectName: "forceFeedbackButton"
                    text: root.scene.forceFeedback ? "Force feedback: on" : "Force feedback: off"
                    onClicked: root.scene.forceFeedback = !root.scene.forceFeedback
                }
            }
            Text {
                visible: text !== ""
                color: "#ff8080"
                font.pixelSize: 16
                textFormat: Text.PlainText
                text: root.scene.loadProblem
            }
            Text {
                visible: text !== ""
                color: "white"
                font.pixelSize: 16
                textFormat: Text.PlainText
                text: root.scene.instruments
            }
            Text {
                visible: text !== ""
                width: 420
                wrapMode: Text.Wrap
                color: "#ffc04d"
                font.pixelSize: 13
                textFormat: Text.PlainText
                text: root.scene.problem
            }
            Text {
                color: "#c0c8d0"
                font.pixelSize: 13
                textFormat: Text.PlainText
                text: root.scene.live
                      ? "Keys: " + ["throttle", "brake", "steerLeft", "steerRight", "shiftUp", "shiftDown", "neutral", "handbrake", "camera", "restart",
                                   "autopilot", "hud", "racingLine", "headlights"].filter(a => root.scene.bindings.keys[a].length > 0)
                                  .map(a => `${root.scene.bindings.keys[a][0]} ${root.actionWords[a]}`).join(", ") + ".\n"
                        + "Settings › Controls changes them, and the gamepad's and the wheel's buttons.\n"
                        + "Wheel: both gear paddles together neutral; the clutch counts once pressed.\n"
                        + "Force feedback pulls the wheel while you drive with it, not with the autopilot.\n"
                        + "Esc pauses, Ctrl+Q quits. Drag to look around; the mouse wheel zooms."
                      : "Drag to look around, or use the arrow keys. The mouse wheel zooms."
            }
            Row {
                spacing: 12

                Button {
                    objectName: "toneButton"
                    text: root.sound.playing ? "Stop tone" : "Play tone"
                    onClicked: root.sound.playing = !root.sound.playing
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    color: "#c0c8d0"
                    font.pixelSize: 13
                    textFormat: Text.PlainText
                    text: root.sound.status
                }
            }
            Button {
                objectName: "forceButton"
                enabled: root.force.available || root.force.running
                text: root.force.running ? "STOP (any key or click)" : "Test force feedback"
                // While it runs, the window itself takes every key and click
                onClicked: root.force.start()
            }
            Text {
                visible: text !== ""
                color: root.force.running ? "#ffc04d" : "#c0c8d0"
                font.pixelSize: root.force.running ? 16 : 13
                textFormat: Text.PlainText
                text: root.force.status
            }
            Text {
                visible: root.input.devices.length === 0
                color: "white"
                font.pixelSize: 14
                text: "No wheel or gamepad plugged in"
            }
            Repeater {
                model: root.input.devices

                Column {
                    id: device
                    required property int index
                    required property var modelData
                    readonly property var state: root.input.states[index]
                    spacing: 6

                    Text {
                        color: "white"
                        font.pixelSize: 14
                        textFormat: Text.PlainText
                        text: device.modelData.name
                    }
                    Repeater {
                        model: device.modelData.bars

                        Row {
                            id: bar
                            required property int index
                            required property var modelData
                            readonly property real value: device.state?.values[index] ?? 0
                            spacing: 8

                            Text {
                                width: 64
                                color: "#c0c8d0"
                                font.pixelSize: 13
                                text: bar.modelData.name
                            }
                            Rectangle {
                                width: 260
                                height: 14
                                anchors.verticalCenter: parent.verticalCenter
                                color: "#40ffffff"

                                Rectangle {
                                    readonly property real origin: bar.modelData.centred ? parent.width / 2 : 0
                                    readonly property real reach: bar.value * (parent.width - origin)
                                    x: origin + Math.min(0, reach)
                                    width: Math.abs(reach)
                                    height: parent.height
                                    color: "#3fa7ff"
                                }
                            }
                            Text {
                                color: "#c0c8d0"
                                font.pixelSize: 13
                                text: (bar.value * 100).toFixed(0) + " %"
                            }
                        }
                    }
                    Text {
                        color: "#c0c8d0"
                        font.pixelSize: 13
                        textFormat: Text.PlainText
                        text: "Buttons held: " + (device.state?.buttons || "none")
                    }
                }
            }
        }
    }

    // Over everything while the live car is paused
    PauseMenu {
        anchors.fill: parent
        scene: root.scene
        visible: root.scene.paused && !root.scene.forPictures && !hudEditor.visible
        opacity: root.pageOpen ? 0 : 1
    }

    Online.WatchHud {
        objectName: "watchHud"
        anchors.fill: parent
        scene: root.scene
        visible: root.scene.watching && root.scene.hudShown && !root.scene.paused && !root.scene.replaying && !root.scene.forPictures
        opacity: root.pageOpen ? 0 : 1
    }
    ReplayBar {
        id: replayBar

        objectName: "replayBar"
        anchors.fill: parent
        scene: root.scene
        model: root.scene.replay
        settings: root.scene.settingValues
        exitKey: (root.scene.bindings.keys["replay"] ?? [])[0] ?? ""
        freeKey: (root.scene.bindings.keys["freeCamera"] ?? [])[0] ?? ""
        visible: root.scene.replaying && !root.scene.paused && !root.scene.forPictures
        opacity: root.pageOpen ? 0 : 1
    }
    Binding {
        target: root.scene
        property: "replayPicks"
        value: replayBar.visible && replayBar.picking
    }

    // Beside the view that it moves, while the car waits
    SeatPanel {
        objectName: "seatPanel"
        anchors.fill: parent
        scene: root.scene
        visible: root.scene.seatPanel && !root.scene.forPictures
        opacity: root.pageOpen ? 0 : 1
    }

    // Over the pause menu
    Garage.GarageScreen {
        id: garageScreen

        objectName: "garageScreen"
        scene: root.scene
        className: titleScreen.classNames[(root.scene.content.car || {}).classId] || "Road"
        classColour: titleScreen.classColours[(root.scene.content.car || {}).classId] || "amber"
        qualityBadges: titleScreen.qualityBadges
        // Under the Settings screen only the scene shows (hidden by opacity: the focus to go back to stays)
        opacity: settingsScreen.visible ? 0 : 1
        onSettingsAsked: settingsScreen.open("driving")
    }

    Conditions.ConditionsScreen {
        id: conditionsScreen

        objectName: "conditionsScreen"
        scene: root.scene
    }

    TelemetryScreen {
        id: telemetryScreen

        objectName: "telemetryScreen"
        scene: root.scene
        circuit: (root.content.circuit || {}).name || ""
    }

    Career.CareerScreen {
        id: careerScreen

        objectName: "careerScreen"
        careers: root.scene.careers
        onWentBack: titleScreen.forceActiveFocus()
    }
    // A round to settle, or one just raced; the program may have started with it
    Connections {
        target: root.scene.careers

        function onScreenAsked() {
            Qt.callLater(() => careerScreen.open());
        }
        function onOutAsked() {
            careerScreen.close();
        }
        function onDriven() {
            careerScreen.close();
        }
    }
    Component.onCompleted: if (root.scene.careers.waiting)
        Qt.callLater(() => careerScreen.open())

    Race.RaceSettingsScreen {
        id: raceSettingsScreen

        objectName: "raceSettingsScreen"
        scene: root.scene
        lapMetres: (root.content.circuit || {}).lengthM || 0
        onRestartAsked: restartCard.open()
    }

    Online.MultiplayerScreen {
        id: multiplayerScreen

        objectName: "multiplayerScreen"
        scene: root.scene
        onProfileAsked: settingsScreen.open("profile")
    }

    // Over the title screen, the pause menu or the Garage
    Settings.SettingsScreen {
        id: settingsScreen

        objectName: "settingsScreen"
        scene: root.scene
        force: root.force
        onSeatPanelAsked: {
            close();
            if (garageScreen.visible)
                garageScreen.close();
            root.scene.openSeatPanel();
        }
        onLayoutEditorAsked: {
            close();
            hudEditor.open();
        }
    }
    // In the screen's place, which comes back after it
    HudEditor {
        id: hudEditor

        objectName: "hudEditor"
        anchors.fill: parent
        editor: root.scene.hudEditor
        onClosed: settingsScreen.open("hud", "layout")
    }
    // Leaving for the title screen loses the drive: asked first, the safe choice under the cursor
    Ui.ConfirmDialog {
        id: quitCard

        objectName: "quitCard"
        readonly property var round: root.scene.careerRound

        title: round.driven ? "Back to your career?" : "Quit to the main menu?"
        // A round without its result has to be settled there
        text: round.left === undefined ? "Ends the current session."
            : root.scene.race.phase === "finished" ? "The race counts as it stands."
            : "The round isn't finished: it takes a mulligan to race it again, or it counts as a retirement."
        confirmLabel: round.driven ? "Back to career" : "Quit to menu"
        cancelLabel: "Keep driving"
        icon: "leave"
        onConfirmed: root.scene.toTitle()
    }
    // So does the race again
    Ui.ConfirmDialog {
        id: restartCard

        objectName: "restartCard"
        title: "Restart the race?"
        text: root.scene.raceChanges ? "The race starts again from the grid with your changes, and the laps so far are lost."
                                     : "The race starts again from the grid, and the laps so far are lost."
                                       + (root.scene.careerRound.left !== undefined ? " Uses a mulligan: " + root.scene.careerRound.left + " left." : "")
        confirmLabel: root.scene.raceChanges ? "Apply & restart race" : "Restart race"
        cancelLabel: "Keep driving"
        icon: "restart"
        onConfirmed: {
            if (raceSettingsScreen.visible)
                raceSettingsScreen.close();
            root.scene.restartRace();
        }
    }
    // Why the player is out of a room, until they have read it
    Ui.ConfirmDialog {
        id: leftCard

        objectName: "roomLeftCard"
        tone: "info"
        icon: "warning"
        title: root.scene.room.left.title ?? ""
        text: (root.scene.room.left.body ?? "") + "\n\n" + (root.scene.room.left.todo ?? "")
        confirmLabel: "OK"
        cancelLabel: ""
        onConfirmed: root.scene.room.dismissLeft()
        onCancelled: root.scene.room.dismissLeft()
    }
    Connections {
        target: root.scene.room
        function onLeftChanged() {
            // Read before it was up: nothing to tell any more
            Qt.callLater(() => {
                if (root.scene.room.left.title !== undefined)
                    leftCard.open();
            });
        }
    }
    // The race's result works its buttons, and leaves the other keys to the drive
    Binding {
        target: root.scene
        property: "resultsOpen"
        value: raceBoard.resultsShown
    }
    // Their keys and pad are their own
    Binding {
        target: root.scene
        property: "settingsOpen"
        value: root.pageOpen || hudEditor.visible || quitCard.visible || restartCard.visible || leftCard.visible
    }
    Connections {
        target: root.scene

        // From the pause menu, chosen by the game's pad reading: opened after this frame, or the menus' pad reading
        // would hand the screen the same press of A
        function onSettingsAsked() {
            Qt.callLater(() => settingsScreen.open(root.scene.live ? "quick" : "driving"));
        }
        function onGarageAsked() {
            Qt.callLater(() => garageScreen.open());
        }
        function onConditionsAsked() {
            Qt.callLater(() => conditionsScreen.open());
        }
        function onTelemetryAsked() {
            Qt.callLater(() => telemetryScreen.openLaps());
        }
        function onRaceSettingsAsked() {
            Qt.callLater(() => raceSettingsScreen.open());
        }
        function onMultiplayerAsked() {
            Qt.callLater(() => multiplayerScreen.open());
        }
        function onRestartAsked() {
            Qt.callLater(() => restartCard.open());
        }
        function onTitleAsked() {
            Qt.callLater(() => quitCard.open());
        }
    }

    Ui.ToastRegion {
        id: toasts

        anchors.fill: parent
    }
    // A new piece of music, over the menus and the pages: driving, the HUD says it. The career has its own quiet
    Item {
        id: musicToast

        objectName: "musicToast"
        readonly property QtObject music: root.scene.music

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 76
        width: plate.implicitWidth
        height: plate.implicitHeight
        visible: music.announced && !careerScreen.visible && (!root.scene.live || root.scene.replaying || root.pageOpen)

        Ui.Toast {
            id: plate

            anchors.fill: parent
            icon: "music"
            text: musicToast.music.composer === "" ? musicToast.music.title : `${musicToast.music.title} · ${musicToast.music.composer}`
        }
    }
    // The car browser was left on another car
    Connections {
        target: root.scene

        function onCarChangedTo(title) {
            toasts.show("Car changed to " + title, "good");
        }
        function onDone(what) {
            toasts.show(what, "good");
        }
    }
    // What went wrong shows in the test panel; without it, as a toast
    Connections {
        target: root.scene

        function onProblemChanged() {
            if (!root.dev && root.scene.problem !== "")
                toasts.show(root.scene.problem, "warn");
        }
    }
}
