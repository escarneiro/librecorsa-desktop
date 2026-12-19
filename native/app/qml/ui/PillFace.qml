import QtQuick

// A pill, segment or list entry in its states (the web's styles.ts): chosen is raised with a lit hairline, the cursor
// the volt fill with its halo, and the cursor wins. It fills its parent.
Item {
    id: face

    property bool chosen: false
    property bool cursor: false
    property bool hovered: false
    property bool pressed: false
    /// The ink of an option that is neither chosen nor under the cursor
    property color restInk: Theme.slate
    property real radius: height / 2

    readonly property color ink: cursor ? Theme.void_ : chosen || hovered ? Theme.chalk : restInk

    anchors.fill: parent

    Ring {
        partRadius: face.radius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: face.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: face.radius
        color: face.cursor ? (face.pressed ? Theme.voltDim : Theme.volt)
             : face.pressed ? Theme.titanium
             : face.chosen ? Theme.line
             : face.hovered ? Theme.white(0.04) : "transparent"
        border.width: face.chosen && !face.cursor ? 1 : 0
        border.color: Theme.white(0.28)

        Behavior on color {
            ColorAnimation {
                duration: Theme.stateMs
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
}
