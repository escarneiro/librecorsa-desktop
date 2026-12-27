import QtQuick
import "../ui"
import "rows.js" as Defs

// Finding a part of the wheel by moving it (the web's AxisCalibrator): let go and Continue, then move it as asked. A
// pedal is saved once it is let go, or by Save; the rim once it is held to the left.
Rectangle {
    id: panel

    required property QtObject bindings
    required property string part

    readonly property var texts: Defs.texts.calibration
    readonly property string stage: bindings.calibration.stage || "rest"
    readonly property bool resting: stage === "rest"
    readonly property bool savable: stage === "locked" && part !== "steer"
    /// The keys are for its buttons
    readonly property bool hasKeys: go.activeFocus || save.activeFocus || stop.activeFocus

    function takeFocus() {
        (resting ? go : savable ? save : stop).forceActiveFocus();
    }

    width: parent ? parent.width : 0
    height: body.height + 28
    radius: Theme.rowRadius
    color: Theme.alpha(Theme.info, 0.08)
    border.width: 1
    border.color: Theme.alpha(Theme.info, 0.5)

    Component.onCompleted: Qt.callLater(takeFocus)
    // The button that had the keys goes with the stage, once the others show
    onStageChanged: Qt.callLater(takeFocus)

    Column {
        id: body

        x: 14
        y: 14
        width: parent.width - 28
        spacing: 10

        UiText {
            objectName: "prompt"
            width: parent.width
            role: "rowLabel"
            wrapMode: Text.Wrap
            text: panel.texts[panel.part][panel.resting ? "rest" : "act"]
        }
        Rectangle {
            width: parent.width
            height: 6
            radius: 3
            color: Theme.void_
            visible: !panel.resting

            Rectangle {
                objectName: "moved"
                width: parent.width * panel.bindings.calibrationMeter
                height: parent.height
                radius: 3
                color: Theme.info
            }
        }
        Row {
            spacing: 8

            Button {
                id: go

                objectName: "continue"
                visible: panel.resting
                size: "sm"
                variant: "primary"
                text: panel.texts.continue
                onClicked: panel.bindings.proceed()
            }
            Button {
                id: save

                objectName: "save"
                visible: panel.savable
                size: "sm"
                variant: "primary"
                text: panel.texts.save
                onClicked: panel.bindings.saveCalibration()
            }
            Button {
                id: stop

                objectName: "cancel"
                size: "sm"
                text: panel.texts.cancel
                onClicked: panel.bindings.cancel()
            }
        }
    }
}
