import QtQuick
import LibreCorsa.Native
import "../ui"

// The pause menu's Race settings, in a race: its rules, which count from the next start, and that start
PauseScreen {
    id: screen

    required property QtObject scene
    property real lapMetres: 0

    signal restartAsked

    title: "Race settings"
    closeName: "raceSettingsClose"
    firstZone: "raceRules"
    prompts: [{ action: "move", label: "Move" }, { action: "select", label: "Select" }, { action: "back", label: "Back" }]

    RaceRules {
        Nav.zone: "raceRules"
        width: parent.width
        height: implicitHeight
        scene: screen.scene
        lapMetres: screen.lapMetres
    }
    Item {
        Nav.zone: "raceApply"
        width: parent.width
        height: 44

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            size: 14
            color: Theme.slate
            text: screen.scene.raceChanges ? "Your changes start with the race." : "This race runs with these settings."
        }
        Button {
            objectName: "raceSettingsApply"
            anchors.right: parent.right
            variant: screen.scene.raceChanges ? "primary" : "secondary"
            icon: "restart"
            text: screen.scene.raceChanges ? "Apply & restart race" : "Restart race"
            onClicked: screen.restartAsked()
        }
    }
}
