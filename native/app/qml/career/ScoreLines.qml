pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// A season's score, summed up: [{label, value, lit}], what it is multiplied by, and what that makes
Column {
    id: sum

    property var lines: []
    property string multiplier
    property string score

    component Line: Item {
        id: line

        property string label
        property string value
        property bool dim: false

        width: sum.width
        height: 26

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            size: 13
            color: line.dim ? Theme.slate : Theme.fog
            text: line.label
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 13
            color: line.dim ? Theme.fog : Theme.chalk
            text: line.value
        }
    }

    Repeater {
        model: sum.lines

        Line {
            required property var modelData

            label: modelData.label
            value: modelData.value
        }
    }
    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Line {
        dim: true
        label: "Attempt multiplier"
        value: sum.multiplier
    }
    Item {
        width: parent.width
        height: 34

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "rowLabel"
            text: "Season score"
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 20
            color: Theme.chalk
            text: sum.score
        }
    }
}
