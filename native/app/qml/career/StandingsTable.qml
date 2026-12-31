pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import "../ui"

// A championship's table (the web's StandingsTable) with the line under the last place that is promoted.
// `table` is career_pages.hpp's; the round's own columns show where it has them, `whole` the podiums and codes.
Column {
    id: board

    property var table: ({})
    property bool whole: false

    readonly property bool moves: table.moves === true
    readonly property bool rounds: table.rounds === true
    readonly property bool wins: !rounds
    readonly property real ptsX: width - 10
    readonly property real podiumsX: ptsX - 62
    readonly property real winsX: whole ? podiumsX - 66 : ptsX - 62
    readonly property real driverX: moves ? 110 : 58

    component Figure: UiText {
        role: "data"
        size: 13
        anchors.verticalCenter: parent.verticalCenter
    }

    spacing: 4

    Item {
        width: board.width
        height: 22

        UiText {
            x: 10
            role: "lbl"
            text: "Pos"
        }
        UiText {
            visible: board.moves
            x: 64
            role: "lbl"
            text: "Move"
        }
        UiText {
            x: board.driverX
            role: "lbl"
            text: "Driver"
        }
        UiText {
            visible: board.rounds || board.wins
            x: board.winsX - width
            role: "lbl"
            text: board.rounds ? "Rnd" : "Wins"
        }
        UiText {
            visible: board.whole
            x: board.podiumsX - width
            role: "lbl"
            text: "Podiums"
        }
        UiText {
            x: board.ptsX - width
            role: "lbl"
            text: "Pts"
        }
    }

    Repeater {
        model: board.table.rows || []

        Column {
            id: entry

            required property var modelData
            required property int index
            readonly property bool me: modelData.me
            readonly property color ink: me ? Theme.void_ : Theme.chalk

            width: board.width
            spacing: 4

            Rectangle {
                width: parent.width
                height: 36
                radius: Theme.rowRadius
                color: entry.me ? Theme.volt : entry.index % 2 === 0 ? Theme.alpha(Theme.well, 0.8) : "transparent"

                Badge {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    tone: !entry.me && entry.modelData.place === 1 && !entry.modelData.unranked ? "best" : "neutral"
                    text: entry.modelData.unranked ? "–" : `P${entry.modelData.place}`

                    // On the player's own row the badge turns round
                    Rectangle {
                        visible: entry.me
                        anchors.fill: parent
                        radius: Theme.nubRadius
                        color: Theme.void_

                        UiText {
                            anchors.centerIn: parent
                            role: "chipText"
                            lineHeightFactor: 1
                            color: Theme.volt
                            text: entry.modelData.unranked ? "–" : `P${entry.modelData.place}`
                        }
                    }
                }
                Figure {
                    visible: board.moves
                    x: 64 + (34 - width) / 2
                    size: 12
                    color: entry.me ? Theme.void_ : entry.modelData.move > 0 ? Theme.gain : entry.modelData.move < 0 ? Theme.loss : Theme.slate
                    text: entry.modelData.move > 0 ? `▲ +${entry.modelData.move}` : entry.modelData.move < 0 ? `▼ ${entry.modelData.move}` : "0"
                }
                Row {
                    x: board.driverX
                    anchors.verticalCenter: parent.verticalCenter
                    width: board.winsX - 40 - x
                    spacing: 6

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 4
                        height: 16
                        radius: 2
                        color: entry.me ? Theme.void_ : entry.modelData.colour || Theme.slate
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: board.whole
                        role: "mono"
                        size: 13
                        color: entry.me ? Theme.void_ : Theme.slate
                        text: entry.modelData.code
                    }
                    UiText {
                        id: name

                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - 10 - (board.whole ? 36 : 0) - (number.visible ? number.width + 6 : 0))
                        role: "rowLabel"
                        size: 14
                        elide: Text.ElideRight
                        color: entry.ink
                        text: entry.modelData.name
                    }
                    UiText {
                        id: number

                        anchors.verticalCenter: parent.verticalCenter
                        visible: !!entry.modelData.number
                        role: "mono"
                        size: 11
                        color: Theme.slate
                        text: `#${entry.modelData.number}`
                    }
                }
                Figure {
                    visible: board.rounds || board.wins
                    x: board.winsX - width
                    color: entry.me ? Theme.void_ : board.rounds ? Theme.gain : Theme.fog
                    text: board.rounds ? `+${entry.modelData.round || 0}` : entry.modelData.wins
                }
                Figure {
                    visible: board.whole
                    x: board.podiumsX - width
                    color: entry.me ? Theme.void_ : Theme.fog
                    text: entry.modelData.podiums
                }
                Figure {
                    x: board.ptsX - width
                    size: 15
                    color: entry.ink
                    text: entry.modelData.points
                }
            }

            // The promotion cut
            Item {
                id: cut

                visible: board.table.cut === entry.modelData.place
                width: parent.width
                height: 24

                component Dashes: Shape {
                    id: dashes

                    anchors.verticalCenter: parent.verticalCenter
                    height: 1

                    ShapePath {
                        strokeColor: Theme.slate
                        strokeWidth: 1
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [3, 3]
                        startX: 0
                        startY: 0.5

                        PathLine {
                            x: dashes.width
                            y: 0.5
                        }
                    }
                }

                Dashes {
                    x: 4
                    width: words.x - 14
                }
                Row {
                    id: words

                    anchors.centerIn: parent
                    spacing: 5

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "shiftUp"
                        size: 12
                        colour: Theme.gain
                    }
                    UiText {
                        role: "chipText"
                        color: Theme.gain
                        text: board.table.cutText || ""
                    }
                }
                Dashes {
                    x: words.x + words.width + 10
                    width: cut.width - x - 4
                }
            }
        }
    }
}
