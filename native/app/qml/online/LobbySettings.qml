pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The room's race, in the order in which a race against the computer is set up (the web's LobbySettingsCards): the
// event, the race and its rules. The host sets it while the room is open; everybody else reads it.
Column {
    id: cards

    required property QtObject scene
    readonly property QtObject room: scene.room
    readonly property var status: room.status
    readonly property var is: room.choices
    readonly property bool editable: status.hosts === true && !status.locked
    /// There is a page to choose the circuit on
    property bool picksCircuit: false

    signal circuitAsked

    readonly property string distance: {
        const metres = Number(is.laps ?? 0) * (is.lapMetres ?? 0);
        if (metres <= 0)
            return "";
        return scene.speedUnit === "mph" ? (metres / 1609.344).toFixed(1) + "\u00a0mi" : (metres / 1000).toFixed(1) + "\u00a0km";
    }
    function minutes(numbers) {
        return numbers.map(n => ({ id: String(n), label: n === 0 ? "Off" : n + " min" }));
    }

    /// The nearest of the web's four levels, the higher of two as near
    function skillWord(skill) {
        let best = ["Rookie", 0];
        for (const level of [["Rookie", 0], ["Amateur", 35], ["Pro", 70], ["Alien", 100]])
            if (Math.abs(level[1] - skill) <= Math.abs(best[1] - skill))
                best = level;
        return best[0];
    }

    component Row_: LobbyRow {
        room: cards.room
        editable: cards.editable
    }

    spacing: 12

    Card {
        width: parent.width
        title: "Event"
        description: cards.status.hosts !== true || !cards.status.locked ? "" : cards.status.qualifying ? "Locked during qualifying"
                   : cards.status.racing ? "Locked during the race" : ""

        SettingRow {
            visible: cards.editable
            label: "Circuit"
            hint: cards.picksCircuit ? cards.is.circuit ?? "" : (cards.is.circuit ?? "") + ". Change it from the main menu"

            Button {
                objectName: "roomCircuit"
                visible: cards.picksCircuit
                size: "sm"
                text: "Change"
                onClicked: cards.circuitAsked()
            }
        }
        Row_ {
            visible: !cards.editable
            name: "circuit"
            kind: ""
            label: "Circuit"
        }
        Row_ {
            name: "carClass"
            label: "Cars"
            kind: cards.is.vehicle ? "" : "select"
            hint: cards.is.carsHint ?? ""
            shown: cards.is.vehicle || (options.find(o => o.id === value)?.label ?? value)
            options: [{ id: "any", label: "Any car" }, { id: "f1", label: "Formula Open-Wheel" }, { id: "gt3", label: "GT3" },
                { id: "hypercar", label: "Hypercar" }, { id: "proto", label: "Prototypes" }, { id: "stock", label: "Stock Car" },
                { id: "classic", label: "Classic GT & Touring" }, { id: "road", label: "Road cars" }, { id: "fs", label: "Formula Student" }]
        }
        Row_ {
            name: "weather"
            label: "Weather"
            options: [{ id: "clear", label: "Clear" }, { id: "overcast", label: "Overcast" }, { id: "light_rain", label: "Light rain" },
                { id: "heavy_rain", label: "Heavy rain" }, { id: "drying", label: "Drying" }, { id: "dynamic", label: "Dynamic" }]
        }
        Row_ {
            name: "timeOfDay"
            label: "Time of day"
            options: [{ id: "dawn", label: "Dawn" }, { id: "morning", label: "Morning" }, { id: "noon", label: "Noon" }, { id: "midday", label: "Midday" },
                { id: "afternoon", label: "Afternoon" }, { id: "golden_hour", label: "Golden hour" }, { id: "dusk", label: "Dusk" }, { id: "night", label: "Night" }]
        }
        Row_ {
            name: "timePace"
            label: "Time speed"
            options: [0, 1, 5, 15, 60].map(n => ({ id: String(n), label: n === 0 ? "Fixed" : n + "x" }))
        }
    }
    Card {
        width: parent.width
        title: "Race"

        Row_ {
            name: "length"
            label: "Race length"
            kind: "segmented"
            hint: value === "time" ? "When time expires, the leader completes their current lap, then everyone else finishes theirs." : ""
            options: [{ id: "laps", label: "Laps" }, { id: "time", label: "Time" }]
        }
        Row_ {
            visible: cards.is.length === "time"
            name: "raceMinutes"
            label: "Time"
            options: cards.minutes([10, 15, 20, 30, 45, 60])
        }
        Row_ {
            visible: cards.is.length !== "time"
            name: "laps"
            label: "Laps"
            kind: "stepper"
            hint: cards.distance
            shown: cards.distance !== "" ? value + " · " + cards.distance : value
        }
        Row_ {
            name: "qualifying"
            label: "Qualifying"
            kind: "segmented"
            hint: value !== "0" ? "Best clean lap sets the grid" : ""
            options: cards.minutes([0, 3, 5, 10])
        }
        Row_ {
            readonly property bool set: cards.is.qualifying !== "0"

            name: "gridOrder"
            label: "Grid order"
            kind: set ? "" : "segmented"
            shown: set ? "Set by qualifying" : options.find(o => o.id === value)?.label ?? ""
            hint: ({ qualifying: "Quickest lap first; join order if no times set", reverse: "Reverse qualifying order (or join order)",
                     random: "Drawn at the start" })[value] ?? ""
            options: [{ id: "qualifying", label: "Qualifying" }, { id: "reverse", label: "Reverse" }, { id: "random", label: "Random" }]
        }
        Row_ {
            name: "computers"
            label: "AI drivers"
            hint: "Race only (not practice or qualifying). Runs on your computer: up to 6."
            options: Array.from({ length: 7 }, (_, i) => ({ id: String(i), label: i === 0 ? "None" : String(i) }))
        }
        Row_ {
            visible: Number(cards.is.computers ?? 0) > 0
            name: "computerSkill"
            label: "AI level"
            kind: "slider"
            from: 0
            to: 100
            usual: 100
            format: v => cards.skillWord(v) + " " + v
            shown: format(Number(value))
        }
        Row_ {
            name: "start"
            label: "Start"
            kind: "segmented"
            options: [{ id: "standing", label: "Standing" }, { id: "rolling", label: "Rolling" }]
        }
        Row_ {
            visible: cards.is.start === "standing"
            name: "launch"
            label: "Launch"
            kind: "segmented"
            hint: value === "manual" ? "Hold clutch and revs, release at lights out (+5 s / +10 s jump penalty)" : "Held on the grid until lights out"
            options: [{ id: "assisted", label: "Assisted" }, { id: "manual", label: "Manual" }]
        }
    }
    Card {
        width: parent.width
        title: "Rules"

        Row_ {
            name: "rules.preset"
            label: "Rules"
            hint: ({
                classic: "Track-limit strikes: +3 s on the third, then +5 s",
                auto: "Open-wheel rules for single-seaters, endurance rules for the rest",
                open_wheel: "Track limits by strikes: +5 s at 4, +10 s at 8, disqualification at 12",
                endurance_sprint: "Track limits by weighted points: +5 s at 5, +10 s at 10, disqualification at 15"
            })[value] ?? ""
            options: [{ id: "classic", label: "Classic" }, { id: "auto", label: "Auto" }, { id: "open_wheel", label: "Open-wheel" }, { id: "endurance_sprint", label: "Endurance" }]
        }
        Row_ {
            name: "rules.trackLimits"
            label: "Track limits"
            kind: "segmented"
            options: [{ id: "on", label: "On" }, { id: "off", label: "Off" }]
        }
        Row_ {
            name: "rules.penalties"
            label: "Penalties"
            kind: "toggle"
            hint: "Time added for track limits and jump starts"
        }
        Row_ {
            name: "rules.stewards"
            label: "Race control"
            kind: "toggle"
            hint: "Penalises collisions and punts; warns then sends drivers to the pits for wrong-way driving or stopping on track. Judged by the host."
        }
        Row_ {
            name: "rules.pitStops"
            label: "Mandatory pit stops"
            kind: "segmented"
            hint: "Each car stops in its pit box this many times. A stop missed by the flag is 30 s on its time. A circuit without a pit lane asks for none."
            options: [{ id: "0", label: "None" }, { id: "1", label: "1" }, { id: "2", label: "2" }]
        }
        Row_ {
            name: "watchDelay"
            label: "Spectator delay"
            kind: "segmented"
            hint: "Spectators see the race this late, so nobody watching can tell a driver what's coming. Race directors always watch live."
            options: [{ id: "0", label: "Live" }, { id: "15", label: "15 s" }, { id: "30", label: "30 s" }, { id: "60", label: "1 min" }]
        }
        Row_ {
            name: "rules.damage"
            label: "Damage"
            kind: "segmented"
            options: [{ id: "off", label: "Off" }, { id: "reduced", label: "Reduced" }, { id: "full", label: "Full" }]
        }
        Row_ {
            name: "ghostMode"
            label: "Ghost mode"
            kind: "toggle"
            shown: value === "on" ? "On (no contact)" : "Off (collisions on)"
            hint: value === "on" ? "Cars pass through each other"
                : cards.is.collisions === "on" ? "Full contact (ghosted at spawn, in the pit lane, AFK, or during heavy lag)"
                : "Contact from lap 2 (ghosted on lap 1, at spawn, in the pit lane, AFK, or during heavy lag)"
        }
        Row_ {
            name: "rules.racingLine"
            label: "Racing line"
            hint: "Applies to everyone in the room; each player's own setting is restored when they leave."
            options: [{ id: "player", label: "Player's choice" }, { id: "off", label: "Off for everyone" }, { id: "zones", label: "Braking zones only" }]
        }
        Row_ {
            visible: cards.is.ghostMode !== "on"
            name: "collisions"
            label: "Collisions"
            hint: value === "on" ? "Full contact (ghosted at spawn, in the pit lane, AFK, or during heavy lag)" : value === "ghost_lap1" ? "No contact on the opening lap" : ""
            options: [{ id: "on", label: "On" }, { id: "ghost_lap1", label: "Ghosted lap 1" }, { id: "off", label: "Off" }]
        }
    }
}
