import QtQuick
import "../ui"

// How a part of the show comes in: its `shown` goes from 0 to 1
SequentialAnimation {
    id: entrance

    required property Item of
    property int after: 0
    property int lasts: 440

    running: true

    PropertyAction {
        target: entrance.of
        property: "shown"
        value: 0
    }
    PauseAnimation {
        duration: entrance.after
    }
    NumberAnimation {
        target: entrance.of
        property: "shown"
        to: 1
        duration: entrance.lasts
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.ease
    }
}
