pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// Button prompts along the bottom of a screen (the web's prompts/PromptBar): each a glyph or key caps and a 13 px
// label, 22 apart, on a hairline. `input` is "keyboard", or a pad family ("xbox", "playstation", "generic").
Item {
    id: bar

    /// [{ action, label, key, pad }]: action is move, select, back, tabs, start, adjust or pages; `key` names other
    /// keys ("Space", "Q / E", "← →"), `pad` another controller button
    property var prompts: []
    /// "keyboard" or a pad family: by default the input used last (the keyboard's for the pointer too)
    property string input: Navigation.prompts
    /// The hairline above the bar
    property bool rule: true

    readonly property var padFor: ({
        move: ["dpad"], select: ["a"], back: ["b"], tabs: ["lb", "rb"], start: ["menu"], adjust: ["dpad-horizontal"], pages: ["lt", "rt"]
    })
    readonly property var arrowOf: ({ "↑": "up", "↓": "down", "←": "left", "→": "right" })

    /// A prompt's keyboard caps: [{ text, arrow }]
    function capsOf(p) {
        if (p.key) {
            const keys = /^\s*[\/\u00b7+]\s*$/.test(p.key) ? [p.key.trim()] : p.key.split(/[\s\/\u00b7+]+/).filter(k => k !== "");
            const caps = [];
            for (const k of keys) {
                if ([...k].every(ch => arrowOf[ch] !== undefined))
                    for (const ch of k)
                        caps.push({ text: "", arrow: arrowOf[ch] });
                else
                    caps.push({ text: k, arrow: "" });
            }
            return caps;
        }
        const arrows = list => list.map(a => ({ text: "", arrow: a }));
        switch (p.action) {
        case "move":
            return arrows(["up", "down", "left", "right"]);
        case "adjust":
            return arrows(["left", "right"]);
        case "tabs":
            return [{ text: "Q", arrow: "" }, { text: "E", arrow: "" }];
        case "pages":
            return [{ text: "Z", arrow: "" }, { text: "C", arrow: "" }];
        case "back":
            return [{ text: "Esc", arrow: "" }];
        default:
            return [{ text: "Enter", arrow: "" }];
        }
    }

    /// The prompts' width on one line
    readonly property real oneLineWidth: {
        let total = 0;
        let count = 0;
        for (const item of flow.children)
            if (item.visible && item.width > 0) {
                total += item.width;
                count++;
            }
        return total + Math.max(0, count - 1) * flow.spacing;
    }

    implicitWidth: oneLineWidth
    implicitHeight: (rule ? 13 : 0) + flow.height

    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
        visible: bar.rule
    }

    Flow {
        id: flow

        y: bar.rule ? 13 : 0
        width: parent.width
        spacing: 22

        Repeater {
            model: bar.prompts

            Row {
                id: prompt

                required property var modelData

                spacing: 8

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Repeater {
                        model: bar.input === "keyboard" ? bar.capsOf(prompt.modelData) : []

                        KeyCap {
                            required property var modelData

                            text: modelData.text
                            arrow: modelData.arrow
                        }
                    }
                    Repeater {
                        model: bar.input === "keyboard" ? [] : prompt.modelData.pad ? [prompt.modelData.pad] : bar.padFor[prompt.modelData.action]

                        PadGlyph {
                            required property string modelData

                            button: modelData
                            family: bar.input
                        }
                    }
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "body"
                    size: 13
                    weight: 600
                    color: Theme.fog
                    text: prompt.modelData.label
                }
            }
        }
    }
}
