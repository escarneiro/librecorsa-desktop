import QtQuick
import "../ui"

// A rival by name, with their colour and, where it has one, their place
Rectangle {
    id: chip

    property var driver: ({})

    width: words.width + 18
    height: 24
    radius: Theme.rowRadius
    color: Theme.carbon
    border.width: 1
    border.color: Theme.line

    Row {
        id: words

        anchors.centerIn: parent
        spacing: 6

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 4
            height: 12
            radius: 2
            color: chip.driver.colour || Theme.slate
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            visible: chip.driver.place > 0
            role: "mono"
            size: 11
            color: Theme.slate
            text: `P${chip.driver.place}`
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "rowLabel"
            size: 12
            color: Theme.fog
            text: chip.driver.name || ""
        }
    }
}
