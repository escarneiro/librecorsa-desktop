pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// The player's totals over all sessions, each figure over what it counts (the web's DriverStatsCard)
Flow {
    id: totals

    /// SceneControls::driverTotals
    property var figures: []
    readonly property real cell: Math.floor((width - 3 * spacing) / 4)

    spacing: 10

    Repeater {
        model: totals.figures

        Tile {}
    }

    component Tile: Well {
        id: tile

        required property var modelData

        objectName: "driverTotal"
        width: modelData.wide ? 2 * totals.cell + totals.spacing : totals.cell
        height: 60

        UiText {
            x: 14
            y: 10
            width: parent.width - 28
            elide: Text.ElideRight
            role: tile.modelData.wide ? "rowLabel" : "data"
            size: tile.modelData.wide ? 14 : 20
            weight: tile.modelData.wide ? 600 : 700
            lineHeightFactor: 1
            color: Theme.chalk
            text: tile.modelData.value
        }
        UiText {
            x: 14
            y: 35
            width: parent.width - 28
            elide: Text.ElideRight
            role: "hint"
            text: tile.modelData.label
        }
    }
}
