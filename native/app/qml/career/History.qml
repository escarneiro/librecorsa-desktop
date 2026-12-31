pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A career's finished seasons, the newest first
Column {
    id: page

    required property QtObject careers
    readonly property var history: careers.career.history || ({})

    signal seasonAsked(int season)

    spacing: 16

    Figures {
        width: parent.width
        figures: page.history.figures || []
    }
    Card {
        id: ledger

        width: parent.width
        title: "Career score ledger"
        spacing: 8

        UiText {
            visible: seasons.count === 0
            color: Theme.slate
            text: "No completed seasons yet."
        }
        Repeater {
            id: seasons

            model: page.history.seasons || []

            RowButton {
                id: row

                required property var modelData
                required property int index

                objectName: `careerSeason${index}`
                width: ledger.width - 36
                height: 64 + (beside.visible ? beside.height + 12 : 0)
                ground: "transparent"
                Nav.entry: index === 0
                onClicked: page.seasonAsked(modelData.season)

                Medal {
                    visible: place <= 3
                    x: 17
                    y: 22
                    width: 24
                    place: row.modelData.place
                }
                PlaceBadge {
                    visible: place > 3
                    x: 13
                    y: 24
                    place: row.modelData.place
                }
                CareerCar {
                    x: 56
                    y: 11
                    width: 76
                    height: 44
                    pad: 4
                    car: row.modelData.car
                }
                Column {
                    x: 146
                    y: 12

                    Row {
                        spacing: 8

                        UiText {
                            role: "rowLabel"
                            text: row.modelData.title
                        }
                        Badge {
                            size: "sm"
                            text: row.modelData.badge.text
                            tone: row.modelData.badge.tone
                            icon: row.modelData.badge.icon
                        }
                    }
                    UiText {
                        role: "hint"
                        text: row.modelData.line
                    }
                }
                Column {
                    anchors.right: arrow.left
                    anchors.rightMargin: 12
                    y: 11

                    UiText {
                        anchors.right: parent.right
                        role: "data"
                        color: Theme.chalk
                        text: row.modelData.score
                    }
                    UiText {
                        anchors.right: parent.right
                        role: "hint"
                        text: row.modelData.running
                    }
                }
                Icon {
                    id: arrow

                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 25
                    name: "next"
                    size: 16
                    colour: Theme.slate
                }
                Row {
                    id: beside

                    visible: row.modelData.alongside.length > 0
                    x: 15
                    y: 62
                    spacing: 6

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "hint"
                        text: "Promoted alongside:"
                    }
                    Repeater {
                        model: row.modelData.alongside

                        DriverChip {
                            required property var modelData

                            driver: modelData
                        }
                    }
                }
            }
        }
    }
}
