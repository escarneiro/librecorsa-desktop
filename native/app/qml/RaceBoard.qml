pragma ComponentBehavior: Bound

import QtQuick

// The race's lights over the road, and its result once the player has finished or is out, in the HUD's hard style. For
// later (8.12): the order and the gaps, messages, and the whole classification.
Item {
    id: board

    /// RaceModel
    required property QtObject race
    /// Of the window's top, by the mirror (px)
    property real topTaken: 0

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

    // Five lights, dark until lit
    Rectangle {
        objectName: "startLights"
        visible: board.race.phase === "lights"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(parent.height * 0.12, board.topTaken + 16)
        width: lamps.width + 32
        height: lamps.height + 32
        color: board.plate

        Row {
            id: lamps

            x: 16
            y: 16
            spacing: 12

            Repeater {
                model: 5

                Rectangle {
                    required property int index
                    readonly property bool lit: index < board.race.lights

                    width: 44
                    height: 44
                    radius: 22
                    color: lit ? "#ff1e1e" : "#1b1f2b"
                    border.width: 2
                    border.color: lit ? "#ff7a7a" : "#262b3d"
                }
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
