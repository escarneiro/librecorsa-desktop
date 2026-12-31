import QtQuick
import "../ui"

// A career's car in its well: its picture, or a plain car while it isn't here or has none (career_pages.hpp)
Rectangle {
    id: well

    property var car: ({})
    property real pad: 12

    readonly property string picture: car && car.picture ? car.picture : ""

    radius: Theme.rowRadius
    color: Theme.well
    border.width: 1
    border.color: Theme.line

    Rectangle {
        anchors.fill: parent
        anchors.margins: well.pad
        radius: Theme.rowRadius
        color: Theme.white(0.03)
        visible: well.picture === ""

        Icon {
            anchors.centerIn: parent
            name: "car"
            size: 24
            colour: Theme.dim
        }
    }
    Image {
        anchors.fill: parent
        anchors.margins: well.pad
        source: well.picture
        visible: well.picture !== ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        sourceSize.width: 800
    }
}
