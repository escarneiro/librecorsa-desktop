pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Careers that ended, each with its seasons
Column {
    id: list

    required property QtObject careers

    signal openAsked(string id)
    signal seasonAsked(string career, int season)
    signal deleteAsked(var career)

    spacing: 16

    UiText {
        visible: past.count === 0
        color: Theme.slate
        text: "No finished career yet. Complete a ladder or use up a series' attempts and it shows here."
    }
    Repeater {
        id: past

        model: list.careers.hub.past || []

        Card {
            id: card

            required property var modelData
            required property int index

            width: list.width
            spacing: 6

            Item {
                width: parent.width
                height: 48

                Column {
                    spacing: 4

                    Row {
                        spacing: 10

                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "h3"
                            text: card.modelData.title
                        }
                        Badge {
                            size: "sm"
                            text: card.modelData.badge.text
                            tone: card.modelData.badge.tone
                            icon: card.modelData.badge.icon
                        }
                    }
                    UiText {
                        role: "hint"
                        text: card.modelData.line
                    }
                }
                Column {
                    anchors.right: parent.right

                    UiText {
                        anchors.right: parent.right
                        role: "hint"
                        text: "Career score"
                    }
                    UiText {
                        anchors.right: parent.right
                        role: "data"
                        size: 18
                        lineHeightFactor: 1.4
                        color: Theme.chalk
                        text: card.modelData.score
                    }
                }
            }
            Repeater {
                model: card.modelData.seasons

                RowButton {
                    id: row

                    required property var modelData
                    required property int index

                    width: card.width - 36
                    height: 44
                    ground: "transparent"
                    Nav.entry: card.index === 0 && index === 0
                    onClicked: list.seasonAsked(card.modelData.id, index)

                    UiText {
                        x: 13
                        anchors.verticalCenter: parent.verticalCenter
                        role: "mono"
                        size: 12
                        weight: 700
                        color: Theme.slate
                        text: row.modelData.tag
                    }
                    Medal {
                        visible: place <= 3
                        x: 56
                        anchors.verticalCenter: parent.verticalCenter
                        width: 24
                        place: row.modelData.place
                    }
                    PlaceBadge {
                        visible: place > 3
                        x: 53
                        anchors.verticalCenter: parent.verticalCenter
                        place: row.modelData.place
                    }
                    Row {
                        x: 98
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10

                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "rowLabel"
                            size: 14
                            text: row.modelData.title
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "hint"
                            text: row.modelData.outcome
                        }
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 13
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10

                        UiText {
                            role: "data"
                            size: 13
                            color: Theme.chalk
                            text: row.modelData.score
                        }
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "next"
                            size: 14
                            colour: Theme.slate
                        }
                    }
                }
            }
            KeepRacingStrip {
                width: parent.width
                careers: list.careers
                last: card.modelData.last
            }
            Row {
                topPadding: 6
                spacing: 12

                Button {
                    icon: "next"
                    text: "Open career"
                    onClicked: list.openAsked(card.modelData.id)
                }
                Button {
                    variant: "ghost"
                    icon: "delete"
                    text: "Delete career"
                    onClicked: list.deleteAsked(card.modelData)
                }
            }
        }
    }
}
