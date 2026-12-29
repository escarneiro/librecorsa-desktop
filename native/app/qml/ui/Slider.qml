import QtQuick
import LibreCorsa.Native

// A 6 px track with the volt fill to the value, the chalk thumb with a volt ring, and the value written on the right
// (the web's Slider and .lc-range). Left and right step it; Shift, or a key held past six repeats, takes a tenth of
// the range at a time.
Item {
    id: slider

    property real value: 0
    property real from: 0
    property real to: 100
    property real step: 1
    /// The arrows'
    property real keyStep: step
    /// Without a tick for each step
    property bool quiet: false
    property real thickness: 6
    /// A tenth of the range by default
    property real bigStep: Math.max(step, Math.round((to - from) / 10 / step) * step)
    /// Written after the value, as "%"
    property string unit
    /// Writes the value instead: function (value) returning text
    property var format
    /// The default value's tick on the track, if it has one
    property var defaultValue
    property bool hideValue: false
    property bool disabled: false
    property bool inRow: false

    signal moved(real value)

    function decimalsOf(n) {
        const text = String(n);
        const dot = text.indexOf(".");
        return dot < 0 ? 0 : text.length - dot - 1;
    }
    readonly property int decimals: Math.max(decimalsOf(step), decimalsOf(from))
    readonly property real span: (to - from) || 1
    readonly property real fraction: (Math.min(to, Math.max(from, value)) - from) / span
    readonly property string text: format ? format(value) : value.toFixed(decimals) + unit

    /// Snapped to a step and kept in the range
    function commit(next) {
        if (disabled)
            return;
        const snapped = Math.min(to, Math.max(from, from + Math.round((next - from) / step) * step));
        const clean = Number(snapped.toFixed(decimals));
        if (clean !== value) {
            if (!quiet)
                UiSounds.cue("tick", slider, (clean - from) / span);
            moved(clean);
        }
    }
    /// The thumb's centre runs from 10 px to the width less 10
    function at(v, width) {
        return 10 + (width - 20) * (Math.min(to, Math.max(from, v)) - from) / span;
    }

    property int repeats: 0

    implicitWidth: 256
    implicitHeight: 44
    activeFocusOnTab: true

    Keys.onPressed: event => {
        if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right)
            return;
        event.accepted = true;
        repeats = event.isAutoRepeat ? repeats + 1 : 0;
        const size = (event.modifiers & Qt.ShiftModifier) || repeats >= 6 ? bigStep : keyStep;
        commit(value + (event.key === Qt.Key_Right ? size : -size));
    }
    Keys.onReleased: event => {
        if (!event.isAutoRepeat)
            repeats = 0;
    }

    Item {
        id: track

        width: slider.width - (slider.hideValue ? 0 : figure.width + 12)
        height: 44
        opacity: slider.disabled ? 0.4 : 1

        // The default's tick, under the track
        Rectangle {
            x: slider.at(slider.defaultValue, track.width) - 1
            anchors.verticalCenter: parent.verticalCenter
            width: 2
            height: 14
            radius: 1
            color: Theme.alpha(Theme.fog, 0.7)
            visible: slider.defaultValue !== undefined
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: slider.thickness
            radius: height / 2
            color: Theme.titanium
            clip: true

            Rectangle {
                width: parent.width * slider.fraction
                height: parent.height
                color: Theme.volt
            }
        }
        // The thumb: a 5 px halo, a 4 px volt ring, chalk inside
        Rectangle {
            x: slider.at(slider.value, track.width) - 15
            anchors.verticalCenter: parent.verticalCenter
            width: 30
            height: 30
            radius: 15
            color: Qt.rgba(0.8, 1, 0, 0.14)

            Rectangle {
                anchors.centerIn: parent
                width: 20
                height: 20
                radius: 10
                color: Theme.chalk
                border.width: 4
                border.color: Theme.volt
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: slider.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
            preventStealing: true
            function take(x) {
                slider.commit(slider.from + (x - 10) / Math.max(1, track.width - 20) * slider.span);
            }
            onPressed: mouse => {
                slider.forceActiveFocus();
                if (slider.disabled)
                    UiSounds.cue("refuse", slider);
                take(mouse.x);
            }
            onPositionChanged: mouse => take(mouse.x)
        }
    }

    UiText {
        id: figure

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(64, implicitWidth)
        horizontalAlignment: Text.AlignRight
        role: "data"
        size: 14
        color: Theme.chalk
        text: slider.text
        visible: !slider.hideValue
    }
}
