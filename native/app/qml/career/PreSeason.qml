pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Before a season: its settings, which its start fixes (the web's PreSeasonView)
Column {
    id: before

    required property QtObject careers
    readonly property var page: careers.career
    readonly property var season: page.season || ({})

    signal startAsked
    signal switchAsked
    signal circuitsAsked

    spacing: 12

    Card {
        width: parent.width
        padding: 17
        spacing: 12

        Row {
            id: hero

            width: parent.width
            spacing: 16

            Column {
                id: words

                width: (parent.width - 16) * 1.6 / 2.35
                spacing: 12

                Column {
                    width: parent.width
                    spacing: 8

                    UiText {
                        width: parent.width
                        role: "h2"
                        elide: Text.ElideRight
                        text: before.season.series || ""
                    }
                    Row {
                        spacing: 8

                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 13
                            text: before.season.car ? before.season.car.title : ""
                        }
                        Badge {
                            size: "sm"
                            tone: "warn"
                            text: "Pre-season"
                        }
                        Badge {
                            size: "sm"
                            text: before.season.number || ""
                        }
                        Badge {
                            visible: text !== ""
                            size: "sm"
                            tone: "warn"
                            text: before.season.attempt || ""
                        }
                    }
                }
                Figures {
                    width: parent.width
                    figures: before.season.figures || []
                }
                Row {
                    spacing: 12

                    Button {
                        objectName: "careerStart"
                        variant: "primary"
                        size: "lg"
                        icon: "race"
                        text: "Start season"
                        Nav.entry: true
                        onClicked: before.startAsked()
                    }
                    Button {
                        objectName: "careerSwitch"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: before.season.canSwitch === true
                        variant: "ghost"
                        icon: "browse"
                        text: "Switch series"
                        onClicked: before.switchAsked()
                    }
                }
            }
            CareerCar {
                width: hero.width - words.width - 16
                height: words.height
                pad: 24
                car: before.season.car
            }
        }
        MissingNote {
            width: parent.width
            missing: before.page.missing
            careers: before.careers
        }
        TestStrip {
            width: parent.width
            careers: before.careers
            test: before.season.test
            drivable: !before.page.missing || !before.page.missing.title
        }
    }

    Row {
        width: parent.width
        spacing: 12

        Card {
            width: (parent.width - 12) / 2
            title: "Season settings"
            spacing: 6

            Column {
                width: parent.width
                visible: cars.count > 1
                spacing: 8
                bottomPadding: 6

                UiText {
                    role: "rowLabel"
                    text: "Car"
                }
                Grid {
                    id: carGrid

                    width: parent.width
                    columns: 2
                    spacing: 8

                    Repeater {
                        id: cars

                        // Its tiles stay, and keep the focus, when the choice is renewed
                        model: (before.season.cars || []).length

                        OptionTile {
                            required property int index
                            readonly property var car: (before.season.cars || [])[index] || ({})

                            objectName: `careerCar${index}`
                            width: (carGrid.width - 8) / 2
                            title: car.title || ""
                            description: car.missing ? "Not installed" : ""
                            checked: car.chosen === true
                            onSelected: before.careers.changeSeason({ car: car.id })
                        }
                    }
                }
            }
            SettingRow {
                label: "Season length"

                Segmented {
                    objectName: "careerLength"
                    size: "sm"
                    options: before.season.lengths || []
                    value: before.season.length || ""
                    onChosen: id => before.careers.changeSeason({ length: id })
                }
            }
            Column {
                width: parent.width
                topPadding: 8
                bottomPadding: 8
                spacing: 8

                UiText {
                    role: "rowLabel"
                    text: "Calendar"
                }
                Flow {
                    width: parent.width
                    spacing: 6

                    Repeater {
                        model: before.season.circuitNames || []

                        Badge {
                            required property var modelData
                            required property int index

                            text: `R${index + 1} · ${modelData}`
                        }
                    }
                    Button {
                        objectName: "careerCircuits"
                        size: "sm"
                        icon: "circuit"
                        text: "Pick circuits"
                        onClicked: before.circuitsAsked()
                    }
                }
            }
            SettingRow {
                label: "Mulligans"

                Row {
                    spacing: 12

                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: text !== ""
                        size: "sm"
                        tone: before.season.bonusGood ? "good" : "neutral"
                        text: before.season.bonus || ""
                    }
                    Stepper {
                        from: 0
                        to: before.season.mostMulligans || 6
                        value: before.season.mulligans || 0
                        onMoved: n => before.careers.changeSeason({ mulligans: n })
                    }
                }
            }
        }
        Card {
            width: (parent.width - 12) / 2
            title: "Race settings"
            action: Badge {
                tone: "info"
                icon: "overtake"
                text: before.season.race ? before.season.race.multiplier : ""
            }

            RaceFields {
                width: parent.width
                careers: before.careers
                race: before.season.race || ({})
            }
        }
    }
}
