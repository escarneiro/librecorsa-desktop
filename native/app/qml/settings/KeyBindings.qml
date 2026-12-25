pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "rows.js" as Defs

// Every key's action (the web's KeyboardStep): a layout for all of them, and each action's two keys. A place is
// pressed, then the new key; one that another action had is swapped with it.
Column {
    id: card

    /// ControlBindings
    required property QtObject bindings

    readonly property var texts: Defs.texts.keyBindings
    readonly property var names: Defs.texts.keyActions
    readonly property var waiting: bindings.waiting.kind === "key" ? bindings.waiting : null
    readonly property var notice: bindings.notice.kind === "key" ? bindings.notice : null
    readonly property var layouts: [
        // The in-car menu, which the web has on the keys that a layout leaves, comes later
        { id: "wasd", title: bindings.driveLetters, detail: "Leaves the arrows free" },
        { id: "arrows", title: texts.layoutArrows, detail: "Leaves " + bindings.driveLetters + " free" }
    ]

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

    SettingRow {
        label: card.texts.layout
        hint: card.bindings.keyLayout === "" ? card.texts.customLayout : ""
        stacked: true

        Row {
            width: card.width
            spacing: 8

            Repeater {
                model: card.layouts

                OptionTile {
                    required property var modelData

                    objectName: "keyLayout-" + modelData.id
                    width: (card.width - 8) / 2
                    title: modelData.title
                    description: modelData.detail
                    checked: card.bindings.keyLayout === modelData.id
                    // Keys of the player's own aren't thrown away unasked
                    onSelected: {
                        if (card.bindings.keyLayout !== "") {
                            card.bindings.chooseKeyLayout(modelData.id);
                            return;
                        }
                        ask.layout = modelData.id;
                        ask.title = card.texts.layoutConfirmTitle.replace("{layout}", modelData.title);
                        ask.open();
                    }
                }
            }
        }
    }

    BindingTable {
        id: table

        Repeater {
            model: card.bindings.keyActions

            BindingRow {
                id: row

                required property string modelData
                readonly property var keys: card.bindings.keys[modelData] || []

                objectName: "key-" + modelData
                width: table.cell
                label: card.names[modelData]
                listening: card.waiting !== null && card.waiting.action === modelData

                Column {
                    spacing: 6

                    Repeater {
                        // Two places in a row; a file may bring up to four keys
                        model: Math.ceil(Math.max(2, row.keys.length) / 2)

                        Row {
                            id: pair

                            required property int index

                            spacing: 6

                            Repeater {
                                model: 2

                                BindingSlot {
                                    required property int index
                                    readonly property int place: pair.index * 2 + index

                                    objectName: "place-" + place
                                    buttonWidth: 92
                                    // One empty place at most, and room where the other would be
                                    opacity: place <= row.keys.length ? 1 : 0
                                    enabled: place <= row.keys.length
                                    text: row.keys[place] || ""
                                    listening: row.listening && card.waiting.slot === place
                                    askText: card.texts.pressKey
                                    clearLabel: card.texts.unbind.replace("{key}", text).replace("{action}", row.label)
                                    onAsked: card.bindings.ask("key", row.modelData, place)
                                    onCleared: card.bindings.clearKey(row.modelData, place)
                                }
                            }
                        }
                    }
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
            if (said && said.why === "reserved")
                return card.texts.reserved.replace("{key}", said.key);
            if (said)
                return card.texts.moved.replace("{key}", said.key).replace("{action}", card.names[said.action]);
            return card.waiting ? card.texts.capturing.replace("{seconds}", "6") : card.texts.escPauses;
        }
    }

    ConfirmDialog {
        id: ask

        property string layout

        text: card.texts.layoutConfirmBody
        confirmLabel: card.texts.layoutConfirm
        icon: "controls"
        onConfirmed: card.bindings.chooseKeyLayout(layout)
    }
}
