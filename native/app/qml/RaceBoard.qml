pragma ComponentBehavior: Bound

import QtQuick
import "ui"

// A race's start at the top centre, and its result once the player has finished or is out, in the HUD's hard style. For
// later (8.12): the order and the gaps, messages, and the whole classification.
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

    readonly property color plate: "#e608090d"
    readonly property color slate: "#8e96aa"
    readonly property color chalk: "#f5f7fa"
    readonly property color volt: "#ccff00"

    FontLoader {
        id: mono
        source: "qrc:/fonts/geist-mono.woff2"
    }
    FontLoader {
        id: display
        source: "qrc:/fonts/chakra-petch-700-italic.woff2"
    }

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

    // The result, as far as it is known
    Rectangle {
        objectName: "raceResults"
        visible: board.race.phase === "finished" && board.race.results.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.verticalCenter: parent.verticalCenter
        width: 400
        height: rows.height + 40
        color: board.plate

        Column {
            id: rows

            x: 20
            y: 20
            width: parent.width - 40
            spacing: 4

            Text {
                text: "RESULT"
                font.family: display.name
                font.pixelSize: 26
                font.bold: true
                font.italic: true
                color: board.chalk
                bottomPadding: 6
            }
            Repeater {
                model: board.race.results

                Rectangle {
                    id: row

                    required property var modelData

                    component Word: Text {
                        anchors.verticalCenter: parent.verticalCenter
                        font.family: mono.name
                        font.pixelSize: 14
                        font.bold: true
                        color: row.modelData.player ? board.volt : row.modelData.out ? board.slate : board.chalk
                    }

                    width: rows.width
                    height: 26
                    color: modelData.player ? "#26ccff00" : "transparent"

                    Word {
                        width: 28
                        horizontalAlignment: Text.AlignRight
                        text: row.modelData.place
                    }
                    Rectangle {
                        x: 38
                        width: 4
                        height: 14
                        anchors.verticalCenter: parent.verticalCenter
                        color: row.modelData.colour
                    }
                    Word {
                        x: 52
                        text: row.modelData.code
                    }
                    Word {
                        x: 110
                        width: 110
                        horizontalAlignment: Text.AlignRight
                        font.bold: false
                        color: board.slate
                        text: row.modelData.best
                    }
                    Word {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        text: row.modelData.time
                    }
                }
            }
            Text {
                topPadding: 8
                text: board.race.closed ? "ESC: RESTART OR MAIN MENU" : "CARS ARE STILL RUNNING"
                font.family: mono.name
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1.6
                color: board.slate
            }
        }
    }
}
