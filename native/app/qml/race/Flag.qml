import QtQuick
import QtQuick.Shapes
import "../ui"

// A drawn flag: a short pole and a cloth with a gentle wave, on the 24 grid (the web's FlagIcon)
Item {
    id: flag

    /// green, white, black, blackWhite or chequered
    property string kind: "green"
    property real size: 16

    implicitWidth: size
    implicitHeight: size

    Shape {
        width: 24
        height: 24
        scale: flag.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Theme.chalk
            strokeWidth: 2
            capStyle: ShapePath.RoundCap
            fillColor: "transparent"
            PathSvg { path: "M4 21.5V3.5" }
        }
        ShapePath {
            strokeColor: ({ green: Theme.green, white: Theme.chalk, black: Theme.slate, blackWhite: Theme.keyline, chequered: Theme.keyline })[flag.kind]
            strokeWidth: flag.kind === "chequered" || flag.kind === "blackWhite" ? 2 : 1.5
            joinStyle: ShapePath.RoundJoin
            fillColor: ({ green: Theme.green, white: Theme.chalk, black: Theme.void_, blackWhite: Theme.chalk, chequered: Theme.chalk })[flag.kind]
            PathSvg { path: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4C9.33 3.4 10.67 3.92 12 4.5C13.33 5.08 14.67 5.6 16 5.6C17.33 5.6 18.67 5.08 20 4.5L20 14C18.67 14.58 17.33 15.1 16 15.1C14.67 15.1 13.33 14.58 12 14C10.67 13.42 9.33 12.9 8 12.9C6.67 12.9 5.33 13.42 4 14Z" }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: flag.kind === "blackWhite" ? Theme.void_ : "transparent"
            PathSvg { path: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4C9.33 3.4 10.67 3.92 12 4.5C13.33 5.08 14.67 5.6 16 5.6C17.33 5.6 18.67 5.08 20 4.5L4 14Z" }
        }
        ShapePath {
            strokeWidth: -1
            fillColor: flag.kind === "chequered" ? Theme.void_ : "transparent"
            PathSvg { path: "M4 4.5C5.33 3.92 6.67 3.4 8 3.4L8 6.57C6.67 6.57 5.33 7.09 4 7.67ZM12 4.5C13.33 5.08 14.67 5.6 16 5.6L16 8.77C14.67 8.77 13.33 8.25 12 7.67ZM8 6.57C9.33 6.57 10.67 7.09 12 7.67L12 10.83C10.67 10.25 9.33 9.73 8 9.73ZM16 8.77C17.33 8.77 18.67 8.25 20 7.67L20 10.83C18.67 11.41 17.33 11.93 16 11.93ZM4 10.83C5.33 10.25 6.67 9.73 8 9.73L8 12.9C6.67 12.9 5.33 13.42 4 14ZM12 10.83C13.33 11.41 14.67 11.93 16 11.93L16 15.1C14.67 15.1 13.33 14.58 12 14Z" }
        }
    }
}
