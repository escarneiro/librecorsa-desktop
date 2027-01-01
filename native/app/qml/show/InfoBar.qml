import QtQuick
import "../ui"

// A broadcast's ribbon of short facts, the first on volt (the web's InfoBar): `items` as ShowModel's
ShowItem {
    id: bar

    property var items: []
    readonly property var tones: ({ chalk: Theme.chalk, info: Theme.info })
    readonly property var dots: ({ volt: Theme.volt, info: Theme.info, supersoft: Theme.purple, soft: Theme.crimson,
                                   medium: Theme.amber, hard: Theme.chalk, intermediate: Theme.green, wet: Theme.cyan })

    enters: "wipe"
    implicitWidth: cells.width
    implicitHeight: 42

    Rectangle {
        width: cells.width
        height: 42
        color: Theme.alpha(Theme.void_, 0.92)
        topRightRadius: 6

        Rectangle {
            width: parent.width - 6
            height: 2
            color: Theme.volt
        }
    }
    Row {
        id: cells

        Repeater {
            model: bar.items

            Rectangle {
                id: cell

                required property var modelData
                required property int index

                width: facts.width + 28
                height: 42
                color: index === 0 ? Theme.volt : "transparent"

                Rectangle {
                    visible: cell.index > 1
                    y: 2
                    width: 1
                    height: 40
                    color: Theme.line
                }
                Row {
                    id: facts

                    anchors.centerIn: parent
                    spacing: 6

                    Rectangle {
                        visible: cell.modelData.dot !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 8
                        radius: 4
                        color: bar.dots[cell.modelData.dot] ?? "transparent"
                    }
                    UiText {
                        objectName: "showFact"
                        anchors.verticalCenter: parent.verticalCenter
                        role: "mono"
                        size: 14
                        weight: cell.index === 0 ? 800 : 700
                        tracking: 0.04
                        color: cell.index === 0 ? Theme.void_ : bar.tones[cell.modelData.tone] ?? Theme.fog
                        text: cell.modelData.text
                    }
                }
            }
        }
    }
}
