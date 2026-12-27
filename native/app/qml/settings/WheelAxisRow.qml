import QtQuick
import "../ui"
import "rows.js" as Defs

// A part of the wheel: which axis it is, a button to calibrate it, and under it the calibration or what it says now
Column {
    id: axis

    required property QtObject bindings
    /// "steer", "throttle", "brake", "clutch" or "handbrake"
    required property string name
    property string label
    /// Said where there is none
    property string without: texts.notCalibrated
    property color colour: Theme.throttle

    readonly property var texts: Defs.texts.wheel
    readonly property var place: bindings.wheelAxes[name] || ({})
    readonly property bool bound: place.axis !== undefined
    readonly property bool calibrating: bindings.calibration.part === name
    readonly property var live: bindings.liveWheel[name]

    width: parent ? parent.width : 0
    spacing: 8

    onCalibratingChanged: {
        // The focus was on a button that is gone
        if (!calibrating && panel.item && panel.item.hasKeys)
            button.forceActiveFocus();
        panel.active = calibrating;
    }

    BindingRow {
        width: axis.width
        label: axis.label
        hint: !axis.bound ? axis.without
            : (axis.place.name === "" ? "Not plugged in, axis {axis}" : axis.texts.axisBound.replace("{device}", axis.place.name)).replace("{axis}", axis.place.axis)
        listening: axis.calibrating
        disabled: !axis.bindings.axesPlugged
        reason: axis.texts.needsWheel
        changed: axis.place.own === true
        onReset: axis.bindings.clearWheelAxis(axis.name)

        Button {
            id: button

            objectName: "calibrate"
            size: "sm"
            text: axis.calibrating ? axis.texts.calibrating : axis.place.own ? axis.texts.recalibrate : axis.texts.calibrate
            onClicked: axis.bindings.calibrate(axis.name)
        }
    }
    Loader {
        id: panel

        width: axis.width
        active: false
        visible: active
        sourceComponent: AxisCalibrator {
            bindings: axis.bindings
            part: axis.name
        }
    }
    Item {
        width: axis.width
        height: meter.height + 4
        visible: !axis.calibrating && axis.bound && axis.live !== undefined

        TrackMeter {
            id: meter

            objectName: "live"
            width: parent.width
            compact: true
            centred: axis.name === "steer"
            label: axis.name === "steer" ? axis.texts.steeringMeter : axis.label
            colour: axis.colour
            value: axis.live || 0
            detail: axis.name !== "steer" ? "" : Math.round(axis.bindings.liveWheel.degrees || 0) + "°"
        }
    }
}
