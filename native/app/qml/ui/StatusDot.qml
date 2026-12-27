import QtQuick

// The 6 px status dot (the web's StatusDot); a live one sends out a slow ring
Item {
    id: dot

    property color colour: Theme.slate
    property bool live: false

    implicitWidth: 6
    implicitHeight: 6

    Rectangle {
        id: ping

        anchors.fill: parent
        radius: 3
        color: dot.colour
        visible: dot.live
        opacity: 0

        // The web's lc-ping: 1.6 s, ease-out, from full size at 0.7 to 2.8 times at nothing
        ParallelAnimation {
            running: dot.live && dot.visible
            loops: Animation.Infinite

            NumberAnimation {
                target: ping
                property: "scale"
                from: 1
                to: 2.8
                duration: 1600
                easing.type: Easing.BezierSpline
                easing.bezierCurve: [0, 0, 0.58, 1, 1, 1]
            }
            NumberAnimation {
                target: ping
                property: "opacity"
                from: 0.7
                to: 0
                duration: 1600
                easing.type: Easing.BezierSpline
                easing.bezierCurve: [0, 0, 0.58, 1, 1, 1]
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: 3
        color: dot.colour
    }
}
