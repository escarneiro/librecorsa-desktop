pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Prompts"
    caption: "Monochrome caps 22 px high, so a prompt bar is one even row whatever the input: chalk on void with the keyline hairline. Arrow keys are drawn. No maker's logo and no brand colours."

    readonly property var families: [
        { family: "xbox", title: "Xbox layout", caption: "Letters on the face buttons, LB RB LT RT, Menu and View." },
        { family: "playstation", title: "PlayStation layout", caption: "Cross, circle, square and triangle as plain strokes; L1 R1 L2 R2; Options and Create." },
        { family: "generic", title: "Any other pad", caption: "Face buttons by position, the pressed one filled; Xbox shoulder names; Start and Select." }
    ]
    readonly property var padRows: [
        { title: "Face", buttons: ["a", "b", "x", "y"] },
        { title: "Shoulders and triggers", buttons: ["lb", "rb", "lt", "rt"] },
        { title: "Left stick", buttons: ["ls", "l3", "ls-up", "ls-down", "ls-left", "ls-right", "ls-horizontal", "ls-vertical"] },
        { title: "Right stick", buttons: ["rs", "r3", "rs-up", "rs-down", "rs-left", "rs-right", "rs-horizontal", "rs-vertical"] },
        { title: "D-pad", buttons: ["dpad", "dpad-up", "dpad-down", "dpad-left", "dpad-right", "dpad-horizontal", "dpad-vertical"] },
        { title: "System", buttons: ["menu", "view", "touchpad"] }
    ]
    readonly property var bar: [
        { action: "move", label: "Move" }, { action: "select", label: "Select" }, { action: "adjust", label: "Change" },
        { action: "tabs", label: "Next tab" }, { action: "back", label: "Back" }
    ]

    Row {
        id: pads

        width: parent.width
        spacing: 12

        Repeater {
            id: padPanels

            model: group.families

            KitPanel {
                id: pad

                required property var modelData
                required property int index

                width: (pads.width - 2 * pads.spacing) / 3
                height: {
                    let most = implicitHeight;
                    for (let i = 0; i < padPanels.count; i++)
                        if (padPanels.itemAt(i))
                            most = Math.max(most, padPanels.itemAt(i).implicitHeight);
                    return most;
                }
                title: modelData.title
                caption: modelData.caption

                Column {
                    width: parent.width
                    spacing: 16

                    Repeater {
                        model: group.padRows

                        Item {
                            id: padRow

                            required property var modelData

                            width: parent.width
                            height: Math.max(rowName.height, glyphs.height)

                            UiText {
                                id: rowName

                                anchors.verticalCenter: parent.verticalCenter
                                width: 104
                                role: "hint"
                                text: padRow.modelData.title
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                id: glyphs

                                x: 104 + 12
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - x
                                spacing: 8

                                Repeater {
                                    model: padRow.modelData.buttons.filter(b => b !== "touchpad" || pad.modelData.family === "playstation")

                                    PadGlyph {
                                        required property string modelData

                                        button: modelData
                                        family: pad.modelData.family
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    KitPanel {
        width: parent.width
        title: "Keyboard and wheel"
        caption: "One cap per key. Inside a volt button the cap turns ink. Wheel buttons go by number."

        Row {
            spacing: 12

            Repeater {
                model: ["Esc", "Enter", "Space", "Tab", "Bksp", "Q", "E", "F"]

                KeyCap {
                    required property string modelData

                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData
                }
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Repeater {
                    model: ["up", "down", "left", "right"]

                    KeyCap {
                        required property string modelData

                        arrow: modelData
                    }
                }
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Repeater {
                    model: ["left", "right"]

                    KeyCap {
                        required property string modelData

                        arrow: modelData
                    }
                }
            }
            KeyCap {
                anchors.verticalCenter: parent.verticalCenter
                text: "Btn 4"
            }
            Rectangle {
                width: startRow.width + 10 + 20
                height: 44
                radius: 22
                color: Theme.volt

                Row {
                    id: startRow

                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    KeyCap {
                        anchors.verticalCenter: parent.verticalCenter
                        tone: "ink"
                        text: "Enter"
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "title"
                        size: 15
                        color: Theme.void_
                        text: "Start race"
                    }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 16

        Repeater {
            model: [["keyboard", "Keyboard"], ["xbox", "Xbox controller"], ["playstation", "PlayStation controller"]]

            Column {
                id: barState

                required property var modelData

                width: parent.width
                spacing: 6

                Rectangle {
                    width: parent.width
                    height: promptBar.height + 4 + 12
                    radius: Theme.rowRadius
                    color: Theme.carbon

                    PromptBar {
                        id: promptBar

                        x: 18
                        y: 4
                        width: parent.width - 36
                        height: implicitHeight
                        prompts: group.bar
                        input: barState.modelData[0]
                    }
                }
                UiText {
                    role: "hint"
                    text: barState.modelData[1]
                }
            }
        }
    }
}
