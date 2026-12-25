pragma ComponentBehavior: Bound

import QtQuick
import "../ui"
import "rows.js" as Defs

// The buttons of a wheel and of what is plugged in beside it: button boxes, shifters, a handbrake (the wheel half of
// the web's WheelStep). A place is pressed, then the button on whichever device; the handbrake's lever is pulled.
Column {
    id: card

    required property QtObject bindings

    readonly property var texts: Defs.texts.wheelButtons
    readonly property var names: Defs.texts.padActions
    readonly property var waiting: ["wheel", "lever"].includes(bindings.waiting.kind) ? bindings.waiting : null
    readonly property var notice: bindings.notice.kind === "wheel" ? bindings.notice : null

    function nameOf(bound) {
        if (bound.button === undefined)
            return "";
        return bound.button >= 0 ? texts.bound.replace("{button}", bound.button) : texts.boundHat.replace("{dir}", bound.direction);
    }

    /// What came of a press: the line under the table may be out of sight
    signal said(string text)

    // Once the line has its words
    onNoticeChanged: if (notice) Qt.callLater(tell)
    function tell() {
        if (notice)
            said(status.text);
    }

    spacing: 4
    Component.onDestruction: if (waiting) bindings.cancel()

    BindingRow {
        id: leverRow

        readonly property var lever: card.bindings.lever

        objectName: "lever"
        width: card.width
        label: "Handbrake lever"
        hint: listening ? "Pull it all the way, then let it go" : lever.other || "Optional: one that moves an axis. A handbrake button goes below."
        listening: card.waiting !== null && card.waiting.kind === "lever"

        BindingSlot {
            text: leverRow.lever.axis === undefined ? "" : "Axis " + leverRow.lever.axis
            listening: leverRow.listening
            askText: "Pull the lever"
            clearLabel: "Take the handbrake lever away"
            onAsked: card.bindings.ask("lever", "")
            onCleared: card.bindings.clearLever()
        }
    }

    BindingTable {
        id: table

        Repeater {
            model: card.bindings.padActions

            BindingRow {
                id: row

                required property string modelData
                readonly property var bound: card.bindings.wheelButtons[modelData]

                objectName: "wheel-" + modelData
                width: table.cell
                label: card.names[modelData]
                hint: bound.other || (modelData === "neutral" && listening ? card.texts.neutralPaddles : "")
                listening: card.waiting !== null && card.waiting.kind === "wheel" && card.waiting.action === modelData

                BindingSlot {
                    text: card.nameOf(row.bound)
                    listening: row.listening
                    askText: card.texts.pressButton
                    clearLabel: (row.bound.button >= 0 ? card.texts.unbind.replace("{button}", row.bound.button)
                                                       : card.texts.unbindHat.replace("{dir}", row.bound.direction)).replace("{action}", row.label)
                    onAsked: card.bindings.ask("wheel", row.modelData)
                    onCleared: card.bindings.clearWheelButton(row.modelData)
                }
            }
        }
    }

    BindingStatus {
        id: status

        width: parent.width
        tone: card.waiting ? "live" : card.notice ? "info" : "idle"
        text: {
            const said = card.notice;
            if (said && said.why === "gear")
                return card.texts.paddleForNeutral;
            if (said)
                return (said.bound.button >= 0 ? card.texts.moved.replace("{button}", said.bound.button)
                                               : card.texts.movedHat.replace("{dir}", said.bound.direction)).replace("{action}", card.names[said.action]);
            if (card.waiting && card.waiting.kind === "lever")
                return "Pull the lever all the way, then let it go (Esc to cancel, times out in 6 s)";
            return card.waiting ? card.texts.capturing.replace("{seconds}", "6") : "Select a slot, then press a button on the wheel or on another device.";
        }
    }
}
