pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "ui"

// The seat (the web's SeatPanel.tsx): moves the cockpit or dash view of the car being driven and sets its field of view,
// kept for that car. The camera key or button held opens it and the car waits. The keys and the gamepad are read by
// SceneControls, as the pause menu's; the mouse has - and +. It stays see-through, so the view it moves shows behind it.
Item {
    id: panel

    required property QtObject scene
    readonly property var shift: scene.seatShift
    readonly property bool inches: scene.speedUnit === "mph"
    readonly property bool moved: ["up", "forwards", "right", "tilt", "wider"].some(k => shift[k] !== 0)
    // In the order that SceneControls has them
    readonly property var rows: [
        { key: "view", label: "View" },
        { key: "up", label: "Height", less: "Move down", more: "Move up" },
        { key: "forwards", label: "Forward", less: "Move back", more: "Move forward" },
        { key: "tilt", label: "Tilt", less: "Tilt down", more: "Tilt up" },
        { key: "wider", label: "FOV", less: "Narrower", more: "Wider" },
        { key: "right", label: "Side", less: "Move left", more: "Move right" }
    ]

    function textOf(key) {
        const v = shift[key];
        const signed = (x, text) => (x > 0 ? "+" : "\u2212") + text;
        if (key === "wider")
            return `${Math.round(shift.fieldOfView)}°`;
        if (key === "tilt")
            return v === 0 ? "0°" : signed(v, `${Math.abs(v).toFixed(1)}°`);
        const unit = inches ? "in" : "cm";
        const shown = inches ? v * 100 / 2.54 : v * 100;
        const text = inches ? Math.abs(shown).toFixed(1) : String(Math.abs(Math.round(shown)));
        return Number(text) === 0 ? `0 ${unit}` : signed(shown, `${text} ${unit}`);
    }

    // The keys are the scene's, not a button's that kept the focus
    onVisibleChanged: {
        if (visible)
            forceActiveFocus();
        else
            focus = false;
    }

    // - or +, which goes on while the mouse holds it
    component HoldButton: IconButton {
        id: hold

        signal stepped

        size: "sm"
        variant: "secondary"
        activeFocusOnTab: false

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onPressed: {
                hold.stepped();
                again.interval = 300;
                again.restart();
            }
            onReleased: again.stop()
            onExited: again.stop()
            onCanceled: again.stop()
        }
        Timer {
            id: again

            repeat: true
            onTriggered: {
                hold.stepped();
                interval = 60;
            }
        }
        onVisibleChanged: again.stop()
    }

    Item {
        id: box

        x: 20
        anchors.verticalCenter: parent.verticalCenter
        width: 340
        height: column.height + 28
        // On a low window the whole of it still shows
        scale: Math.min(1, (panel.height - 24) / height)
        transformOrigin: Item.Left

        BoxShadow {
            anchors.fill: parent
            radius: Theme.cardRadius
            offsetY: 8
            blur: 24
            colour: Qt.rgba(0, 0, 0, 0.5)
        }
        GlassArea {
            anchors.fill: parent
            radius: Theme.cardRadius
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.cardRadius
            color: Theme.alpha(Theme.void_, 0.84)
            border.width: 1
            border.color: Theme.white(0.1)
        }
        // A click on it isn't the scene's
        MouseArea {
            anchors.fill: parent
        }

        Column {
            id: column

            x: 14
            y: 14
            width: parent.width - 28
            spacing: 10

            Column {
                x: 4
                width: parent.width - 8
                spacing: 2

                UiText {
                    role: "h3"
                    color: Theme.chalk
                    text: "Seat and camera"
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    color: Theme.fog
                    elide: Text.ElideRight
                    text: (panel.scene.content.car || {}).title || ""
                }
            }

            Column {
                width: parent.width
                spacing: 4

                Repeater {
                    model: panel.rows

                    Item {
                        id: row

                        required property int index
                        required property var modelData
                        readonly property bool active: panel.scene.seatRow === index
                        readonly property bool moved: modelData.key !== "view" && panel.shift[modelData.key] !== 0

                        objectName: "seatRow-" + modelData.key
                        width: parent ? parent.width : 0
                        height: 44

                        // The cursor, as a setting's row has it
                        Ring {
                            partRadius: Theme.rowRadius
                            offset: 1
                            thickness: 2
                            colour: Theme.volt
                            visible: row.active
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.rowRadius
                            color: row.active ? Theme.alpha(Theme.volt, 0.06) : Theme.alpha(Theme.void_, 0.3)
                        }
                        MouseArea {
                            anchors.fill: parent
                            onPressed: panel.scene.seatRow = row.index
                        }
                        UiText {
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            role: "body"
                            size: 13
                            weight: 600
                            color: row.active ? Theme.chalk : Theme.fog
                            text: row.modelData.label
                        }

                        // Cockpit or dash
                        Rectangle {
                            x: 80
                            width: parent.width - x - 8
                            height: 40
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.modelData.key === "view"
                            radius: Theme.rowRadius
                            color: Theme.alpha(Theme.void_, 0.8)
                            border.width: 1
                            border.color: Theme.line

                            Row {
                                anchors.fill: parent
                                anchors.margins: 4
                                spacing: 4

                                Repeater {
                                    model: [{ id: "cockpit", label: "Cockpit" }, { id: "dash", label: "Dash" }]

                                    Item {
                                        id: view

                                        required property var modelData

                                        width: (parent.width - 4) / 2
                                        height: parent.height

                                        PillFace {
                                            id: pill

                                            radius: Theme.nubRadius
                                            chosen: panel.scene.seat === view.modelData.id
                                            hovered: over.containsMouse
                                        }
                                        UiText {
                                            anchors.centerIn: parent
                                            role: "body"
                                            size: 13
                                            weight: 600
                                            color: pill.ink
                                            text: view.modelData.label
                                        }
                                        MouseArea {
                                            id: over

                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                panel.scene.seatRow = row.index;
                                                panel.scene.seat = view.modelData.id;
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        HoldButton {
                            x: 80
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.modelData.key !== "view"
                            icon: "remove"
                            label: row.modelData.less || ""
                            onStepped: {
                                panel.scene.seatRow = row.index;
                                panel.scene.stepSeat(row.index, -1);
                            }
                        }
                        // Moved off the car's own seat it has the reset mark, and a press puts the row back
                        Item {
                            x: 124
                            width: parent.width - x - 52
                            height: parent.height
                            visible: row.modelData.key !== "view"

                            Row {
                                anchors.centerIn: parent
                                spacing: 6

                                UiText {
                                    anchors.verticalCenter: parent.verticalCenter
                                    role: "data"
                                    size: 15
                                    color: row.moved ? Theme.chalk : Theme.slate
                                    text: row.modelData.key === "view" ? "" : panel.textOf(row.modelData.key)
                                }
                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "reset"
                                    size: 12
                                    colour: Theme.fog
                                    visible: row.moved
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: row.moved
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    panel.scene.seatRow = row.index;
                                    panel.scene.resetSeatRow(row.index);
                                }
                            }
                        }
                        HoldButton {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.modelData.key !== "view"
                            icon: "add"
                            label: row.modelData.more || ""
                            onStepped: {
                                panel.scene.seatRow = row.index;
                                panel.scene.stepSeat(row.index, 1);
                            }
                        }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 8

                Button {
                    width: (parent.width - 8) / 2
                    size: "sm"
                    variant: "ghost"
                    activeFocusOnTab: false
                    enabled: panel.moved
                    text: "Reset view"
                    onClicked: panel.scene.resetSeat()
                }
                Button {
                    width: (parent.width - 8) / 2
                    size: "sm"
                    variant: "primary"
                    activeFocusOnTab: false
                    text: "Done"
                    onClicked: panel.scene.closeSeatPanel()
                }
            }

            PromptBar {
                x: 4
                width: parent.width - 8
                prompts: [
                    { action: "move", label: "Row", key: "↑ ↓", pad: "dpad-vertical" },
                    { action: "adjust", label: "Change" },
                    { action: "select", label: "Reset row" },
                    { action: "start", label: "Reset view", key: "R", pad: "x" },
                    { action: "back", label: "Done", key: ["Esc"].concat(panel.scene.bindings.keys.camera.slice(0, 1)).join(" / ") }
                ]
            }
            UiText {
                x: 4
                role: "hint"
                color: Theme.fog
                text: "Saved per car"
            }
        }
    }
}
