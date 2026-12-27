pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The weather and the hour on the circuit (the web's ConditionsPanel, but for its forecast, grip and realism, which come
// with milestone 8): what a drive starts in, and how fast time passes; over the paused car, also what it is like there
// now
Column {
    id: sheet

    required property QtObject scene
    /// A drive is under way: a change starts the time of day again there
    property bool session: false

    readonly property var weathers: [
        { id: "clear", label: "Clear", icon: "weatherClear", detail: "Dry, sunny" },
        { id: "overcast", label: "Overcast", icon: "weatherCloud", detail: "Dry, grey sky, cooler track" },
        { id: "light_rain", label: "Light rain", icon: "weatherDrizzle", detail: "Wet track, intermediates" },
        { id: "heavy_rain", label: "Heavy rain", icon: "weatherRain", detail: "Standing water, full wets" },
        { id: "drying", label: "Drying", icon: "weatherDrying", detail: "Rain has stopped, dry line forming" },
        { id: "dynamic", label: "Dynamic", icon: "random", detail: "Changes during the session" }
    ]
    readonly property var times: [
        { id: "dawn", label: "Dawn", icon: "dawn" },
        { id: "morning", label: "Morning", icon: "day" },
        { id: "noon", label: "Noon", icon: "day" },
        { id: "midday", label: "Midday", icon: "day" },
        { id: "afternoon", label: "Afternoon", icon: "day" },
        { id: "golden_hour", label: "Golden hour", icon: "goldenHour" },
        { id: "dusk", label: "Dusk", icon: "dusk" },
        { id: "night", label: "Night", icon: "night" }
    ]
    readonly property var paces: [0, 1, 5, 15, 60]
    readonly property var surfaces: ({ dry: "Dry", damp: "Damp", wet: "Wet", flooded: "Flooded" })

    function clock(hour) {
        const minutes = Math.round(hour * 60) % (24 * 60);
        return String(Math.floor(minutes / 60)).padStart(2, "0") + ":" + String(minutes % 60).padStart(2, "0");
    }
    function warmth(degrees) {
        const f = scene.settingValues["ui.units.temperature"] === "f";
        return Math.round(f ? degrees * 9 / 5 + 32 : degrees) + (f ? " °F" : " °C");
    }

    spacing: 12
    Nav.zone: "conditions"

    Card {
        width: sheet.width
        title: "Weather"

        Grid {
            id: skies

            width: parent.width
            columns: width >= 640 ? 3 : 2
            columnSpacing: 8
            rowSpacing: 8

            Repeater {
                model: sheet.weathers

                OptionTile {
                    required property var modelData

                    objectName: "weather-" + modelData.id
                    width: (skies.width - (skies.columns - 1) * skies.columnSpacing) / skies.columns
                    title: modelData.label
                    icon: modelData.icon
                    description: modelData.detail
                    checked: sheet.scene.weather === modelData.id
                    onSelected: sheet.scene.chooseWeather(modelData.id)
                }
            }
        }
    }

    Card {
        width: sheet.width
        title: "Time of day"

        Grid {
            id: grid

            readonly property real cell: (width - (columns - 1) * columnSpacing) / columns

            width: parent.width
            columns: width >= 640 ? 4 : 2
            columnSpacing: 8
            rowSpacing: 8

            Repeater {
                model: sheet.times

                OptionTile {
                    required property var modelData

                    objectName: "time-" + modelData.id
                    width: grid.cell
                    title: modelData.label
                    icon: modelData.icon
                    mono: true
                    description: sheet.clock(sheet.scene.hourOfTime(modelData.id)) + (modelData.id === sheet.scene.circuitTime ? " · circuit default" : "")
                    checked: sheet.scene.timeOfDay === modelData.id
                    onSelected: sheet.scene.chooseTimeOfDay(modelData.id)
                }
            }
        }
        Item {
            width: 1
            height: 4
        }
        SettingRow {
            objectName: "row-timeScale"
            label: "Time progression"

            Segmented {
                objectName: "control-timeScale"
                value: String(sheet.scene.settingValues["conditions.timeScale"])
                options: sheet.paces.map(pace => ({ id: String(pace), label: pace === 0 ? "Fixed" : pace + "x" }))
                onChosen: id => sheet.scene.setSettings({ "conditions.timeScale": Number(id) })
            }
        }
    }

    Card {
        width: sheet.width
        visible: sheet.session
        title: "On track now"

        Row {
            spacing: 32

            Repeater {
                model: [["Clock", sheet.clock(sheet.scene.hour)], ["Air", sheet.warmth(sheet.scene.airTemperature)],
                        ["Track", sheet.warmth(sheet.scene.roadTemperature)],
                        ["Surface", sheet.surfaces[sheet.scene.roadSurface] + (sheet.scene.raining ? ", raining" : "")]]

                Column {
                    id: reading

                    required property var modelData

                    spacing: 2

                    UiText {
                        role: "hint"
                        text: reading.modelData[0]
                    }
                    UiText {
                        role: "data"
                        size: 15
                        text: reading.modelData[1]
                    }
                }
            }
        }
    }

    UiText {
        width: parent.width
        visible: sheet.session
        role: "hint"
        wrapMode: Text.Wrap
        text: "Changes start the weather and the time of day again."
    }
}
