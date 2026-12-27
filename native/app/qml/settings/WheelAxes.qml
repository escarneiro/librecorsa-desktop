import QtQuick
import "../ui"
import "rows.js" as Defs

// Calibrating a wheel (the web's WheelStep): its rim, with all of them in one go, or its pedals and a handbrake's lever
Column {
    id: card

    required property QtObject bindings
    /// The pedals' card, not the wheel's
    property bool pedals: false

    readonly property var texts: Defs.texts.wheel
    readonly property var names: Defs.texts.pedals

    spacing: 4
    Component.onDestruction: if (bindings.calibration.part) bindings.cancel()

    BindingRow {
        objectName: "axes-all"
        visible: !card.pedals
        width: card.width
        label: card.texts.allAxes
        hint: card.texts.allAxesHint
        disabled: !card.bindings.axesPlugged
        reason: card.texts.needsWheel

        Button {
            objectName: "calibrate"
            size: "sm"
            text: card.bindings.calibration.all === true ? card.texts.calibrating : card.texts.calibrateAll
            onClicked: card.bindings.calibration.all === true ? card.bindings.cancel() : card.bindings.calibrate("steer", true)
        }
    }
    WheelAxisRow {
        objectName: "axis-steer"
        visible: !card.pedals
        bindings: card.bindings
        name: "steer"
        label: card.texts.steering
        colour: Theme.info
    }
    Repeater {
        model: card.pedals ? ["throttle", "brake", "clutch", "handbrake"] : []

        WheelAxisRow {
            required property string modelData

            objectName: "axis-" + modelData
            bindings: card.bindings
            name: modelData
            label: card.names[modelData]
            without: card.names[modelData + "Optional"] || card.texts.notCalibrated
            colour: modelData === "throttle" ? Theme.throttle : modelData === "clutch" ? Theme.azure : Theme.brake
        }
    }
}
