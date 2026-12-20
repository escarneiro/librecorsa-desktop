import QtQuick
import LibreCorsa.Native
import "../ui"

// The circuit Drive starts on: its outline in a well, and what it is. The port has one circuit at a time so far (the
// browser of circuits is step 5.5); `--track` opens another.
Item {
    id: panel

    property var circuit: ({})
    property string lengthText
    property var qualityBadge

    readonly property bool side: width >= 720

    width: parent ? parent.width : 0
    height: Math.max(side ? map.height : 0, (side ? 0 : map.height + 24) + about.height)

    Well {
        id: map

        width: panel.side ? Math.min(420, panel.width * 0.45) : panel.width
        height: Math.round(width * 0.72)

        TrackOutline {
            anchors.fill: parent
            anchors.margins: 16
            map: panel.circuit.outline || ({})
        }
    }

    Column {
        id: about

        x: panel.side ? map.width + 28 : 0
        y: panel.side ? 0 : map.height + 24
        width: panel.width - x
        spacing: 16

        Column {
            width: parent.width
            spacing: 6

            UiText {
                width: parent.width
                role: "h3"
                size: 24
                wrapMode: Text.Wrap
                text: panel.circuit.name || ""
            }
            UiText {
                width: parent.width
                role: "body"
                wrapMode: Text.Wrap
                text: [panel.circuit.layout, panel.circuit.city].filter(Boolean).join(" · ")
            }
        }

        Facts {
            width: parent.width
            rows: {
                const list = [{ label: "Length", value: panel.lengthText, mono: true },
                              { label: "Turns", value: String(panel.circuit.turns || 0), mono: true }];
                if (panel.qualityBadge)
                    list.push({ label: "Made as", badge: { text: panel.qualityBadge[0], tone: panel.qualityBadge[1] } });
                return list;
            }
        }

        UiText {
            width: parent.width
            role: "hint"
            size: 13
            wrapMode: Text.Wrap
            text: "The only circuit in this version so far. Another opens with --track FILE, a circuit's track_data.json."
        }
    }
}
