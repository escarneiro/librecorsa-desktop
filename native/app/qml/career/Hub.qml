pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// All careers under way, and a new one by its discipline
Column {
    id: hub

    required property QtObject careers

    signal openAsked(string id)
    signal startAsked(var discipline)
    signal deleteAsked(var career)

    spacing: 20

    Column {
        width: parent.width
        spacing: 12

        UiText {
            role: "h3"
            text: "Active careers"
        }
        UiText {
            visible: active.count === 0
            color: Theme.slate
            text: "No career under way. Pick a discipline below to start one."
        }
        Grid {
            id: grid

            width: parent.width
            columns: 3
            spacing: 14

            Repeater {
                id: active

                model: hub.careers.hub.active || []

                Card {
                    id: card

                    required property var modelData
                    required property int index

                    width: (grid.width - 28) / 3
                    padding: 15

                    Item {
                        width: parent.width
                        height: 162

                        CareerCar {
                            id: car

                            width: 112
                            height: 63
                            pad: 8
                            car: card.modelData.car
                        }
                        Column {
                            x: car.width + 12
                            width: parent.width - x
                            spacing: 4

                            UiText {
                                width: parent.width
                                role: "rowLabel"
                                elide: Text.ElideRight
                                text: card.modelData.title
                            }
                            Flow {
                                width: parent.width
                                spacing: 8

                                UiText {
                                    height: 20
                                    verticalAlignment: Text.AlignVCenter
                                    role: "hint"
                                    text: card.modelData.line
                                }
                                Badge {
                                    size: "sm"
                                    text: card.modelData.discipline
                                }
                            }
                        }
                        Column {
                            visible: card.modelData.share >= 0
                            y: 72
                            width: parent.width
                            spacing: 6

                            UiText {
                                role: "rowLabel"
                                size: 14
                                text: card.modelData.progress
                            }
                            Bar {
                                width: parent.width
                                share: card.modelData.share
                            }
                        }
                        Column {
                            anchors.bottom: parent.bottom

                            UiText {
                                role: "hint"
                                text: "Career score"
                            }
                            UiText {
                                role: "data"
                                size: 18
                                color: Theme.chalk
                                text: card.modelData.score
                            }
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            spacing: 12

                            IconButton {
                                objectName: `careerDelete${card.index}`
                                anchors.verticalCenter: parent.verticalCenter
                                icon: "delete"
                                label: `Delete the ${card.modelData.title} career`
                                onClicked: hub.deleteAsked(card.modelData)
                            }
                            Button {
                                objectName: `careerContinue${card.index}`
                                variant: card.index === 0 ? "primary" : "secondary"
                                icon: "next"
                                text: "Continue"
                                Nav.entry: card.index === 0
                                onClicked: hub.openAsked(card.modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }
    Column {
        width: parent.width
        spacing: 12

        UiText {
            role: "h3"
            text: "Start a career"
        }
        Row {
            id: disciplines

            width: parent.width
            spacing: 14

            Repeater {
                model: hub.careers.hub.disciplines || []

                RowButton {
                    id: tile

                    required property var modelData
                    required property int index

                    objectName: `careerDiscipline${index}`
                    width: (disciplines.width - 42) / 4
                    height: 222
                    radius: Theme.cardRadius
                    ground: "transparent"
                    Nav.entry: active.count === 0 && index === 0
                    onClicked: hub.startAsked(modelData)

                    UiText {
                        x: 17
                        y: 16
                        role: "h3"
                        text: tile.modelData.title
                    }
                    Icon {
                        anchors.right: parent.right
                        anchors.rightMargin: 17
                        y: 18
                        name: "next"
                        size: 16
                        colour: Theme.slate
                    }

                    component Side: Column {
                        id: side

                        property var car
                        property string label
                        property string words

                        width: (tile.width - 34 - 32) / 2
                        spacing: 4

                        CareerCar {
                            width: parent.width
                            height: width * 9 / 16
                            car: side.car
                        }
                        UiText {
                            topPadding: 6
                            height: 24
                            role: "lbl"
                            text: side.label
                        }
                        UiText {
                            width: parent.width
                            role: "rowLabel"
                            size: 13
                            lineHeightFactor: 1.35
                            wrapMode: Text.Wrap
                            text: side.words
                        }
                    }

                    Side {
                        x: 17
                        y: 48
                        car: tile.modelData.first
                        label: "Starts in"
                        words: tile.modelData.starts
                    }
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 74
                        name: "next"
                        size: 14
                        colour: Theme.slate
                    }
                    Side {
                        x: tile.width - 17 - width
                        y: 48
                        car: tile.modelData.last
                        label: "Tops out at"
                        words: tile.modelData.tops
                    }
                    UiText {
                        x: 17
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 15
                        role: "hint"
                        text: tile.modelData.steps
                    }
                }
            }
        }
    }
}
