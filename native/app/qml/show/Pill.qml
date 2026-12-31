import QtQuick
import LibreCorsa.Native
import "../ui"

// A button of the show's, with the keys that do the same. It never has the focus: those keys belong to the show
Rectangle {
    id: pill

    property string text
    property bool primary: false
    property bool large: false
    /// ["key", its name] or ["pad", its button]
    property var keys: []

    signal clicked

    implicitWidth: words.width + (large ? 72 : 28)
    implicitHeight: large ? 56 : 36
    radius: height / 2
    color: primary ? (mouse.containsMouse ? Theme.voltHi : Theme.volt) : Theme.alpha(Theme.void_, 0.85)
    border.width: primary ? 0 : 1
    border.color: mouse.containsMouse ? Theme.alpha(Theme.chalk, 0.4) : Theme.keyline

    BoxShadow {
        visible: pill.primary
        anchors.fill: parent
        radius: pill.radius
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Row {
        id: words

        anchors.centerIn: parent
        spacing: pill.large ? 12 : 8

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "rowLabel"
            size: pill.large ? 18 : 13
            weight: pill.primary ? 700 : 600
            color: pill.primary ? Theme.void_ : mouse.containsMouse ? Theme.chalk : Theme.fog
            text: pill.text
        }
        Row {
            visible: pill.keys.length > 0
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Repeater {
                model: pill.keys

                Item {
                    id: key

                    required property var modelData
                    readonly property bool pad: modelData[0] === "pad"

                    width: pad ? button.width : cap.width
                    height: 22

                    KeyCap {
                        id: cap

                        visible: !key.pad
                        tone: pill.primary ? "ink" : "default"
                        text: key.pad ? "" : key.modelData[1]
                    }
                    PadGlyph {
                        id: button

                        visible: key.pad
                        button: key.pad ? key.modelData[1] : "a"
                        family: Navigation.family
                    }
                }
            }
        }
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: pill.clicked()
    }
}
