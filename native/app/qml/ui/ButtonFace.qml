import QtQuick

// What a button looks like in each state (the web's Button.tsx): its fill, ink, edge and rings. It fills the button.
Item {
    id: face

    /// "primary", "secondary", "ghost" or "danger"
    property string variant: "secondary"
    property bool cursor: false
    /// The main action's cursor outline shows: where only the keys or a pad show the focus (focus-visible)
    property bool outlineShown: true
    property bool hovered: false
    property bool pressed: false
    property bool disabled: false
    /// Greyed out with a reason, still reachable
    property bool withReason: false
    property real radius: height / 2

    readonly property var look: lookOf(variant, cursor, hovered, pressed, disabled, withReason)
    readonly property color ink: look.ink

    function lookOf(variant, cursor, hovered, pressed, disabled, withReason) {
        const none = "transparent";
        if (withReason)
            return { fill: Theme.titanium, ink: Theme.slate, edge: Theme.line, halo: false, outline: cursor, ring: false };
        switch (variant) {
        case "primary":
            if (disabled)
                return { fill: Theme.titanium, ink: Theme.slate, edge: Theme.line, halo: false, outline: false, ring: false };
            return { fill: pressed ? Theme.voltDim : hovered ? Theme.voltHi : Theme.volt, ink: Theme.void_, edge: none,
                     halo: true, outline: cursor, ring: false };
        case "ghost":
            if (cursor)
                return { fill: pressed ? Theme.voltDim : Theme.volt, ink: Theme.void_, edge: none, halo: true, outline: false, ring: false };
            return { fill: pressed ? Theme.white(0.02) : hovered ? Theme.white(0.04) : none,
                     ink: hovered ? Theme.chalk : Theme.slate, edge: none, halo: false, outline: false, ring: false };
        case "danger":
            if (cursor)
                return { fill: pressed ? Theme.alpha(Theme.crimson, 0.8) : Theme.crimson, ink: Theme.void_, edge: none,
                         halo: false, outline: false, ring: true };
            return { fill: pressed ? Theme.alpha(Theme.crimson, 0.2) : hovered ? Theme.alpha(Theme.crimson, 0.1) : none,
                     ink: Theme.crimson, edge: Theme.alpha(Theme.crimson, 0.6), halo: false, outline: false, ring: false };
        default:
            if (cursor)
                return { fill: pressed ? Theme.voltDim : Theme.volt, ink: Theme.void_, edge: none, halo: true, outline: false, ring: false };
            return { fill: pressed ? Theme.carbon : hovered ? Theme.line : Theme.titanium, ink: Theme.chalk,
                     edge: hovered && !pressed ? Theme.keyline : Theme.line, halo: false, outline: false, ring: false };
        }
    }

    anchors.fill: parent

    // The cursor's halo (shadow-lc-focus), always on the main action
    Ring {
        partRadius: face.radius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: face.look.halo
    }
    // Danger's cursor
    Ring {
        partRadius: face.radius
        thickness: 5
        colour: Theme.alpha(Theme.crimson, 0.15)
        visible: face.look.ring
    }
    // The cursor on the main action, and on a part greyed out with a reason
    Ring {
        partRadius: face.radius
        offset: 3
        thickness: 2
        colour: Theme.volt
        visible: face.look.outline && face.outlineShown
    }

    Rectangle {
        anchors.fill: parent
        radius: face.radius
        color: face.look.fill
        border.width: 1
        border.color: face.look.edge

        Behavior on color {
            ColorAnimation {
                duration: Theme.stateMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: Theme.stateMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
}
