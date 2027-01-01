import QtQuick
import LibreCorsa.Native
import "../ui"

// A race's settings, open between any rounds but for the grid's size
Column {
    id: fields

    required property QtObject careers
    /// CareerPages::raceFields
    property var race: ({})

    spacing: 6

    SettingRow {
        label: "Race length"
        hint: fields.race.stops || ""

        Segmented {
            size: "sm"
            options: fields.race.lengths || []
            value: fields.race.length || ""
            onChosen: id => fields.careers.changeRace({ length: id })
        }
    }
    SettingRow {
        label: fields.race.rivals || ""

        Segmented {
            size: "sm"
            options: fields.race.ais || []
            value: fields.race.ai || ""
            onChosen: id => fields.careers.changeRace({ ai: id })
        }
    }
    SettingRow {
        label: "Damage"

        Segmented {
            size: "sm"
            options: fields.race.damages || []
            value: fields.race.damage || ""
            onChosen: id => fields.careers.changeRace({ damage: id })
        }
    }
    SettingRow {
        label: "Grid size"
        disabled: fields.race.started === true
        reason: "Locked once the season has started."

        Stepper {
            from: 4
            to: fields.race.mostGrid || 12
            value: fields.race.grid || 4
            onMoved: n => fields.careers.changeRace({ grid: n })
        }
    }
    SettingRow {
        label: "Qualifying"
        hint: fields.race.qualifyingHint || ""

        Segmented {
            size: "sm"
            options: fields.race.qualifyings || []
            value: fields.race.qualifying || ""
            onChosen: id => fields.careers.changeRace({ qualifying: Number(id) })
        }
    }
}
