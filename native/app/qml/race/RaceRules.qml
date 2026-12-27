pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// How a race against the computer's drivers is run (the web's RaceRules): the field, the race and its rules. For
// later: the start and its launch (8.11), track limits and the rules' presets (8.13), fuel (8.15), pit stops (8.16)
// and qualifying (8.17).
Item {
    id: rules

    required property QtObject scene
    /// Of the circuit (m), for the race's distance
    property real lapMetres: 0

    readonly property var values: scene.settingValues
    readonly property string length: values["race.length"]
    readonly property int laps: values["race.laps"]
    readonly property int opponents: values["race.opponents"]
    readonly property bool wide: width >= 732
    readonly property real cell: wide ? (width - 12) / 2 : width

    readonly property string distance: {
        const km = laps * lapMetres / 1000;
        return scene.speedUnit === "mph" ? (km / 1.609344).toFixed(1) + "\u00a0mi" : km.toFixed(1) + "\u00a0km";
    }
    function set(field, value) {
        scene.setSettings({ [field]: value });
    }
    /// The nearest of the web's four levels, the higher of two as near
    function skillWord(skill) {
        let best = ["Rookie", 0];
        for (const level of [["Rookie", 0], ["Amateur", 35], ["Pro", 70], ["Alien", 100]])
            if (Math.abs(level[1] - skill) <= Math.abs(best[1] - skill))
                best = level;
        return best[0];
    }
    /// The lowest row, after which the panel ends, and its control
    readonly property Item lowest: !wide || race.height >= left.height ? lastOfRace : lastOfRules

    /// One of the choices of a setting of the race
    component Choice: Segmented {
        required property string field

        objectName: "control-" + field
        value: rules.values["race." + field]
        onChosen: id => rules.set("race." + field, id)
    }

    implicitHeight: wide ? Math.max(left.height, race.height) : left.height + 12 + race.height

    Column {
        id: left

        width: rules.cell
        spacing: 12

        Card {
            width: parent.width
            title: "Field"

            SettingRow {
                label: "AI opponents"
                hint: rules.opponents > 7 ? "Large fields may lower frame rate" : ""

                Select {
                    objectName: "control-opponents"
                    width: 128
                    value: String(rules.opponents)
                    options: Array.from({ length: 11 }, (_, i) => ({ id: String(i + 1), label: i === 0 ? "1 car" : (i + 1) + " cars" }))
                    onChosen: id => rules.set("race.opponents", Number(id))
                }
            }
            SettingRow {
                label: "AI level"

                Slider {
                    objectName: "control-aiSkill"
                    from: 0
                    to: 100
                    bigStep: 5
                    defaultValue: rules.scene.settingDefaults["aiSkill"]
                    value: rules.values["aiSkill"]
                    format: v => rules.skillWord(v) + " " + v
                    onMoved: v => rules.set("aiSkill", v)
                }
            }
            SettingRow {
                label: "AI aggression"
                hint: ({ clean: "More room, fewer lunges", normal: "True to each driver", hard: "Late dives, firm defence" })[rules.values["race.aggression"]]

                Choice {
                    field: "aggression"
                    options: [{ id: "clean", label: "Clean" }, { id: "normal", label: "Normal" }, { id: "hard", label: "Hard" }]
                }
            }
        }
        Card {
            width: parent.width
            title: "Rules"

            SettingRow {
                id: lastOfRules

                label: "Damage"

                Choice {
                    field: "damage"
                    options: [{ id: "off", label: "Off" }, { id: "reduced", label: "Reduced" }, { id: "full", label: "Full" }]
                }
            }
        }
    }
    Card {
        id: race

        x: rules.wide ? rules.cell + 12 : 0
        y: rules.wide ? 0 : left.height + 12
        width: rules.cell
        title: "Race"

        SettingRow {
            label: "Race length"
            hint: rules.length === "time" ? "When time expires, the leader finishes their current lap, followed by the rest of the field." : ""

            Choice {
                field: "length"
                options: [{ id: "laps", label: "Laps" }, { id: "time", label: "Time" }]
            }
        }
        SettingRow {
            visible: rules.length === "time"
            label: "Time"

            Segmented {
                objectName: "control-minutes"
                value: String(rules.values["race.minutes"])
                options: [10, 15, 20, 30, 45, 60].map(m => ({ id: String(m), label: m + " min" }))
                onChosen: id => rules.set("race.minutes", Number(id))
            }
        }
        SettingRow {
            visible: rules.length !== "time"
            label: "Laps"
            hint: rules.distance

            Stepper {
                objectName: "control-laps"
                from: 1
                to: 50
                value: rules.laps
                onMoved: value => rules.set("race.laps", value)
            }
        }
        SettingRow {
            label: "Grid slot"

            Choice {
                field: "grid"
                options: [{ id: "front", label: "Pole" }, { id: "middle", label: "Middle" }, { id: "back", label: "Back" }, { id: "random", label: "Random" }]
            }
        }
        SettingRow {
            id: lastOfRace

            label: "AI grid"
            hint: rules.values["race.aiGrid"] === "qualifying" ? "Pace order with qualifying variance" : ""

            Choice {
                field: "aiGrid"
                options: [{ id: "qualifying", label: "Qualifying" }, { id: "pace", label: "By pace" }, { id: "reversed", label: "Reversed" }]
            }
        }
    }
}
