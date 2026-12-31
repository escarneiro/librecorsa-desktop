import QtQuick
import "../ui"

// "First LAST" on one line, cut where there is no more room; a last name that is a number comes with the first
Item {
    id: name

    required property var who
    property real size: 14
    property color firstInk: Theme.fog
    property color lastInk: Theme.chalk

    implicitHeight: last.height

    UiText {
        id: first

        visible: text !== ""
        width: Math.min(implicitWidth, name.width)
        role: "rowLabel"
        weight: 400
        size: name.size
        elide: Text.ElideRight
        color: name.firstInk
        text: name.who.first ?? ""
    }
    UiText {
        id: last

        x: first.visible ? first.width + name.size * 0.28 : 0
        width: Math.max(0, name.width - x)
        role: "rowLabel"
        weight: 800
        size: name.size
        elide: Text.ElideRight
        font.capitalization: first.visible ? Font.AllUppercase : Font.MixedCase
        color: name.lastInk
        text: name.who.last ?? ""
    }
}
