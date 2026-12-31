import QtQuick
import "../ui"

// A podium's medal, or an empty one with what is in it
Rectangle {
    id: medal

    property int place: 0
    property string icon
    property bool locked: false
    readonly property color metal: [Theme.podiumGold, Theme.podiumSilver, Theme.podiumBronze][Math.max(0, place - 1)] || Theme.podiumGold

    width: 32
    height: width
    radius: width / 2
    color: locked ? Theme.well : metal
    border.width: locked ? 1 : 2
    border.color: locked ? Theme.line : Theme.white(0.3)

    Icon {
        anchors.centerIn: parent
        visible: medal.icon !== ""
        name: medal.locked ? "locked" : medal.icon
        size: medal.width / 2
        colour: medal.locked ? Theme.slate : Theme.void_
    }
    UiText {
        anchors.centerIn: parent
        visible: medal.icon === ""
        role: "data"
        size: medal.width * 0.42
        lineHeightFactor: 1
        color: medal.locked ? Theme.slate : Theme.void_
        text: medal.place
    }
}
