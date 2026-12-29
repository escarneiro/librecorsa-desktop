import QtQuick
import "../race" as Race
import "../ui"

// How a gap has moved: up to the player's good, down against it, a dash while it holds; empty while it isn't known
Row {
    id: moved

    property string change
    property int trend: 0
    property real size: 12
    property real mark: 10
    property color steady: Theme.slate
    readonly property color ink: trend > 0 ? Theme.gain : trend < 0 ? Theme.loss : steady

    visible: change !== ""
    spacing: 5

    Race.Trend {
        visible: moved.trend !== 0
        anchors.verticalCenter: parent.verticalCenter
        size: moved.mark
        up: moved.trend > 0
        colour: moved.ink
    }
    Rectangle {
        visible: moved.trend === 0
        anchors.verticalCenter: parent.verticalCenter
        width: moved.mark * 0.8
        height: 2
        color: moved.ink
    }
    Tight {
        text: moved.change
        size: moved.size
        weight: 700
        color: moved.ink
    }
}
