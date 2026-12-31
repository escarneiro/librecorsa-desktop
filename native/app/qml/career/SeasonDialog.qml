pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A finished season: as it ends, or from the history
ModalSheet {
    id: dialog

    required property QtObject careers
    /// CareerPages::pastSeason
    property var season: ({})

    wide: true
    title: season.title || ""
    subtitle: [
        Badge {
            text: dialog.season.badge ? dialog.season.badge.text : ""
            tone: dialog.season.badge ? dialog.season.badge.tone : "neutral"
            icon: dialog.season.badge ? dialog.season.badge.icon : ""
        },
        Badge {
            visible: text !== ""
            text: dialog.season.number || ""
        },
        UiText {
            height: 24
            verticalAlignment: Text.AlignVCenter
            role: "hint"
            text: dialog.season.car ? dialog.season.car.title : ""
        }
    ]

    Well {
        width: parent.width
        height: Math.max(100, told.height) + 32

        CareerCar {
            id: car

            x: 17
            anchors.verticalCenter: parent.verticalCenter
            width: 160
            height: 90
            pad: 8
            car: dialog.season.car
        }
        Column {
            id: told

            x: car.x + car.width + 16
            anchors.verticalCenter: parent.verticalCenter
            width: total.x - x - 16
            spacing: 8

            Row {
                width: parent.width
                spacing: 12

                Medal {
                    id: medal

                    visible: place > 0
                    place: dialog.season.medal || 0
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - (medal.visible ? 44 : 0)
                    color: Theme.chalk
                    wrapMode: Text.Wrap
                    text: dialog.season.hero || ""
                }
            }
            Flow {
                width: parent.width
                visible: (dialog.season.alongside || []).length > 0
                spacing: 6

                UiText {
                    height: 24
                    verticalAlignment: Text.AlignVCenter
                    role: "hint"
                    text: "Promoted alongside you"
                }
                Repeater {
                    model: dialog.season.alongside || []

                    DriverChip {
                        required property var modelData

                        driver: modelData
                    }
                }
            }
        }
        Column {
            id: total

            anchors.right: parent.right
            anchors.rightMargin: 17
            anchors.verticalCenter: parent.verticalCenter

            UiText {
                anchors.right: parent.right
                role: "hint"
                text: "Season score"
            }
            UiText {
                anchors.right: parent.right
                role: "data"
                size: 26
                lineHeightFactor: 1.2
                color: Theme.chalk
                text: dialog.season.score || ""
            }
        }
    }
    Figures {
        width: parent.width
        figures: dialog.season.figures || []
    }
    Card {
        id: races

        visible: rounds.count > 0
        width: parent.width
        title: "Season races"

        Item {
            width: parent.width
            height: 22

            UiText {
                x: 10
                role: "lbl"
                text: "Rnd"
            }
            UiText {
                x: 74
                role: "lbl"
                text: "Circuit"
            }
            UiText {
                x: parent.width - 145 - width
                role: "lbl"
                text: "Grid / Fin"
            }
            UiText {
                x: parent.width - 86 - width
                role: "lbl"
                text: "Pts"
            }
            UiText {
                x: parent.width - 10 - width
                role: "lbl"
                text: "Score"
            }
        }
        Repeater {
            id: rounds

            model: dialog.season.rounds || []

            Rectangle {
                id: round

                required property var modelData
                required property int index

                width: races.width - 36
                height: 32
                radius: Theme.rowRadius
                color: index % 2 === 0 ? Theme.alpha(Theme.well, 0.8) : "transparent"

                UiText {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 12
                    weight: 700
                    color: Theme.slate
                    text: round.modelData.tag
                }
                UiText {
                    x: 74
                    anchors.verticalCenter: parent.verticalCenter
                    role: "rowLabel"
                    size: 13
                    text: round.modelData.name
                }
                UiText {
                    x: parent.width - 145 - 50 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 12
                    color: Theme.slate
                    text: round.modelData.raced ? `P${round.modelData.grid} ›` : ""
                }
                PlaceBadge {
                    x: parent.width - 145 - 44
                    anchors.verticalCenter: parent.verticalCenter
                    place: round.modelData.place || 0
                    out: round.modelData.out === true
                }
                UiText {
                    x: parent.width - 86 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 13
                    color: Theme.fog
                    text: round.modelData.points || "–"
                }
                UiText {
                    x: parent.width - 10 - width
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 13
                    color: Theme.chalk
                    text: round.modelData.score || "–"
                }
            }
        }
    }
    Row {
        id: halves

        width: parent.width
        spacing: 16

        Card {
            visible: !!dialog.season.table
            width: (halves.width - 16) / 2
            title: "Final standings"

            StandingsTable {
                width: parent.width
                table: dialog.season.table || ({})
            }
        }
        Column {
            width: (halves.width - 16) / 2
            spacing: 16

            Card {
                id: aims

                width: parent.width
                title: "Bonus objectives"
                spacing: 8

                Repeater {
                    model: dialog.season.aims || []

                    Rectangle {
                        id: aim

                        required property var modelData

                        width: aims.width - 36
                        height: Math.max(66, aimWords.height + 22)
                        radius: Theme.tileRadius
                        color: modelData.done ? Theme.white(0.04) : "transparent"
                        border.width: 1
                        border.color: modelData.done ? Theme.alpha(Theme.chalk, 0.25) : Theme.line

                        Medal {
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            width: 44
                            place: 1
                            icon: aim.modelData.icon
                            locked: !aim.modelData.done
                        }
                        Column {
                            id: aimWords

                            x: 68
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 12
                            spacing: 2

                            UiText {
                                width: parent.width
                                role: "rowLabel"
                                size: 14
                                wrapMode: Text.Wrap
                                color: aim.modelData.done ? Theme.chalk : Theme.fog
                                text: aim.modelData.title
                            }
                            UiText {
                                role: "hint"
                                color: aim.modelData.done ? Theme.fog : Theme.loss
                                text: aim.modelData.done ? "Done" : "Missed"
                            }
                        }
                    }
                }
                Column {
                    visible: !dialog.season.aims
                    width: parent.width
                    spacing: 8

                    UiText {
                        role: "rowLabel"
                        text: dialog.season.met || ""
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        wrapMode: Text.Wrap
                        text: "Round-by-round results aren't available for this earlier season."
                    }
                }
            }
            Card {
                visible: !!dialog.season.lines
                width: parent.width
                title: "Season score"

                ScoreLines {
                    width: parent.width
                    lines: dialog.season.lines || []
                    multiplier: dialog.season.multiplier || ""
                    score: dialog.season.score || ""
                }
            }
        }
    }

    footer: Item {
        width: parent ? parent.width : 0
        height: 44

        Row {
            visible: links.there
            spacing: 12

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "hint"
                text: "Keep racing"
            }
            KeepRacing {
                id: links

                careers: dialog.careers
                last: dialog.season.last
            }
        }
        Button {
            objectName: "careerSeasonContinue"
            anchors.right: parent.right
            variant: "primary"
            text: dialog.season.now ? "Continue" : "Close"
            Nav.entry: true
            onClicked: dialog.dismiss()
        }
    }
}
