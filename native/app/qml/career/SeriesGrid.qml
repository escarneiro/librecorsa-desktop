pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Championships to choose from
Grid {
    id: grid

    property var list: []

    signal chosen(string id)

    columns: 3
    spacing: 12

    Repeater {
        model: grid.list

        SeriesTile {
            required property var modelData
            required property int index

            objectName: `careerSeries${index}`
            width: (grid.width - 24) / 3
            series: modelData
            current: modelData.current === true
            chosen: current
            Nav.entry: !current
            onSelected: grid.chosen(modelData.id)
        }
    }
}
