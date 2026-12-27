pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The race before the lights (the web's RaceSetupPanel): the event, how it is run, the grid that makes, and the start.
// The start's bar isn't among the rows, which scroll: the panel's frame pins it below them (`footer`).
Column {
    id: panel

    required property QtObject scene
    property var circuit: ({})
    property var car: ({})
    /// The weather and the time of day, as a line
    property string conditions

    /// The bar with the start, once the frame has made it
    property Item bar: null

    signal opened(string panel)

    /// Down from the lowest row goes to Start race, which is below whatever is scrolled there, and up goes back
    function move(dir) {
        if (bar && bar.start.activeFocus && dir === "up") {
            rules.lowest.forceActiveFocus();
            return true;
        }
        if (dir === "down" && bar && rules.lowest.activeFocus) {
            bar.start.forceActiveFocus();
            return true;
        }
        return false;
    }

    readonly property var grid: scene.raceGrid
    readonly property int cars: scene.settingValues["race.opponents"] + 1

    /// Another panel's choice, and the way there
    component LinkRow: SettingRow {
        id: link

        required property string to

        Button {
            objectName: "change-" + link.to
            size: "sm"
            text: "Change"
            onClicked: panel.opened(link.to)
        }
    }

    spacing: 12

    Card {
        width: panel.width
        title: "Event"

        LinkRow {
            to: "circuit"
            label: "Circuit"
            hint: [panel.circuit.name, panel.circuit.layout].filter(Boolean).join(" · ")
        }
        LinkRow {
            to: "conditions"
            label: "Conditions"
            hint: panel.conditions
        }
        LinkRow {
            to: "car"
            label: "Car"
            hint: (panel.car.title || "") + " (entire field)"
        }
        SettingRow {
            objectName: "gridByQualifying"
            visible: rules.qualifies
            label: "Grid"
            hint: "Set by qualifying, " + panel.cars + " cars"
        }
        Disclosure {
            objectName: "showGrid"
            visible: !rules.qualifies
            width: parent.width
            moreLabel: "Show grid (" + panel.cars + " cars)"
            lessLabel: "Hide grid"

            Grid {
                id: places

                width: parent.width
                columns: width >= 560 ? 3 : 2
                columnSpacing: 12
                rowSpacing: 4

                Repeater {
                    model: panel.grid

                    Rectangle {
                        id: place

                        required property int index
                        required property var modelData

                        width: (places.width - (places.columns - 1) * places.columnSpacing) / places.columns
                        height: 28
                        radius: Theme.nubRadius
                        color: modelData.player ? Theme.alpha(Theme.volt, 0.1) : "transparent"

                        UiText {
                            id: number

                            x: 8
                            width: 20
                            anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignRight
                            role: "data"
                            size: 12
                            color: Theme.slate
                            text: place.index + 1
                        }
                        Rectangle {
                            id: stripe

                            anchors.left: number.right
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: 4
                            height: 12
                            radius: 2
                            color: place.modelData.colour
                        }
                        UiText {
                            anchors.left: stripe.right
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            role: "data"
                            size: 14
                            color: place.modelData.player ? Theme.volt : Theme.chalk
                            text: place.modelData.code
                        }
                    }
                }
            }
            UiText {
                visible: panel.scene.settingValues["race.grid"] === "random"
                role: "hint"
                text: "Your grid slot is drawn at the start."
            }
        }
    }
    RaceRules {
        id: rules

        width: panel.width
        scene: panel.scene
        lapMetres: panel.circuit.lengthM || 0
    }

    /// Of the race, for the start's bar
    readonly property string summary: {
        const s = scene.settingValues;
        const drivers = s["race.opponents"] === 1 ? "1 AI car" : s["race.opponents"] + " AI cars";
        if (s["race.length"] === "time")
            return s["race.minutes"] + " min, " + drivers;
        return (s["race.laps"] === 1 ? "1 lap" : s["race.laps"] + " laps") + ", " + rules.distance + ", " + drivers;
    }
    readonly property string drivers: {
        const s = scene.settingValues;
        const start = s["race.startMode"];
        return rules.skillWord(s["aiSkill"]) + " AI" + (start === "auto" ? "" : ", " + start + " start")
            + (start !== "rolling" && s["race.launch"] === "manual" && !rules.automatic ? ", manual launch" : "");
    }

    property Component footer: Component {
        Rectangle {
            property alias start: start

            implicitHeight: 72
            radius: Theme.cardRadius
            color: Theme.carbon
            border.width: 1
            border.color: Theme.line

            Column {
                x: 18
                width: start.x - 18 - 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                UiText {
                    width: parent.width
                    role: "rowLabel"
                    elide: Text.ElideRight
                    text: panel.summary
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    elide: Text.ElideRight
                    text: panel.drivers
                }
            }
            Button {
                id: start

                objectName: "startRace"
                Nav.skip: true
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                variant: "primary"
                size: "lg"
                sound: "start"
                padPrompt: "menu"
                text: "Start race"
                loading: panel.scene.raceWaits
                reason: panel.scene.canDrive ? "" : "This car can't be driven"
                onClicked: panel.scene.startRace()
            }
        }
    }
}
