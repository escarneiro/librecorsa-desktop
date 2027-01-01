pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The week of the next race (the web's NextRaceView): its circuit and terms, and the fight for promotion
Item {
    id: week

    required property QtObject careers
    readonly property var page: careers.career
    readonly property var next: page.next || ({})
    readonly property var fight: next.promotion || ({})

    signal settingsAsked

    height: Math.max(hero.height, side.height)

    Card {
        id: hero

        width: (week.width - 12) * 1.55 / 2.45
        padding: 17
        spacing: 12

        Column {
            width: parent.width
            spacing: 8

            UiText {
                width: parent.width
                role: "h2"
                elide: Text.ElideRight
                text: week.next.circuit ? week.next.circuit.name : ""
            }
            Flow {
                width: parent.width
                spacing: 8

                Badges {
                    badges: (week.next.badges || []).slice(0, 1)
                }
                UiText {
                    height: 20
                    verticalAlignment: Text.AlignVCenter
                    visible: text !== ""
                    size: 13
                    text: week.next.circuit ? week.next.circuit.layout || "" : ""
                }
                Badges {
                    badges: (week.next.badges || []).slice(1)
                }
            }
        }
        Row {
            id: pictures

            width: parent.width
            height: 128
            spacing: 10

            Well {
                width: (pictures.width - 10) * 0.45
                height: 128

                Sketch {
                    anchors.fill: parent
                    anchors.margins: 18
                    outline: week.next.circuit ? week.next.circuit.outline || null : null
                }
                UiText {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    anchors.rightMargin: 10
                    role: "mono"
                    size: 11
                    weight: 700
                    color: Theme.slate
                    text: week.next.circuit ? week.next.circuit.length || "" : ""
                }
            }
            CareerCar {
                width: (pictures.width - 10) * 0.55
                height: 128
                car: week.page.season ? week.page.season.car : ({})
            }
        }
        Well {
            width: parent.width
            height: terms.height

            Grid {
                id: terms

                columns: 3

                Repeater {
                    model: week.next.brief || []

                    Item {
                        id: term

                        required property var modelData
                        required property int index

                        width: hero.width / 3 - 34 / 3
                        height: 55

                        Rectangle {
                            visible: term.index % 3 > 0
                            width: 1
                            height: parent.height
                            color: Theme.line
                        }
                        Rectangle {
                            visible: term.index > 2
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        UiText {
                            x: 13
                            y: 8
                            width: parent.width - 20
                            role: "hint"
                            text: term.modelData.label
                        }
                        UiText {
                            x: 13
                            y: 26
                            width: parent.width - 20
                            color: Theme.chalk
                            elide: Text.ElideRight
                            text: term.modelData.value
                        }
                    }
                }
            }
        }
        MissingNote {
            width: parent.width
            missing: week.page.missing
            careers: week.careers
        }
        UiText {
            objectName: "careerTrouble"
            width: parent.width
            visible: text !== ""
            wrapMode: Text.WordWrap
            color: Theme.loss
            text: week.careers.trouble
        }
        Flow {
            width: parent.width
            spacing: 12

            Button {
                objectName: "careerRace"
                variant: "primary"
                size: "lg"
                icon: "race"
                padPrompt: "menu"
                text: week.careers.loading ? "Loading…" : week.next.button || ""
                reason: week.page.drivable ? "" : "Its car or circuit isn't installed."
                Nav.entry: true
                onClicked: week.careers.race()
            }
            Item {
                width: settings.width
                height: 52

                Button {
                    id: settings

                    objectName: "careerRaceSettings"
                    anchors.verticalCenter: parent.verticalCenter
                    icon: "options"
                    text: "Race settings"
                    onClicked: week.settingsAsked()
                }
            }
            Item {
                width: points.width
                height: 52

                Badge {
                    id: points

                    anchors.verticalCenter: parent.verticalCenter
                    tone: "info"
                    icon: "overtake"
                    text: week.page.season ? week.page.season.race.multiplier : ""
                }
            }
        }
        TestStrip {
            width: parent.width
            careers: week.careers
            test: week.page.season ? week.page.season.test : ({})
            drivable: week.page.drivable
        }
    }

    Column {
        id: side

        x: hero.width + 12
        width: week.width - x
        spacing: 12

        Card {
            width: parent.width
            title: "Promotion fight"
            spacing: 10
            action: Badge {
                size: "sm"
                text: week.fight.badge ? week.fight.badge.text : ""
                tone: week.fight.badge ? week.fight.badge.tone : "neutral"
                icon: week.fight.badge ? week.fight.badge.icon : ""
            }

            Item {
                width: parent.width
                height: 46

                PlaceBadge {
                    id: standing

                    anchors.verticalCenter: parent.verticalCenter
                    size: "lg"
                    place: week.fight.place || 0
                    me: place > 0
                }
                Column {
                    x: standing.width + 12
                    anchors.verticalCenter: parent.verticalCenter

                    UiText {
                        role: "rowLabel"
                        text: week.fight.target || ""
                    }
                    UiText {
                        visible: text !== ""
                        role: "hint"
                        text: week.fight.note || ""
                    }
                }
                Column {
                    anchors.right: parent.right

                    UiText {
                        anchors.right: parent.right
                        role: "data"
                        size: 20
                        lineHeightFactor: 1.3
                        color: Theme.chalk
                        text: week.fight.points || ""
                    }
                    UiText {
                        anchors.right: parent.right
                        role: "hint"
                        text: "Pts"
                    }
                }
            }
            UiText {
                role: "rowLabel"
                size: 14
                text: week.fight.progress || ""
            }
            Bar {
                width: parent.width
                share: week.fight.share || 0
                tone: week.fight.tone || "info"
            }
            Item {
                width: parent.width
                height: 20

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 13
                    text: week.fight.attemptText || ""
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Repeater {
                        model: 3

                        Rectangle {
                            required property int index

                            width: 24
                            height: 10
                            radius: 5
                            color: index < week.fight.attempt ? Theme.chalk : Theme.titanium
                            border.width: 1
                            border.color: index < week.fight.attempt ? Theme.chalk : Theme.keyline
                        }
                    }
                }
            }
        }
        Card {
            width: parent.width
            title: "Bonus objectives"

            Aims {
                width: parent.width
                aims: week.next.objectives || []
            }
        }
    }
}
