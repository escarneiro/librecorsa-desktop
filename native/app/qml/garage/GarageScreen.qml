import QtQuick
import "../ui"
import "texts.js" as Texts

// The pause menu's Garage (the web's pause menu Garage panel): the Garage over the paused car, its changes on the car
// at once. B / Esc closes it (from a row, onto the pages first).
PauseScreen {
    id: screen

    required property QtObject scene
    property string className
    property string classColour
    property var qualityBadges: ({})

    /// The assists row's Settings
    signal settingsAsked

    title: Texts.texts.title
    closeName: "garageClose"
    firstZone: "garage-pages"
    prompts: [{ action: "move", label: "Move" }, { action: "adjust", label: "Change" }, { action: "back", label: "Back" }]

    GarageSheet {
        objectName: "garageSheet"
        width: parent.width
        scene: screen.scene
        car: screen.scene.content.car || ({})
        className: screen.className
        classColour: screen.classColour
        qualityBadges: screen.qualityBadges
        // The car stays while paused: choosing another is the title screen's
        canChangeCar: false
        onOpenSettings: screen.settingsAsked()
    }
}
