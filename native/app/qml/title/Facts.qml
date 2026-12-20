import QtQuick
import LibreCorsa.Native
import "../ui"

// What a circuit or a car is, one fact a line: its name in the hint's grey on the left, the value on the right, as the
// title screen's "up next" lists them, below hairlines. A fact is { label, value }, and may add `mono` (figures),
// `swatch` (a livery's colours before the value) or `badge` ({ text, colour } or { text, tone }).
Column {
    id: facts

    property var rows: []

    Repeater {
        model: facts.rows

        delegate: Item {
            id: fact

            required property var modelData
            required property int index

            width: facts.width
            height: Math.max(name.height, value.height) + 20

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
                visible: fact.index > 0
            }
            UiText {
                id: name

                anchors.verticalCenter: parent.verticalCenter
                role: "hint"
                size: 13
                text: fact.modelData.label
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Swatch {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: (fact.modelData.swatch || []).length > 0
                    colours: fact.modelData.swatch || []
                }
                Badge {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: fact.modelData.badge !== undefined
                    text: fact.modelData.badge ? fact.modelData.badge.text : ""
                    colour: fact.modelData.badge ? fact.modelData.badge.colour || "" : ""
                    tone: fact.modelData.badge ? fact.modelData.badge.tone || "neutral" : "neutral"
                    size: "sm"
                    dot: fact.modelData.badge && fact.modelData.badge.tone ? "still" : ""
                }
                UiText {
                    id: value

                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, facts.width - name.implicitWidth - 24)
                    visible: (fact.modelData.value || "") !== ""
                    role: fact.modelData.mono ? "data" : "rowLabel"
                    size: 14
                    weight: 600
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    wrapMode: Text.Wrap
                    text: fact.modelData.value || ""
                }
            }
        }
    }
}
