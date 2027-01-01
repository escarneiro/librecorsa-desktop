pragma ComponentBehavior: Bound

import QtQuick
import "hud"
import "ui"
import "race"

// A race's start at the top centre, and its classification once the player has finished or is out. The order and the
// messages are the HUD's.
Item {
    id: board

    /// RaceModel
    required property QtObject race
    /// RaceShow
    required property QtObject show
    /// Of the window's top, by the mirror (px)
    property real topTaken: 0
    /// What the HUD has at the bottom centre
    property real bottomTaken: 0
    /// How much the HUD is enlarged
    property real fit: 1
    /// Where the player has put the HUD's groups (HudEditorModel)
    required property QtObject editor
    /// ControlBindings
    required property QtObject bindings
    property bool autopilot: false
    /// HudGames, where the HUD's layout has the start as a ring
    property QtObject ring: null
    /// Down to where the start's lights and banners reach (px), 0 without any
    readonly property real reach: start.implicitHeight > 0 ? start.y + start.implicitHeight * fit : 0

    property string circuit
    /// SceneControls::recentRaces
    property var history: []
    readonly property bool resultsShown: visible && finished && flagSeen && show.podium === ""
    /// Nothing of the drive over the podium
    readonly property bool podiumShown: visible && (show.podium === "cars" || show.podium === "board")

    /// SceneControls::careerRound
    property var career: ({})
    property bool canRestart: true
    signal restartAsked
    /// The race can be watched again
    property bool replays: false
    signal replayAsked
    signal menuAsked
    signal pauseAsked

    // In the place of the HUD's own notices, which go below it
    StartLights {
        id: start

        // Not the flag of a close finish over the podium
        opacity: board.podiumShown ? 0 : 1
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(20, board.topTaken + 10)
        transformOrigin: Item.Top
        scale: board.fit
        race: board.race
        ring: board.ring
    }
    LaunchCue {
        id: launchCue

        objectName: "launchCue"
        anchors.right: parent.right
        anchors.rightMargin: 16 * board.fit
        anchors.verticalCenter: parent.verticalCenter
        transformOrigin: Item.Right
        scale: board.fit
        transform: PartMove { editor: board.editor; target: launchCue; part: "center-right" }
        race: board.race
        bindings: board.bindings
    }
    // An assisted start: nothing to do but this
    Rectangle {
        objectName: "holdThrottle"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.min(parent.height * 0.72, parent.height - board.bottomTaken - height - 8)
        transformOrigin: Item.Center
        scale: board.fit
        visible: board.race.phase === "lights" && board.race.launch.clutch === undefined && board.race.jumpPenalty === 0 && !board.autopilot
        width: hold.width + 28
        height: 40
        radius: Theme.rowRadius
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: Theme.alpha(Theme.chalk, 0.1)

        Row {
            id: hold

            x: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "play"
                size: 16
                colour: Theme.volt
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "title"
                size: 14
                text: "Hold throttle for lights out"
            }
        }
    }

    // Made anew for each, so that their entrances play
    Loader {
        objectName: "podiumNames"
        anchors.fill: parent
        active: board.visible && board.show.podium === "cars"
        sourceComponent: PodiumNames {
            places: board.show.places
            circuit: board.circuit
            onSkipAsked: board.show.skip()
        }
    }
    Loader {
        objectName: "podiumBoard"
        anchors.fill: parent
        active: board.visible && board.show.podium === "board"
        sourceComponent: PodiumBoard {
            board: board.show.board
            share: board.show.boardShare
            circuit: board.circuit
            onSkipAsked: board.show.skip()
        }
    }

    // The classification, once the chequered flag has had its moment
    RaceResults {
        objectName: "raceResults"
        anchors.fill: parent
        race: board.race
        circuit: board.circuit
        history: board.history
        career: board.career
        canRestart: board.canRestart
        visible: board.resultsShown
        onRestartAsked: board.restartAsked()
        onReplayAsked: board.replayAsked()
        replays: board.replays
        onMenuAsked: board.menuAsked()
        onPauseAsked: board.pauseAsked()
    }
    readonly property bool finished: race.phase === "finished" && (race.results.rows ?? []).length > 0
    property bool flagSeen: false
    onFinishedChanged: {
        flagSeen = false;
        flagTime.running = finished;
    }
    Timer {
        id: flagTime

        interval: 2200
        onTriggered: board.flagSeen = true
    }
}
