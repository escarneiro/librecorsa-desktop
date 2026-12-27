pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The weather, the hour and the grip on the circuit (the web's ConditionsPanel): what a drive starts in, what the weather
// is to bring, and how fast time passes; over the paused car, also what it is like there now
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
    readonly property var grips: [
        { id: "green", label: "Green", detail: "Freshly washed tarmac, minimal rubber" },
        { id: "light", label: "Light", detail: "Early weekend rubber buildup" },
        { id: "medium", label: "Medium", detail: "Moderate rubbered-in groove" },
        { id: "natural", label: "Natural", detail: "Standard race-ready rubber groove" },
        { id: "heavy", label: "Heavy", detail: "Well-rubbered endurance racing line" },
        { id: "saturated", label: "Saturated", detail: "Fully saturated dark rubber groove" }
    ]
    readonly property var gripPaces: [0, 0.5, 1, 2, 5]
    readonly property var realisms: [
        { id: "casual", label: "Casual", detail: "No tyre wear, forgiving tyre temperatures, milder rain" },
        { id: "standard", label: "Standard", detail: "Tyre wear on, gentler tyre temperatures, slightly reduced rain" },
        { id: "full", label: "Full", detail: "Complete tyre and wet-weather model, cold tyres and brakes out of the garage" }
    ]
    function detailOf(list, id) {
        return (list.find(entry => entry.id === id) ?? { detail: "" }).detail;
    }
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
                    // The player's own forecast takes the place of all of them
                    checked: sheet.scene.weather === modelData.id && !sheet.scene.ownForecast
                    onSelected: sheet.scene.chooseWeather(modelData.id)
                }
            }
        }
        Disclosure {
            objectName: "forecast"
            width: parent.width
            moreLabel: "Show forecast"
            lessLabel: "Hide forecast"

            Row {
                id: moments

                readonly property var nodes: sheet.scene.forecast
                readonly property real cell: (width - (nodes.length - 1) * spacing) / Math.max(1, nodes.length)

                width: parent.width
                topPadding: 4
                spacing: 6

                Repeater {
                    model: moments.nodes.length

                    Well {
                        id: moment

                        required property int index
                        readonly property var node: moments.nodes[index]
                        readonly property int last: moments.nodes.length - 1

                        width: moments.cell
                        height: 84

                        Column {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            spacing: 2

                            component Word: UiText {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                            }

                            Word {
                                role: "hint"
                                text: moment.index === 0 ? "Start" : moment.index === moment.last ? "Finish" : Math.round(100 * moment.index / moment.last) + "%"
                            }
                            Word {
                                objectName: "forecastSky" + moment.index
                                size: 12
                                weight: 600
                                text: moment.node.sky
                            }
                            Word {
                                role: "mono"
                                size: 11
                                color: Theme.fog
                                text: moment.node.rain > 0 ? Math.round(moment.node.rain) + "% rain" : sheet.warmth(moment.node.air)
                            }
                        }
                    }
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
        title: "Track"

        SettingRow {
            objectName: "row-grip"
            label: "Grip"
            hint: sheet.detailOf(sheet.grips, sheet.scene.settingValues["conditions.surfacePreset"])

            Select {
                objectName: "control-grip"
                value: sheet.scene.settingValues["conditions.surfacePreset"]
                options: sheet.grips
                onChosen: id => sheet.scene.setSettings({ "conditions.surfacePreset": id })
            }
        }
        SettingRow {
            objectName: "row-gripPace"
            label: "Grip evolution"

            Segmented {
                objectName: "control-gripPace"
                value: String(sheet.scene.settingValues["conditions.surfaceTimeScale"])
                options: sheet.gripPaces.map(pace => ({ id: String(pace), label: pace === 0 ? "Static" : pace + "x" }))
                onChosen: id => sheet.scene.setSettings({ "conditions.surfaceTimeScale": Number(id) })
            }
        }
        SettingRow {
            objectName: "row-realism"
            label: "Simulation realism"
            hint: sheet.detailOf(sheet.realisms, sheet.scene.settingValues["realism"])

            Segmented {
                objectName: "control-realism"
                value: sheet.scene.settingValues["realism"]
                options: sheet.realisms
                onChosen: id => sheet.scene.setSettings({ "realism": id })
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
        text: "Changes reset current weather and track grip."
    }
}
