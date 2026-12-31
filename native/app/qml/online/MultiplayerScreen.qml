import QtQuick
import LibreCorsa.Native
import "../ui"

// The pause menu's Multiplayer: the room and who is in it, over the paused car
PauseScreen {
    id: screen

    required property QtObject scene

    signal profileAsked

    title: "Multiplayer"
    closeName: "multiplayerClose"
    firstZone: "room"
    prompts: [{ action: "move", label: "Move" }, { action: "select", label: "Select" }, { action: "back", label: "Back" }]

    RoomPage {
        Nav.zone: "room"
        width: parent.width
        height: implicitHeight
        visible: screen.visible
        scene: screen.scene
        onProfileAsked: screen.profileAsked()
    }
}
