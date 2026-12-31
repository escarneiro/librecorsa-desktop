pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// What the season's rounds brought, and its score so far
Item {
    id: page

    required property QtObject careers
    readonly property var scoring: careers.career.scoring || ({})

    signal roundAsked(int round)

    height: Math.max(first.height, second.height)

    Card {
        id: first

        width: (page.width - 12) * 1.6 / 2.6
        title: "Round scores"
        spacing: 6

        UiText {
            visible: rounds.count === 0
            color: Theme.slate
            text: "No round raced yet."
        }
        Item {
            visible: rounds.count > 0
            width: parent.width
            height: 22

            UiText {
                x: 13
                role: "lbl"
                text: "Rnd"
            }
            UiText {
                x: 56
                role: "lbl"
                text: "Circuit"
            }
            UiText {
                x: parent.width - 170 - width
                role: "lbl"
                text: "Grid / Fin"
            }
            UiText {
                x: parent.width - 95 - width
                role: "lbl"
                text: "Clean"
            }
            UiText {
                x: parent.width - 13 - width
                role: "lbl"
                text: "Score"
            }
        }
        Repeater {
            id: rounds

            model: page.scoring.rounds || []

            RowButton {
                id: row

                required property var modelData

                width: first.width - 36
                height: 52
                Nav.entry: true
                onClicked: page.roundAsked(modelData.round)

                UiText {
                    x: 13
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 12
                    weight: 700
                    color: Theme.slate
                    text: row.modelData.tag
                }
                Column {
                    x: 56
                    width: parent.width - 170 - 110 - x
                    anchors.verticalCenter: parent.verticalCenter

                    UiText {
                        width: parent.width
                        role: "rowLabel"
                        size: 14
                        elide: Text.ElideRight
                        text: row.modelData.name
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        size: 11
                        elide: Text.ElideRight
                        text: row.modelData.how
                    }
                }
                UiText {
                    x: parent.width - 170 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 13
                    color: Theme.fog
                    text: `${row.modelData.grid} › ${row.modelData.finish}`
                }
                UiText {
                    x: parent.width - 95 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 13
                    color: Theme.fog
                    text: row.modelData.clean
                }
                UiText {
                    x: parent.width - 13 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 14
                    color: Theme.chalk
                    text: row.modelData.score
                }
            }
        }
    }
    Card {
        id: second

        x: first.width + 12
        width: page.width - x
        title: "Season score so far"

        ScoreLines {
            width: parent.width
            lines: page.scoring.lines || []
            multiplier: page.scoring.multiplier || ""
            score: page.scoring.score || ""
        }
    }
}
