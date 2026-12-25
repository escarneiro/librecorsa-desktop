import QtQuick
import QtQuick.Shapes

// A controller button as a prompt (the web's prompts/PadGlyph): chalk on a void cap with the keyline hairline, 22 px
// high like KeyCap. Xbox letters, PlayStation shapes, or a generic pad's positions; no maker's logo, no brand colours.
// `button` is a, b, x, y, lb, rb, lt, rt, menu, view, touchpad, dpad, ls, rs, l3, r3, or dpad-, ls-, rs- with up, down,
// left, right, horizontal or vertical.
Item {
    id: glyph

    property string button: "a"
    /// "xbox", "playstation" or "generic"
    property string family: "xbox"

    readonly property bool face: ["a", "b", "x", "y"].includes(button)
    readonly property bool dpad: button === "dpad" || button.startsWith("dpad-")
    readonly property bool shoulder: ["lb", "rb", "lt", "rt"].includes(button)
    readonly property bool system: button === "menu" || button === "view"
    readonly property bool press: button === "l3" || button === "r3"
    readonly property bool stick: button === "ls" || button === "rs"
    readonly property bool stickWay: !face && !dpad && (button.startsWith("ls-") || button.startsWith("rs-"))
    readonly property string side: button.startsWith("l") ? "L" : "R"
    readonly property string direction: dpad ? (button === "dpad" ? "" : button.slice(5)) : stickWay ? button.slice(3) : ""

    /// What a pill says, or "" for a round cap
    readonly property string pillText: {
        if (shoulder)
            return family === "playstation" ? ({ lb: "L1", rb: "R1", lt: "L2", rt: "R2" })[button] : button.toUpperCase();
        // A prompt bar going back to the keyboard says "keyboard" for a moment before its glyphs go
        if (system)
            return ({ menu: { xbox: "Menu", playstation: "Options", generic: "Start" }, view: { xbox: "View", playstation: "Create", generic: "Select" } })[button][family] ?? "";
        if (press)
            return family === "xbox" ? side + "S" : side + "3";
        return "";
    }
    readonly property bool pill: pillText !== "" || button === "touchpad"

    function circle(cx, cy, r) {
        return `M${cx - r} ${cy}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0Z`;
    }
    readonly property var arms: ({
        up: "M8.5 3.75h5V9h-5Z", down: "M8.5 13h5v5.25h-5Z", left: "M3.75 8.5H9v5H3.75Z", right: "M13 8.5h5.25v5H13Z"
    })
    readonly property var armsOf: ({
        up: ["up"], down: ["down"], left: ["left"], right: ["right"], horizontal: ["left", "right"], vertical: ["up", "down"]
    })
    readonly property var diamond: ({ y: [11, 6.25], b: [15.75, 11], a: [11, 15.75], x: [6.25, 11] })
    readonly property var wayIcons: ({
        up: ["keyUp"], down: ["keyDown"], left: ["keyLeft"], right: ["keyRight"], horizontal: ["moveHorizontal"], vertical: ["moveVertical"]
    })

    /// The 22 grid's strokes (1.75 wide, 1.25 on the d-pad) and fills
    readonly property string strokes: {
        if (face && family === "playstation")
            return ({ a: "M7.75 7.75l6.5 6.5M14.25 7.75l-6.5 6.5", b: circle(11, 11, 4.25), x: "M8 7.25h6a.75 .75 0 0 1 .75 .75v6a.75 .75 0 0 1-.75 .75h-6a.75 .75 0 0 1-.75-.75v-6a.75 .75 0 0 1 .75-.75Z", y: "M11 6.75l4.5 7.75h-9Z" })[button];
        if (face && family === "generic")
            return ["a", "b", "x", "y"].filter(f => f !== button).map(f => circle(diamond[f][0], diamond[f][1], 1.9)).join(" ");
        if (dpad)
            return "M8.5 3.75h5v4.75h4.75v5H13.5v4.75h-5V13.5H3.75v-5H8.5Z";
        return "";
    }
    readonly property string fills: {
        if (face && family === "generic")
            return circle(diamond[button][0], diamond[button][1], 2.4);
        if (dpad && direction !== "")
            return armsOf[direction].map(a => arms[a]).join(" ");
        return "";
    }

    implicitHeight: 22
    // Pills: their padding inside a 1 px border (4 and 6 around a stick's click, 6 a side otherwise); a stick's
    // direction: the stick's cap over the border, 2 px, the arrows, 6 px and the border
    implicitWidth: stickWay ? 23 + way.width + 7 : button === "touchpad" ? 36 : pill ? Math.max(30, pillRow.width + (press ? 12 : 14)) : 22

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.void_
        border.width: 1
        border.color: Theme.keyline
    }

    // A face letter, or a stick's letter in its ring
    Item {
        width: 22
        height: 22
        visible: (glyph.face && glyph.family === "xbox") || glyph.stick || glyph.stickWay

        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Theme.alpha(Theme.chalk, 0.45)
            visible: !glyph.face
        }
        UiText {
            anchors.centerIn: parent
            role: "chipText"
            size: 11
            lineHeightFactor: 1
            tracking: 0
            color: Theme.chalk
            text: glyph.face ? glyph.button.toUpperCase() : glyph.side
        }
    }

    Shape {
        width: 22
        height: 22
        visible: glyph.strokes !== "" || glyph.fills !== ""
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Theme.chalk
            strokeWidth: glyph.dpad ? 1.25 : glyph.face && glyph.family === "generic" ? 1.25 : 1.75
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: glyph.strokes
            }
        }
        ShapePath {
            strokeColor: "transparent"
            fillColor: Theme.chalk

            PathSvg {
                path: glyph.fills
            }
        }
    }

    // A pill: shoulder, system button, or a stick's click with its pressed-stick mark
    Row {
        id: pillRow

        anchors.centerIn: parent
        anchors.horizontalCenterOffset: glyph.press ? -1 : 0
        spacing: 4
        visible: glyph.pillText !== ""

        Shape {
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            visible: glyph.press
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Theme.alpha(Theme.chalk, 0.55)
                strokeWidth: 1.25
                fillColor: "transparent"

                PathSvg {
                    path: glyph.circle(7, 7, 5.75)
                }
            }
            ShapePath {
                strokeColor: "transparent"
                fillColor: Theme.chalk

                PathSvg {
                    path: glyph.circle(7, 7, 2.75)
                }
            }
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "chipText"
            size: 11
            lineHeightFactor: 1
            color: Theme.chalk
            text: glyph.pillText
        }
    }

    // The touchpad: a small rounded rectangle
    Rectangle {
        anchors.centerIn: parent
        width: 16 - 1.5
        height: 10 - 1.5
        radius: 2
        color: "transparent"
        border.width: 1.5
        border.color: Theme.chalk
        visible: glyph.button === "touchpad"
    }

    // A stick's direction: the arrows after the stick's cap
    Row {
        id: way

        x: 23
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        visible: glyph.stickWay

        Repeater {
            model: glyph.stickWay ? glyph.wayIcons[glyph.direction] : []

            Icon {
                required property string modelData

                name: modelData
                size: 12
                colour: Theme.chalk
            }
        }
    }
}
