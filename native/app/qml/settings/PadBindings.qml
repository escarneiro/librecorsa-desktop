pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "rows.js" as Defs

// A gamepad's buttons and pedals (the web's ControllerButtonsCard): layouts for all of them, where the pedals are, and
// each action's button. A place is pressed, then the button, or for a pedal a stick's push.
Column {
    id: card

    required property QtObject bindings
    /// The right stick steers
    required property bool steersRight

    readonly property var texts: Defs.texts.padButtons
    readonly property var names: Defs.texts.padActions
    readonly property var pedalNames: Defs.texts.padPedals
    readonly property string family: bindings.family || Navigation.family
    readonly property var waiting: ["pad", "pedal"].includes(bindings.waiting.kind) ? bindings.waiting : null
    readonly property var notice: ["pad", "pedal"].includes(bindings.notice.kind) ? bindings.notice : null
    readonly property bool noGearUp: bindings.padButtons.shiftUp === -1
    readonly property bool noGearDown: bindings.padButtons.shiftDown === -1
    readonly property string gearHint: noGearUp && noGearDown ? texts.noGears : noGearUp ? texts.noGearUp : noGearDown ? texts.noGearDown : ""

    function nameOf(button) {
        const own = Defs.texts.padButtonNames[family][button];
        return own || Defs.texts.padButtonLabels[button] || "";
    }
    /// Where a pedal is
    function placeOf(source) {
        if (source.axis === undefined)
            return "";
        if (!source.axis)
            return nameOf(source.number);
        const way = source.number % 2 === 0 ? (source.sign < 0 ? "left" : "right") : source.sign < 0 ? "up" : "down";
        return `${source.number < 2 ? "Left" : "Right"} stick ${way}`;
    }
    /// A text of the web's that says a pedal its own way
    function withPedal(text, pedal) {
        return text.replace(/\{pedal, select,.*?\}\}/, pedal);
    }
    readonly property string statusText: {
        const said = notice;
        if (said) {
            switch (said.why) {
            case "pedal":
                return withPedal(bindings.pedalSet !== "triggers" ? texts.refused : steersRight ? texts.refusedTriggersLeft : texts.refusedTriggers,
                                 said.pedal).replace("{button}", nameOf(said.button));
            case "gear":
                return texts.gearForNeutral.replace("{button}", nameOf(said.button));
            case "steering":
                return steersRight ? texts.refusedSteerRight : texts.refusedSteerLeft;
            case "otherPedal":
                return withPedal(texts.refusedPedal, said.pedal);
            case "moved":
                return Defs.texts.keyBindings.moved.replace("{key}", nameOf(said.button)).replace("{action}", names[said.action]);
            }
        }
        if (waiting)
            return (waiting.kind === "pedal" ? texts.capturingPedal : texts.capturing).replace("{seconds}", "6");
        return texts.hint;
    }

    /// What came of a press: the line under the table may be out of sight
    signal said(string text)

    // Once the line has its words
    onNoticeChanged: if (notice) Qt.callLater(tell)
    function tell() {
        if (notice)
            said(statusText);
    }

    spacing: 4
    Component.onDestruction: if (waiting) bindings.cancel()

    SettingRow {
        label: card.texts.layout
        hint: card.gearHint !== "" ? card.gearHint : card.bindings.padLayout === "" ? card.texts.customLayout : ""
        stacked: true

        Flow {
            width: card.width
            spacing: 8

            Repeater {
                model: card.bindings.padLayouts

                OptionTile {
                    required property var modelData

                    objectName: "padLayout-" + modelData.id
                    width: (card.width - 16) / 3
                    title: modelData.label
                    description: {
                        const gears = `${card.nameOf(modelData.up)} / ${card.nameOf(modelData.down)} gears`;
                        return modelData.stick ? `${card.steersRight ? "Left" : "Right"} stick pedals, ${gears}` : `Trigger pedals, ${gears}`;
                    }
                    checked: card.bindings.padLayout === modelData.id
                    onSelected: card.bindings.choosePadLayout(modelData.id)
                }
            }
        }
    }
    SettingRow {
        label: card.texts.pedals
        hint: {
            const click = card.bindings.stickClick;
            return click.action ? card.texts.stickClick.replace("{button}", card.nameOf(click.button)).replace("{action}", card.names[click.action]) : "";
        }
        stacked: true

        Row {
            width: card.width
            spacing: 8

            Repeater {
                model: [
                    { id: "stick", title: card.steersRight ? card.texts.leftStick : card.texts.rightStick, detail: card.texts.rightStickDetail },
                    { id: "triggers", title: card.texts.triggers, detail: card.texts.triggersDetail }
                ]

                OptionTile {
                    required property var modelData

                    objectName: "pedalSet-" + modelData.id
                    width: (card.width - 8) / 2
                    title: modelData.title
                    description: modelData.detail.replace("{throttle}", card.nameOf(7)).replace("{brake}", card.nameOf(6))
                    checked: card.bindings.pedalSet === modelData.id
                    onSelected: card.bindings.choosePedalSet(modelData.id)
                }
            }
        }
    }

    Repeater {
        model: ["throttle", "brake", "clutch"]

        BindingRow {
            id: pedal

            required property string modelData

            objectName: "pedal-" + modelData
            width: card.width
            label: card.pedalNames[modelData]
            listening: card.waiting !== null && card.waiting.kind === "pedal" && card.waiting.action === modelData
            hint: modelData !== "clutch" ? "" : slot.bound ? card.texts.clutchHintSet : card.texts.clutchHintUnset

            BindingSlot {
                id: slot

                buttonWidth: 160
                text: card.placeOf(card.bindings.pedals[pedal.modelData])
                listening: pedal.listening
                askText: card.texts.moveOrPress
                // A car without a throttle goes nowhere
                clearable: pedal.modelData === "clutch"
                clearLabel: card.texts.remove
                onAsked: card.bindings.ask("pedal", pedal.modelData)
                onCleared: card.bindings.clearClutch()
            }
        }
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }

    BindingTable {
        id: table

        Repeater {
            model: card.bindings.padActions

            BindingRow {
                id: row

                required property string modelData

                objectName: "pad-" + modelData
                width: table.cell
                label: card.names[modelData]
                listening: card.waiting !== null && card.waiting.kind === "pad" && card.waiting.action === modelData

                BindingSlot {
                    text: card.nameOf(card.bindings.padButtons[row.modelData])
                    listening: row.listening
                    askText: card.texts.pressButton
                    clearLabel: card.texts.unbind.replace("{button}", text).replace("{action}", row.label)
                    onAsked: card.bindings.ask("pad", row.modelData)
                    onCleared: card.bindings.clearPadButton(row.modelData)
                }
            }
        }
    }

    BindingStatus {
        id: status

        width: parent.width
        tone: card.waiting ? "live" : card.notice ? "info" : "idle"
        text: card.statusText
    }
}
