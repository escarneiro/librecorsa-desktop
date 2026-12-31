import QtQuick
import LibreCorsa.Native
import "ui"

// On a test day: how far it has got with the others' skill (the web's CalibrationChip.tsx). `calibration` is
// SceneControls'.
Rectangle {
    id: chip

    required property var calibration

    visible: calibration.text !== undefined
    width: content.width + 20
    height: 32
    radius: Theme.rowRadius
    color: Theme.alpha(Theme.void_, 0.84)
    border.width: 1
    border.color: Theme.white(0.1)

    Row {
        id: content

        anchors.centerIn: parent
        spacing: 10

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            tone: chip.calibration.tone ?? "neutral"
            variant: chip.calibration.solid === true ? "solid" : "soft"
            text: "Adaptive AI"
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            size: 13
            weight: 600
            text: chip.calibration.text ?? ""
        }
    }
}
