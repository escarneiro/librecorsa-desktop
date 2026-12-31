pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// Figures side by side in wells (the web's StatTile): [{label, value, sub, move}]
Grid {
    id: grid

    property var figures: []
    readonly property real cell: (width - (columns - 1) * spacing) / columns
    /// All as tall as those with a line under the figure
    readonly property bool subs: figures.some(f => f.sub)

    columns: figures.length
    spacing: 10

    Repeater {
        model: grid.figures

        Well {
            id: tile

            required property var modelData

            width: grid.cell
            height: grid.subs ? 86 : 66

            Column {
                x: 13
                y: 9
                width: parent.width - 26

                UiText {
                    width: parent.width
                    role: "hint"
                    elide: Text.ElideRight
                    text: tile.modelData.label
                }
                Row {
                    spacing: 6

                    UiText {
                        role: "data"
                        size: 18
                        lineHeightFactor: 1.6
                        color: Theme.chalk
                        text: tile.modelData.value
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !!tile.modelData.move
                        role: "data"
                        size: 12
                        color: tile.modelData.move > 0 ? Theme.gain : Theme.loss
                        text: tile.modelData.move > 0 ? `+${tile.modelData.move}` : tile.modelData.move || ""
                    }
                }
                UiText {
                    width: parent.width
                    visible: text !== ""
                    role: "hint"
                    elide: Text.ElideRight
                    text: tile.modelData.sub || ""
                }
            }
        }
    }
}
