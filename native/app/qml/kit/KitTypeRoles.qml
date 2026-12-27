import QtQuick
import "../ui"

KitGroup {
    title: "Type roles"
    caption: "One class per role, fixed sizes. The two display headings step down on phones."

    Card {
        width: parent.width

        Repeater {
            model: [
                { role: "h1", cls: "lc-h1", sample: "Race setup", note: "Screen title · 44 / 28 px" },
                { role: "h2", cls: "lc-h2", sample: "Settings", note: "Panel title · 34 / 24 px" },
                { role: "h3", cls: "lc-h3", sample: "Force feedback", note: "Card title · 18 px" },
                { role: "rowLabel", cls: "lc-row-label", sample: "Proximity radar", note: "Row label · 15 px" },
                { role: "body", cls: "lc-body", sample: "Fades in when a car is alongside or within 25 m.", note: "Body · 14 px" },
                { role: "hint", cls: "lc-hint", sample: "Lower is faster", note: "Hint · 12 px" },
                { role: "fieldLabel", cls: "lc-field-label", sample: "Lobby code", note: "The name above a field · 13 px, sentence case" },
                { role: "lbl", cls: "lc-lbl", sample: "Best lap", note: "Table headers and inline meter names only · 11 px" },
                { role: "chipText", cls: "lc-chip-text", sample: "Final lap", note: "Chip text · 11 px" },
                { role: "data", cls: "lc-data", size: 15, sample: "1:42.318", note: "Data · tabular" },
                { role: "mono", cls: "lc-mono", size: 13, colour: Theme.fog, sample: "+0.412 P3 12/24", note: "Mono · tabular" },
                { role: "hudLbl", cls: "lc-hud-lbl", sample: "Gap ahead", note: "HUD label · 9 px, HUD only" }
            ]

            // A row of the grid: the sample, and its class 256 px wide on the right, on one baseline
            Item {
                id: row

                required property var modelData
                required property int index

                readonly property real textLine: 12 + Math.max(sample.baselineOffset, note.baselineOffset)

                width: parent.width
                height: Math.max(sample.y + sample.height, note.y + note.height) + 12 + (index < 11 ? 1 : 0)

                UiText {
                    id: sample

                    y: row.textLine - baselineOffset
                    width: parent.width - 256 - 24
                    role: row.modelData.role
                    size: row.modelData.size || spec.size
                    color: row.modelData.colour !== undefined ? row.modelData.colour : (spec.colour !== undefined ? spec.colour : Theme.chalk)
                    text: row.modelData.sample
                    wrapMode: Text.Wrap
                }
                UiText {
                    id: note

                    x: parent.width - 256
                    y: row.textLine - baselineOffset
                    width: 256
                    role: "mono"
                    size: 12
                    lineHeightFactor: 1.5
                    color: Theme.slate
                    textFormat: Text.StyledText
                    text: "." + row.modelData.cls + " <font color=\"" + Theme.dim + "\">" + row.modelData.note + "</font>"
                    wrapMode: Text.Wrap
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                    visible: row.index < 11
                }
            }
        }
    }
}
