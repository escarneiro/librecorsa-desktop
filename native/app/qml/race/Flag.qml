import QtQuick
import QtQuick.Shapes
import "../ui"

// A drawn flag: a short pole and a cloth with a gentle wave, on the 24 grid (the web's FlagIcon)
Item {
    id: flag

    /// green, yellow, doubleYellow, blue, white, black, blackWhite, red or chequered
    property string kind: "green"
    property real size: 16
    property color pole: Theme.chalk
    readonly property bool twice: kind === "doubleYellow"

    readonly property string cloth: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4C9.33 3.4 10.67 3.92 12 4.5C13.33 5.08 14.67 5.6 16 5.6C17.33 5.6 18.67 5.08 20 4.5L20 14C18.67 14.58 17.33 15.1 16 15.1C14.67 15.1 13.33 14.58 12 14C10.67 13.42 9.33 12.9 8 12.9C6.67 12.9 5.33 13.42 4 14Z"
    readonly property string pair: "M2.5 5C3.08 4.58 3.67 4.2 4.25 4.2C4.83 4.2 5.42 4.58 6 5C6.58 5.42 7.17 5.8 7.75 5.8C8.33 5.8 8.92 5.42 9.5 5L9.5 13C8.92 13.42 8.33 13.8 7.75 13.8C7.17 13.8 6.58 13.42 6 13C5.42 12.58 4.83 12.2 4.25 12.2C3.67 12.2 3.08 12.58 2.5 13ZM13 5C13.63 4.58 14.26 4.2 14.88 4.2C15.51 4.2 16.13 4.58 16.75 5C17.38 5.42 18.01 5.8 18.63 5.8C19.26 5.8 19.88 5.42 20.5 5L20.5 13C19.88 13.42 19.26 13.8 18.63 13.8C18.01 13.8 17.38 13.42 16.75 13C16.13 12.58 15.51 12.2 14.88 12.2C14.26 12.2 13.63 12.58 13 13Z"

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        scale: flag.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: flag.pole
            strokeWidth: 2
            capStyle: ShapePath.RoundCap
            fillColor: "transparent"
            PathSvg { path: flag.twice ? "M2.5 21.5V4M13 21.5V4" : "M4 21.5V3.5" }
        }
        ShapePath {
            strokeColor: ({ green: Theme.green, yellow: Theme.amber, doubleYellow: Theme.amber, blue: Theme.cyan, white: Theme.chalk, black: Theme.slate, blackWhite: Theme.keyline, red: Theme.crimson, chequered: Theme.keyline })[flag.kind]
            strokeWidth: flag.kind === "chequered" || flag.kind === "blackWhite" ? 2 : 1.5
            joinStyle: ShapePath.RoundJoin
            fillColor: ({ green: Theme.green, yellow: Theme.amber, doubleYellow: Theme.amber, blue: Theme.cyan, white: Theme.chalk, black: Theme.void_, blackWhite: Theme.chalk, red: Theme.crimson, chequered: Theme.chalk })[flag.kind]
            PathSvg { path: flag.twice ? flag.pair : flag.cloth }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: flag.kind === "blackWhite" ? Theme.void_ : "transparent"
            PathSvg { path: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4C9.33 3.4 10.67 3.92 12 4.5C13.33 5.08 14.67 5.6 16 5.6C17.33 5.6 18.67 5.08 20 4.5L4 14Z" }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: flag.kind === "blue" ? Theme.chalk : "transparent"
            PathSvg { path: "M17 5.52C18 5.35 19 4.93 20 4.5L20 7.2L7 12.98C6 13.15 5 13.57 4 14L4 11.3Z" }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: flag.kind === "chequered" ? Theme.void_ : "transparent"
            PathSvg { path: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4L8 6.57C6.67 6.57 5.33 7.09 4 7.67ZM12 4.5C13.33 5.08 14.67 5.6 16 5.6L16 8.77C14.67 8.77 13.33 8.25 12 7.67ZM8 6.57C9.33 6.57 10.67 7.09 12 7.67L12 10.83C10.67 10.25 9.33 9.73 8 9.73ZM16 8.77C17.33 8.77 18.67 8.25 20 7.67L20 10.83C18.67 11.41 17.33 11.93 16 11.93ZM4 10.83C5.33 10.25 6.67 9.73 8 9.73L8 12.9C6.67 12.9 5.33 13.42 4 14ZM12 10.83C13.33 11.41 14.67 11.93 16 11.93L16 15.1C14.67 15.1 13.33 14.58 12 14Z" }
        }
    }
}
