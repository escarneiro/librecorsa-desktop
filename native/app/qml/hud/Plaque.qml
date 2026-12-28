import QtQuick
import "../ui"

// A word, and an icon before it, on a small solid plate: a penalty, an invalid lap
Rectangle {
    id: plaque

    property string text
    property string icon
    property color ink: Theme.void_
    property real size: 10
    property real weight: 800
    property real tracking: 0.08
    property real pad: 5

    width: row.width + pad * 2
    height: 16
    color: Theme.loss

    Row {
        id: row

        anchors.centerIn: parent
        spacing: 4

        Icon {
            visible: plaque.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            name: plaque.icon
            size: plaque.size + 2
            colour: plaque.ink
        }
        Tight {
            visible: text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: plaque.text
            size: plaque.size
            weight: plaque.weight
            tracking: plaque.tracking
            font.capitalization: Font.AllUppercase
            color: plaque.ink
        }
    }
}
