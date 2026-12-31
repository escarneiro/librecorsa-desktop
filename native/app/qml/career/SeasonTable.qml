import QtQuick
import LibreCorsa.Native
import "../ui"

// The championship as it stands, and the player's season in figures
Item {
    id: page

    required property QtObject careers
    readonly property var standings: careers.career.standings || ({})

    height: Math.max(first.height, second.height)

    Card {
        id: first

        width: (page.width - 12) * 0.6

        StandingsTable {
            width: parent.width
            whole: true
            table: page.standings.table || ({})
        }
    }
    Card {
        id: second

        x: first.width + 12
        width: page.width - x
        title: "Your season"

        Figures {
            width: parent.width
            columns: 2
            figures: page.standings.figures || []
        }
    }
}
