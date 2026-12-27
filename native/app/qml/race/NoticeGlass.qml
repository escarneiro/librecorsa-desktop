import QtQuick
import "../ui"

// The dark glass under a notice at the HUD's top centre, ringed in the notice's colour; an urgent one glows and pulses
// (the web's HUD_GLASS and lc-alert)
Item {
    id: glass

    property color ring: Theme.white(0.07)
    property bool thick: false
    property bool urgent: false

    BoxShadow {
        anchors.fill: parent
        radius: Theme.rowRadius
        offsetY: glass.urgent ? 12 : Theme.popShadow.y
        blur: glass.urgent ? 34 : Theme.popShadow.blur
        colour: glass.urgent ? "#59ff2a3c" : Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.rowRadius
        color: "#d608090d" // void at 84 %
        border.width: 1
        border.color: "#1affffff"
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: Theme.rowRadius - 1
        color: "transparent"
        border.width: glass.thick ? 2 : 1
        border.color: glass.ring
    }
    // Twice each 1.4 s, 5 px round it
    Rectangle {
        id: pulse

        anchors.fill: parent
        anchors.margins: -5
        radius: Theme.rowRadius + 5
        color: "transparent"
        border.width: 5
        border.color: "#47ff2a3c"
        visible: glass.urgent
        opacity: 0

        SequentialAnimation {
            running: glass.urgent && glass.visible
            loops: Animation.Infinite

            NumberAnimation { target: pulse; property: "opacity"; from: 0; to: 1; duration: 252; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 0; duration: 448; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 1; duration: 252; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 0; duration: 448; easing.type: Easing.InOutSine }
        }
    }
}
