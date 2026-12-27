pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// The grid that qualifying made, while it stands before the lights: place, driver and lap, the player's in volt (the
// web's QualifyingHud.tsx). `rows` is RaceModel's `qualifiers`.
Item {
    id: grid

    required property var rows

    visible: rows.length > 0
    width: 248
    height: rows.length * 24 + 16

    BoxShadow {
        anchors.fill: parent
        radius: Theme.cardRadius
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.cardRadius
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: Theme.alpha(Theme.chalk, 0.1)
    }
    Column {
        x: 12
        y: 8
        width: parent.width - 24

        Repeater {
            model: grid.rows

            Item {
                id: row

                required property int index
                required property var modelData
                readonly property color ink: modelData.player ? Theme.volt : Theme.chalk

                width: parent.width
                height: 24

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 12
                    color: Theme.slate
                    text: row.index + 1
                }
                UiText {
                    x: 32
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 12
                    tracking: 0.1
                    color: row.ink
                    text: row.modelData.code
                }
                UiText {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 12
                    color: row.ink
                    text: row.modelData.lap
                }
            }
        }
    }
}
