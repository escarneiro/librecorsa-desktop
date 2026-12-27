import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Setting rows"
    caption: "Every setting is one row: label, hint, control on the right, the whole row ringed when its control has the cursor. A cyan dot and a reset button show a changed value. A disabled row stays reachable and says why."

    property bool radar: true
    property bool trace: false
    property real hud: 115
    property string quality: "high"
    property int laps: 5
    property string camera: "cockpit"
    property bool demoToggle: true
    property real demoRange: 100
    property real demoTune: 60
    property real demoPsi: 23.5
    property string demoAssists: "tcabs"

    KitScene {
        width: parent.width

        Row {
            id: cards

            width: parent.width
            spacing: 12

            Card {
                id: rowStates

                width: (cards.width - cards.spacing) / 2
                height: Math.max(implicitHeight, every.implicitHeight)
                title: "Row states"

                SettingRow {
                    label: "Proximity radar"
                    hint: "Fades in when a car is alongside or within 25 m"
                    Toggle {
                        checked: group.radar
                        onToggled: on => group.radar = on
                    }
                }
                SettingRow {
                    label: "Input trace"
                    hint: "Cursor forced on this row"
                    forceCursor: true
                    Toggle {
                        checked: group.trace
                        onToggled: on => group.trace = on
                    }
                }
                SettingRow {
                    label: "HUD size"
                    hint: "Each corner group scales about its own corner"
                    changed: group.hud !== 100
                    resettable: true
                    resetLabel: "Reset HUD size to 100%"
                    onReset: group.hud = 100
                    Slider {
                        value: group.hud
                        from: 75
                        to: 150
                        step: 5
                        unit: "%"
                        defaultValue: 100
                        onMoved: v => group.hud = v
                    }
                }
                SettingRow {
                    label: "Field of view"
                    hint: "Cursor forced on a slider row"
                    forceCursor: true
                    Slider {
                        value: 75
                        from: 40
                        to: 110
                        format: v => v + "°"
                        defaultValue: 75
                    }
                }
                SettingRow {
                    label: "Impulse-trigger rumble"
                    disabled: true
                    reason: "Turn on Gamepad rumble first"
                    Toggle {
                        checked: false
                    }
                }
                SettingRow {
                    label: "Render resolution"
                    disabled: true
                    reason: "Set by the VR headset while in VR"
                    Slider {
                        value: 100
                        from: 50
                        to: 150
                        step: 5
                        unit: "%"
                    }
                }
            }
            Card {
                id: every

                width: (cards.width - cards.spacing) / 2
                height: Math.max(implicitHeight, rowStates.implicitHeight)
                title: "Every control in a row"

                SettingRow {
                    label: "Graphics quality"
                    hint: "Low drops shadows and bloom"
                    Segmented {
                        value: group.quality
                        options: [{ id: "low", label: "Low" }, { id: "medium", label: "Medium" }, { id: "high", label: "High" }]
                        onChosen: id => group.quality = id
                    }
                }
                SettingRow {
                    label: "Laps"
                    hint: "Stepper: small whole numbers"
                    Stepper {
                        value: group.laps
                        from: 1
                        to: 50
                        onMoved: v => group.laps = v
                    }
                }
                SettingRow {
                    label: "Starting camera"
                    hint: "Select: more than five options, or long ones"
                    Select {
                        value: group.camera
                        options: [
                            { id: "cockpit", label: "Cockpit" },
                            { id: "bonnet", label: "Bonnet" },
                            { id: "chase", label: "Chase", detail: "Behind the car" },
                            { id: "far", label: "Chase far" },
                            { id: "tv", label: "TV cameras", detail: "Trackside, cuts as you pass" },
                            { id: "heli", label: "Helicopter" }
                        ]
                        onChosen: id => group.camera = id
                    }
                }
                SettingRow {
                    label: "Key bindings"
                    hint: "A destructive action sits in a row as a danger button"
                    Button {
                        variant: "danger"
                        size: "sm"
                        text: "Reset"
                    }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 4

        SettingRow {
            label: "Proximity radar"
            hint: "Fades in when a car is alongside or within 25 m"
            Toggle {
                checked: group.demoToggle
                onToggled: on => group.demoToggle = on
            }
        }
        SettingRow {
            label: "Render resolution"
            hint: "Lower is faster"
            Slider {
                value: group.demoRange
                from: 50
                to: 150
                step: 5
                unit: "%"
                defaultValue: 100
                onMoved: v => group.demoRange = v
            }
        }
        SettingRow {
            label: "Steering speed"
            hint: "How fast the wheel turns"
            Slider {
                value: group.demoTune
                from: 0
                to: 100
                step: 5
                unit: "%"
                onMoved: v => group.demoTune = v
            }
        }
        SettingRow {
            label: "Front left"
            Slider {
                value: group.demoPsi
                from: 18
                to: 30
                step: 0.5
                format: v => v.toFixed(1) + " psi"
                onMoved: v => group.demoPsi = v
            }
        }
        SettingRow {
            label: "Assists"
            Segmented {
                value: group.demoAssists
                options: [{ id: "off", label: "Off" }, { id: "tcabs", label: "TC + ABS" }, { id: "full", label: "Full" }]
                onChosen: id => group.demoAssists = id
            }
        }
    }
}
