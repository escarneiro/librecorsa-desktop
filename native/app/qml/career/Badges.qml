pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// Badges in a row: [{text, tone, icon}]
Row {
    id: row

    property var badges: []

    spacing: 8

    Repeater {
        model: row.badges

        Badge {
            required property var modelData

            size: "sm"
            text: modelData.text
            tone: modelData.tone
            icon: modelData.icon
        }
    }
}
