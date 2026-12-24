import QtQuick
import "../ui"

// The pause menu's Conditions (the web's pause menu Conditions panel): over the paused car, its changes on the circuit
// at once
PauseScreen {
    id: screen

    required property QtObject scene

    title: "Conditions"
    closeName: "conditionsClose"
    firstZone: "conditions"
    prompts: [{ action: "move", label: "Move" }, { action: "select", label: "Select" }, { action: "back", label: "Back" }]

    ConditionsSheet {
        width: parent.width
        scene: screen.scene
        session: true
    }
}
