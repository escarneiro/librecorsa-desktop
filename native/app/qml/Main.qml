import QtQuick
import QtQuick.Controls.Basic

// Laid over the 3D scene. Where nothing here takes a click or a key, the scene gets it.
Item {
    id: root

    // SceneControls (scene_controls.hpp)
    required property QtObject scene
    // InputStatus (input_status.hpp)
    required property QtObject input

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
            Text {
                color: "white"
                font.pixelSize: 14
                textFormat: Text.PlainText
                text: root.input.devices.length > 0 ? root.input.devices.join("\n") : "No wheel or gamepad plugged in"
            }
            Repeater {
                model: root.input.barNames

                Row {
                    id: bar
                    required property int index
                    required property string modelData
                    readonly property bool centred: root.input.barCentred[index] ?? false
                    readonly property real value: root.input.barValues[index] ?? 0
                    spacing: 8

                    Text {
                        width: 64
                        color: "#c0c8d0"
                        font.pixelSize: 13
                        text: bar.modelData
                    }
                    Rectangle {
                        width: 260
                        height: 14
                        anchors.verticalCenter: parent.verticalCenter
                        color: "#40ffffff"

                        Rectangle {
                            readonly property real origin: bar.centred ? parent.width / 2 : 0
                            readonly property real reach: bar.value * (parent.width - origin)
                            x: origin + Math.min(0, reach)
                            width: Math.abs(reach)
                            height: parent.height
                            color: "#3fa7ff"
                        }
                    }
                    Text {
                        color: "#c0c8d0"
                        font.pixelSize: 13
                        text: (bar.value * 100).toFixed(0) + " %"
                    }
                }
            }
            Text {
                visible: root.input.barNames.length > 0
                color: "#c0c8d0"
                font.pixelSize: 13
                text: "Buttons pressed:" + (root.input.buttons || " none")
            }
        }
    }
}
