pragma ComponentBehavior: Bound

import QtQuick

// The three dots of a loading button, each fading in and out in turn (the web's lc-dot)
Row {
    id: dots

    property color colour: Theme.chalk
    /// Seconds since they showed
    property real time: 0

    spacing: 6

    /// CSS's keyframes: 0.3 at the start, 1 at 40 %, 0.3 from 80 %, ease-in-out between; 1 before the dot starts
    function opacityAt(t) {
        if (t < 0)
            return 1;
        const p = (t % 1.1) / 1.1;
        const ease = x => x * x * (3 - 2 * x);
        if (p < 0.4)
            return 0.3 + 0.7 * ease(p / 0.4);
        if (p < 0.8)
            return 1 - 0.7 * ease((p - 0.4) / 0.4);
        return 0.3;
    }

    NumberAnimation on time {
        running: dots.visible
        from: 0
        to: 3600
        duration: 3600 * 1000
        loops: Animation.Infinite
    }

    Repeater {
        model: 3

        Rectangle {
            id: dot

            required property int index

            width: 6
            height: 6
            radius: 3
            color: dots.colour
            opacity: dots.opacityAt(dots.time - 0.15 * dot.index)
        }
    }
}
