import QtQuick
import QtQuick.Controls.Basic

// Laid over the 3D scene. Where nothing here takes a click or a key, the scene gets it.
Item {
    id: root

    // SceneControls (scene_controls.hpp)
    required property QtObject scene

    Rectangle {
        x: 24
        y: 24
        width: column.width + 32
        height: column.height + 32
        radius: 8
        color: "#b0101820"

        Column {
            id: column
            x: 16
            y: 16
            spacing: 12

            Text {
                color: "white"
                font.pixelSize: 18
                text: root.scene.status
            }
            Button {
                objectName: "spinButton"
                focus: true
                text: root.scene.spinning ? "Stop" : "Spin"
                onClicked: root.scene.spinning = !root.scene.spinning
            }
            Text {
                color: "#c0c8d0"
                font.pixelSize: 13
                text: "Drag the scene, or turn it with the left and right arrow keys"
            }
        }
    }
}
