import QtQuick
import LibreCorsa.Native

// A "More" / "Less" row that reveals advanced rows inline, above it, the chevron turning as it opens (the web's
// Disclosure). Opened from the keys or a pad, the focus moves onto the first revealed row. It starts closed.
Column {
    id: disclosure

    /// The rows it reveals
    default property alias content: panel.data
    property string moreLabel: "More"
    property string lessLabel: "Less"
    /// How many rows it holds, said after the closed label ("More (3)")
    property int count: 0
    property bool forceCursor: false
    property bool open: false

    spacing: 4

    Column {
        id: panel

        width: parent.width
        spacing: 4
        visible: disclosure.open
    }

    Item {
        id: button

        // A click from Enter or a pad's A moves the focus in
        function press() {
            UiSounds.cue("confirm", button);
            const moveIn = !disclosure.open && Navigation.focusShown;
            disclosure.open = !disclosure.open;
            if (moveIn)
                Qt.callLater(() => Navigation.focusFirst(panel));
        }

        readonly property bool cursor: disclosure.forceCursor || (activeFocus && Navigation.focusShown)

        x: -8
        width: parent.width + 16
        height: 44
        activeFocusOnTab: true

        Keys.onReturnPressed: press()
        Keys.onEnterPressed: press()
        Keys.onSpacePressed: press()

        Ring {
            partRadius: Theme.rowRadius
            offset: 1
            thickness: 2
            colour: Theme.volt
            visible: button.cursor
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.rowRadius
            color: button.cursor ? Theme.alpha(Theme.volt, 0.06)
                 : mouse.pressed ? Theme.white(0.02)
                 : mouse.containsMouse ? Theme.white(0.04) : "transparent"

            Behavior on color {
                ColorAnimation {
                    duration: Theme.moveMs
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.ease
                }
            }
        }
        Row {
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "expand"
                size: 16
                colour: label.color
                rotation: disclosure.open ? 180 : 0

                Behavior on rotation {
                    NumberAnimation {
                        duration: 200
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.ease
                    }
                }
            }
            UiText {
                id: label

                anchors.verticalCenter: parent.verticalCenter
                size: 14
                weight: 600
                color: mouse.containsMouse ? Theme.chalk : Theme.slate
                text: disclosure.open ? disclosure.lessLabel : disclosure.moreLabel
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: -2
                role: "mono"
                size: 14
                weight: 600
                color: Theme.slate
                text: "(" + disclosure.count + ")"
                visible: !disclosure.open && disclosure.count > 0
            }
        }
        MouseArea {
            id: mouse

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: button.press()
        }
    }
}
