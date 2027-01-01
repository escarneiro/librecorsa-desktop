pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A season's rounds: those raced with their result, which opens, and what the others will be like
Card {
    id: list

    required property QtObject careers

    signal roundAsked(int round)

    spacing: 6

    Repeater {
        model: list.careers.career.schedule || []

        RowButton {
            id: row

            required property var modelData
            required property int index

            objectName: `careerRound${index}`
            width: list.width - 36
            height: 54
            still: !modelData.raced
            lit: modelData.next
            Nav.entry: modelData.raced
            onClicked: list.roundAsked(index)

            UiText {
                x: 13
                anchors.verticalCenter: parent.verticalCenter
                role: "mono"
                size: 12
                weight: 700
                color: Theme.slate
                text: row.modelData.tag
            }
            Sketch {
                x: 52
                anchors.verticalCenter: parent.verticalCenter
                width: 40
                height: 28
                thickness: 1.2
                colour: Theme.slate
                outline: row.modelData.circuit.outline || null
            }
            Column {
                x: 106
                anchors.verticalCenter: parent.verticalCenter

                UiText {
                    role: "rowLabel"
                    size: 14
                    text: row.modelData.circuit.name
                }
                UiText {
                    role: "hint"
                    text: row.modelData.line
                }
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 13
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                PlaceBadge {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.raced
                    place: row.modelData.place || 0
                    out: row.modelData.out === true
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.raced
                    role: "data"
                    size: 13
                    text: row.modelData.points || ""
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: row.modelData.raced
                    name: "next"
                    size: 16
                    colour: Theme.slate
                }
                Badge {
                    visible: row.modelData.next
                    size: "sm"
                    tone: "info"
                    text: "Next"
                }
                UiText {
                    visible: !row.modelData.raced && !row.modelData.next
                    role: "hint"
                    text: "Upcoming"
                }
            }
        }
    }
}
