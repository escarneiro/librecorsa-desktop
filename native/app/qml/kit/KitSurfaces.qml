pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

KitGroup {
    title: "Surfaces"
    caption: "A sheet per screen region over the scene, cards inside it, wells inside a card. A card names itself with a plain heading; it never holds another card."

    KitScene {
        width: parent.width

        Sheet {
            width: parent.width

            Row {
                id: cards

                width: parent.width
                spacing: 12

                Card {
                    id: laps

                    width: (cards.width - cards.spacing) / 2
                    height: Math.max(implicitHeight, tyres.implicitHeight)
                    title: "Best laps"
                    action: Button {
                        variant: "ghost"
                        size: "sm"
                        icon: "lucide/rotate-ccw"
                        text: "Reset"
                    }

                    Row {
                        id: wells

                        width: parent.width
                        spacing: 8

                        Repeater {
                            model: [["Best", "1:42.318"], ["Theoretical", "1:41.906"], ["Last", "1:43.050"]]

                            Well {
                                id: well

                                required property var modelData

                                width: (wells.width - 2 * wells.spacing) / 3
                                height: figures.implicitHeight + 20

                                Column {
                                    id: figures

                                    x: 12
                                    y: 10
                                    spacing: 4

                                    UiText {
                                        role: "data"
                                        size: 16
                                        color: Theme.chalk
                                        text: well.modelData[1]
                                    }
                                    UiText {
                                        role: "hint"
                                        text: well.modelData[0]
                                    }
                                }
                            }
                        }
                    }
                }
                Card {
                    id: tyres

                    width: (cards.width - cards.spacing) / 2
                    height: Math.max(implicitHeight, laps.implicitHeight)
                    title: "Tyres"
                    description: "Card with a line under its title"

                    Meter {
                        width: parent.width
                        label: "Front left"
                        value: 0.82
                        tone: "good"
                        detail: "82%"
                        labelWidth: 112
                    }
                    Meter {
                        width: parent.width
                        label: "Front right"
                        value: 0.64
                        tone: "warn"
                        detail: "64%"
                        labelWidth: 112
                    }
                    Meter {
                        width: parent.width
                        label: "Rear left"
                        value: 0.31
                        tone: "bad"
                        detail: "31%"
                        labelWidth: 112
                    }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 12

        Card {
            width: parent.width
            title: "Steering assist"

            UiText {
                role: "body"
                text: "Card content"
            }
        }
        Card {
            width: parent.width
            title: "Widgets and cues"

            UiText {
                role: "body"
                text: "Card content"
            }
        }
    }
}
