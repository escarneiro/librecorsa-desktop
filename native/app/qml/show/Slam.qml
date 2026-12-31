import QtQuick
import "../ui"

// A large name between two strokes, over a ribbon of facts
Column {
    id: slam

    property string text
    property real size: 92
    property var items: []
    property int after: 0

    spacing: 16

    component Stroke: Item {
        id: stroke

        property real shown: 0

        width: slam.size > 80 ? 120 : 64
        height: 4
        anchors.verticalCenter: parent?.verticalCenter

        Entrance {
            of: stroke
            lasts: 480
        }
        Rectangle {
            width: parent.width * stroke.shown
            height: 4
            antialiasing: true
            color: Theme.volt
            transform: Matrix4x4 {
                matrix: Qt.matrix4x4(1, -0.25, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
            }
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 20

        Stroke {}
        ShowItem {
            enters: "title"
            width: words.implicitWidth + 8
            height: words.height

            UiText {
                id: words

                objectName: "showSlam"
                role: "disp"
                size: slam.size
                lineHeightFactor: 0.9
                style: Text.Raised
                styleColor: Theme.alpha(Theme.void_, 0.6)
                text: slam.text
            }
        }
        Stroke {}
    }
    InfoBar {
        anchors.horizontalCenter: parent.horizontalCenter
        items: slam.items
        after: slam.after
    }
}
