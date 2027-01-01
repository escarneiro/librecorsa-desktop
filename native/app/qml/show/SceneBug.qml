import QtQuick
import "../ui"

// The plate at the picture's top left: where, and in volt which round (the web's SceneBug)
ShowItem {
    id: bug

    property string title
    property string line
    property string accent

    enters: "wipe"
    implicitWidth: plate.width
    implicitHeight: 38

    Rectangle {
        id: plate

        width: words.width + 36
        height: 38
        topRightRadius: Theme.rowRadius
        color: Theme.alpha(Theme.void_, 0.9)

        CardEdge {
            anchors.fill: parent
            thick: 2
            corner: Theme.rowRadius
        }
        Rectangle {
            width: 6
            height: parent.height
            color: Theme.volt
        }
        Row {
            id: words

            x: 20
            y: 1
            height: parent.height
            spacing: 10

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 18
                lineHeightFactor: 1
                text: bug.title
            }
            Repeater {
                model: [[bug.line, Theme.fog], [bug.accent, Theme.volt]].filter(it => it[0] !== "")

                Row {
                    id: more

                    required property var modelData

                    anchors.verticalCenter: parent?.verticalCenter
                    spacing: 10

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 14
                        color: Theme.line
                    }
                    UiText {
                        role: "mono"
                        size: 13
                        weight: 700
                        color: more.modelData[1]
                        text: more.modelData[0]
                    }
                }
            }
        }
    }
}
