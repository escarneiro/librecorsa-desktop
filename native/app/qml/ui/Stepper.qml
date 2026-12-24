pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// A 40 px pill with minus and plus and the value between (the web's Stepper), for small whole numbers. Left and right
// step it; a button held repeats after 400 ms, every 90 ms.
Item {
    id: stepper

    property int value: 0
    property int from: 0
    property int to: 10
    property int step: 1
    /// Writes the value instead: function (value) returning text
    property var format
    property bool disabled: false
    property bool inRow: false
    property bool forceCursor: false

    signal moved(int value)

    function textOf(v) {
        return format ? format(v) : String(v);
    }
    function set(next) {
        if (disabled)
            return;
        const clamped = Math.min(to, Math.max(from, next));
        if (clamped !== value) {
            UiSounds.cue("tick", stepper, (clamped - from) / ((to - from) || 1));
            moved(clamped);
        }
    }

    implicitWidth: row.width + 8
    implicitHeight: 40
    activeFocusOnTab: true
    opacity: disabled ? 0.4 : 1

    Keys.onLeftPressed: set(value - step)
    Keys.onRightPressed: set(value + step)

    Ring {
        partRadius: 20
        offset: 2
        thickness: 2
        colour: Theme.volt
        visible: (stepper.forceCursor || (stepper.activeFocus && Navigation.focusShown)) && !stepper.inRow
    }
    Rectangle {
        anchors.fill: parent
        radius: 20
        color: Theme.void_
        border.width: 1
        border.color: Theme.line
    }

    TextMetrics {
        id: ch

        font.family: Theme.mono
        font.pixelSize: 15
        font.weight: 700
        text: "0"
    }

    Row {
        id: row

        x: 4
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        Repeater {
            model: [-1, 0, 1]

            Item {
                id: part

                required property int modelData

                width: modelData === 0 ? Math.max(Math.max(2, Math.max(stepper.textOf(stepper.from).length, stepper.textOf(stepper.to).length)) + 1, 0) * ch.advanceWidth : 32
                height: 32

                UiText {
                    anchors.centerIn: parent
                    visible: part.modelData === 0
                    role: "data"
                    size: 15
                    color: Theme.chalk
                    text: stepper.textOf(stepper.value)
                }

                // A step button
                Item {
                    id: button

                    readonly property bool off: stepper.disabled || (part.modelData < 0 ? stepper.value <= stepper.from : stepper.value >= stepper.to)

                    anchors.fill: parent
                    visible: part.modelData !== 0
                    opacity: off ? 0.3 : 1

                    Rectangle {
                        anchors.fill: parent
                        radius: 16
                        color: press.pressed && !button.off ? Theme.titanium : press.containsMouse && !button.off ? Theme.white(0.06) : "transparent"
                    }
                    Icon {
                        anchors.centerIn: parent
                        name: part.modelData < 0 ? "remove" : "add"
                        size: 16
                        colour: press.containsMouse && !button.off ? Theme.chalk : Theme.fog
                    }
                    Timer {
                        id: hold

                        interval: 400
                        repeat: true
                        onTriggered: {
                            interval = 90;
                            stepper.set(stepper.value + part.modelData * stepper.step);
                            if (button.off)
                                stop();
                        }
                    }
                    MouseArea {
                        id: press

                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        cursorShape: button.off ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                        onPressed: {
                            stepper.forceActiveFocus();
                            if (button.off)
                                UiSounds.cue("refuse", stepper);
                            stepper.set(stepper.value + part.modelData * stepper.step);
                            hold.interval = 400;
                            hold.start();
                        }
                        onReleased: hold.stop()
                        onCanceled: hold.stop()
                        onExited: hold.stop()
                    }
                }
            }
        }
    }
}
