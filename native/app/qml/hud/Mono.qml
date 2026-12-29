import QtQuick
import "../ui"

// Text in the HUD's mono face (lc-mono, tabular figures) at a weight of its variable font
Text {
    property int weight: 600
    property real tracking: 0
    font.family: Theme.mono
    property real size: 16
    font.pixelSize: size
    font.variableAxes: ({ "wght": weight })
    font.features: ({ "tnum": 1 })
    font.letterSpacing: size * tracking
    color: Theme.chalk
}
