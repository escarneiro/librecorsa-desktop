import QtQuick
import LibreCorsa.Native
import "../ui"

// The settings this version keeps so far, in the web's settings file (the view, the speed's unit, force feedback),
// each kept as soon as it changes. The rest of the web's Settings screen is step 5.4.
Column {
    id: panel

    required property QtObject scene

    width: parent ? parent.width : 0
    spacing: 16

    Card {
        width: parent.width
        title: "Driving"

        SettingRow {
            width: parent.width
            label: "View"
            hint: "Where you watch the car from as it starts; C changes it while driving"
            disabled: !panel.scene.canCockpit
            reason: "This car has no driver's seat to watch from"

            Segmented {
                objectName: "viewSetting"
                Nav.entry: true
                value: panel.scene.seat === "cockpit" ? "cockpit" : "chase"
                options: [{ id: "chase", label: "Chase" }, { id: "cockpit", label: "Cockpit" }]
                onChosen: id => panel.scene.seat = id
            }
        }
        SettingRow {
            width: parent.width
            label: "Units"
            hint: "For the speed on the HUD and the circuit's length"

            Segmented {
                objectName: "unitSetting"
                value: panel.scene.speedUnit
                options: [{ id: "kmh", label: "km/h" }, { id: "mph", label: "mph" }]
                onChosen: id => panel.scene.speedUnit = id
            }
        }
        SettingRow {
            width: parent.width
            label: "Force feedback"
            hint: "On a wheel that has it: the car's pull at the rim"

            Toggle {
                objectName: "forceSetting"
                checked: panel.scene.forceFeedback
                onToggled: on => panel.scene.forceFeedback = on
            }
        }
    }

    UiText {
        width: parent.width
        role: "hint"
        size: 13
        wrapMode: Text.Wrap
        text: "The rest of the settings come in a later version."
    }
}
