import QtQuick
import "../ui"

// A raced round, told whole: its figures, how its score came about, the table after it, the objectives
Column {
    id: debrief

    /// CareerPages::round
    property var round: ({})
    /// Narrow: one under the other but for the score and the table
    property bool narrow: false

    spacing: 12

    Figures {
        width: parent.width
        columns: debrief.narrow ? 2 : 4
        figures: debrief.round.figures || []
    }
    Flow {
        width: parent.width
        spacing: 12

        readonly property real cell: debrief.narrow ? (width - 12) / 2 : (width - 24) / 3

        Card {
            width: parent.cell
            title: "Race score"

            RoundScore {
                width: parent.width
                score: debrief.round.score || ({})
            }
        }
        Card {
            width: parent.cell
            title: "Updated standings"

            StandingsTable {
                width: parent.width
                table: debrief.round.table || ({})
            }
        }
        Card {
            width: debrief.narrow ? parent.width : parent.cell
            title: "Bonus objectives"

            Aims {
                width: parent.width
                aims: debrief.round.objectives || []
            }
        }
    }
}
