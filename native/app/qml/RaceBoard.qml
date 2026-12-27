pragma ComponentBehavior: Bound

import QtQuick
import "ui"
import "race"

// A race's start at the top centre, and its classification once the player has finished or is out. The order and the
// messages are the HUD's.
Item {
    id: board

    /// RaceModel
    required property QtObject race
    /// Of the window's top, by the mirror (px)
    property real topTaken: 0
    /// How much the HUD is enlarged
    property real fit: 1
    /// ControlBindings
    required property QtObject bindings
    property bool autopilot: false
    /// Down to where the start's lights and banners reach (px), 0 without any
    readonly property real reach: start.implicitHeight > 0 ? start.y + start.implicitHeight * fit : 0

    property string circuit
    readonly property bool resultsShown: visible && finished && flagSeen

    signal restartAsked
    signal menuAsked
    signal pauseAsked

    // In the place of the HUD's own notices, which go below it
    StartLights {
        id: start

        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(20, board.topTaken + 10)
        transformOrigin: Item.Top
        scale: board.fit
        race: board.race
    }
    LaunchCue {
        objectName: "launchCue"
        anchors.right: parent.right
        anchors.rightMargin: 16 * board.fit
        anchors.verticalCenter: parent.verticalCenter
        transformOrigin: Item.Right
        scale: board.fit
        race: board.race
        bindings: board.bindings
    }
    // An assisted start: nothing to do but this
    Rectangle {
        objectName: "holdThrottle"
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height * 0.72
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

    // The classification, once the chequered flag has had its moment
    RaceResults {
        objectName: "raceResults"
        anchors.fill: parent
        race: board.race
        circuit: board.circuit
        visible: board.resultsShown
        onRestartAsked: board.restartAsked()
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
