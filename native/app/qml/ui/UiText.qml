import QtQuick

// Text in one of the type roles (Theme.roles): `role: "h1"`, `"body"` and so on. Size, colour and the rest can be
// set over the role's, as the web adds a class to one. Its lines are laid out as CSS does: each `lineHeightFactor`
// times the size apart, the glyphs centred in each (half-leading, which may be negative), and as tall as its lines.
Text {
    id: text

    property string role: "body"
    readonly property var spec: Theme.roles[role] || Theme.roles.body
    /// The role's size, or another
    property real size: spec.size
    /// The role's weight, or another
    property int weight: spec.weight
    /// Line height as a multiple of the size, like CSS's; a role without one inherits the page's 1.5
    property real lineHeightFactor: spec.lineHeight || 1.5
    readonly property real lineBox: lineHeightFactor * size
    /// Letter spacing as a share of the size, like CSS's em
    property real tracking: spec.tracking || 0

    color: spec.colour !== undefined ? spec.colour : Theme.chalk
    font.family: spec.family
    font.pixelSize: size
    font.weight: weight
    font.variableAxes: spec.family === Theme.display ? ({}) : ({ "wght": weight })
    font.italic: spec.italic === true
    font.capitalization: spec.upper === true ? Font.AllUppercase : Font.MixedCase
    font.letterSpacing: tracking * size
    font.features: spec.tabular === true ? ({ "tnum": 1 }) : ({})
    lineHeightMode: Text.FixedHeight
    lineHeight: lineBox
    topPadding: (lineBox - (metrics.ascent + metrics.descent)) / 2
    height: Math.max(1, lineCount) * lineBox
    textFormat: Text.PlainText

    FontMetrics {
        id: metrics

        font: text.font
    }
}
