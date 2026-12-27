pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// How a race against the computer's drivers is run (the web's RaceRules): the field, the race and its
// rules.
Item {
    id: rules

    required property QtObject scene
    /// Of the circuit (m), for the race's distance
    property real lapMetres: 0

    readonly property var values: scene.settingValues
    readonly property string length: values["race.length"]
    readonly property int laps: values["race.laps"]
    readonly property int opponents: values["race.opponents"]
    readonly property bool automatic: values["autoGearbox"] === true
    /// Which makes the grid: its slot and the others' order count only without
    readonly property bool qualifies: values["race.qualifying"] > 0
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
                label: "Rules"
                hint: ({
                    auto: "Open-wheel rules for single-seaters, endurance rules for the rest",
                    open_wheel: "Track limits by strikes: +5 s at 4, +10 s at 8, disqualification at 12",
                    endurance_sprint: "Track limits by weighted points: +5 s at 5, +10 s at 10, disqualification at 15"
                })[rules.values["race.rulePreset"]]

                Choice {
                    field: "rulePreset"
                    options: [{ id: "auto", label: "Auto" }, { id: "open_wheel", label: "Open-wheel" }, { id: "endurance_sprint", label: "Endurance" }]
                }
            }
            SettingRow {
                label: "Track limits"
                hint: rules.values["race.trackLimits"] === "off" ? "Course cuts only" : ""

                Choice {
                    field: "trackLimits"
                    options: [{ id: "auto", label: "On" }, { id: "off", label: "Off" }]
                }
            }
            SettingRow {
                label: "Damage"

                Choice {
                    field: "damage"
                    options: [{ id: "off", label: "Off" }, { id: "reduced", label: "Reduced" }, { id: "full", label: "Full" }]
                }
            }
            SettingRow {
                id: lastOfRules

                readonly property bool burns: rules.values["race.fuelUse"] === true

                label: "Fuel use"
                hint: burns ? "Races only: every car starts with fuel for the distance plus one lap and gets lighter as it burns. Lower Starting fuel in the garage to run lighter, at the risk of running dry. Practice and races longer than a full tank keep a fixed load"
                            : "Every car carries a fixed fuel load and burns none"

                Segmented {
                    objectName: "control-fuelUse"
                    value: lastOfRules.burns ? "on" : "off"
                    options: [{ id: "off", label: "Off" }, { id: "on", label: "On" }]
                    onChosen: id => rules.set("race.fuelUse", id === "on")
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
            id: stops

            readonly property int asked: Math.min(2, rules.values["race.pitStops"])

            label: "Pit stops"
            hint: asked > 0 ? "Every car must stop for new tyres. Worn tyres or damage can still force extra stops." : ""

            Segmented {
                objectName: "control-pitStops"
                value: String(stops.asked)
                options: [{ id: "0", label: "None" }, { id: "1", label: "1" }, { id: "2", label: "2" }]
                onChosen: id => rules.set("race.pitStops", Number(id))
            }
        }
        SettingRow {
            label: "Qualifying"
            hint: rules.qualifies ? "Solo session; best clean lap sets grid position" : ""

            Segmented {
                objectName: "control-qualifying"
                value: String(rules.values["race.qualifying"])
                options: [{ id: "0", label: "Off" }].concat([5, 10, 15].map(m => ({ id: String(m), label: m + " min" })))
                onChosen: id => rules.set("race.qualifying", Number(id))
            }
        }
        SettingRow {
            visible: !rules.qualifies
            label: "Grid slot"

            Choice {
                field: "grid"
                options: [{ id: "front", label: "Pole" }, { id: "middle", label: "Middle" }, { id: "back", label: "Back" }, { id: "random", label: "Random" }]
            }
        }
        SettingRow {
            visible: !rules.qualifies
            label: "AI grid"
            hint: rules.values["race.aiGrid"] === "qualifying" ? "Pace order with qualifying variance" : ""

            Choice {
                field: "aiGrid"
                options: [{ id: "qualifying", label: "Qualifying" }, { id: "pace", label: "By pace" }, { id: "reversed", label: "Reversed" }]
            }
        }
        SettingRow {
            label: "Start"
            hint: rules.values["race.startMode"] === "auto" ? "Set by rules" : ""

            Choice {
                field: "startMode"
                options: [{ id: "auto", label: "Auto" }, { id: "standing", label: "Standing" }, { id: "rolling", label: "Rolling" }]
            }
        }
        SettingRow {
            id: lastOfRace

            label: "Launch"
            hint: rules.values["race.startMode"] === "rolling" ? "Standing starts only"
                : rules.automatic ? "Requires manual gearbox"
                : rules.values["race.launch"] === "manual" ? "Hold clutch and revs, release at lights out (+5 s / +10 s jump penalty)"
                : "Held on the grid until lights out"

            Choice {
                field: "launch"
                value: rules.automatic ? "assisted" : rules.values["race.launch"]
                options: [{ id: "assisted", label: "Assisted" }, { id: "manual", label: "Manual", disabled: rules.automatic }]
            }
        }
    }
}
