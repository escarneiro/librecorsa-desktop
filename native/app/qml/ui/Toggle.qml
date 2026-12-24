import QtQuick
import LibreCorsa.Native

// The 30 by 56 switch (the web's Toggle): on is a chalk track with a void knob, off a titanium track with a slate knob,
// and the state written beside it. Enter or Space flips it.
Item {
    id: toggle

    property bool checked: false
    property string onLabel: "On"
    property string offLabel: "Off"
    property bool hideState: false
    property bool disabled: false
    /// In a SettingRow, which draws the cursor
    property bool inRow: false
    property bool forceCursor: false

    signal toggled(bool checked)

    function flip() {
        UiSounds.cue(disabled ? "refuse" : checked ? "toggleOff" : "toggleOn", toggle);
        if (!disabled)
            toggled(!checked);
    }

    implicitWidth: (hideState ? 0 : stateWord.width + 10) + 56
    implicitHeight: 30
    activeFocusOnTab: true

    Keys.onReturnPressed: flip()
    Keys.onEnterPressed: flip()
    Keys.onSpacePressed: flip()

    UiText {
        id: stateWord

        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(24, implicitWidth)
        horizontalAlignment: Text.AlignRight
        role: "chipText"
        color: Theme.slate
        text: toggle.checked ? toggle.onLabel : toggle.offLabel
        visible: !toggle.hideState
    }

    Item {
        id: track

        anchors.right: parent.right
        width: 56
        height: 30
        opacity: toggle.disabled ? 0.4 : 1

        Ring {
            partRadius: 15
            offset: 3
            thickness: 2
            colour: Theme.volt
            visible: (toggle.forceCursor || (toggle.activeFocus && Navigation.focusShown)) && !toggle.inRow
        }
        Rectangle {
            anchors.fill: parent
            radius: 15
            color: toggle.checked ? (mouse.pressed ? Theme.fog : Theme.chalk) : (mouse.pressed ? Theme.carbon : Theme.titanium)
            border.width: toggle.checked ? 0 : 1
            border.color: mouse.containsMouse ? Theme.keyline : Theme.line

            Behavior on color {
                ColorAnimation {
                    duration: Theme.stateMs
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.ease
                }
            }
        }
        Rectangle {
            x: toggle.checked ? 31 : 5
            y: 5
            width: 20
            height: 20
            radius: 10
            color: toggle.checked ? Theme.void_ : Theme.slate

            Behavior on x {
                NumberAnimation {
                    duration: Theme.moveMs
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.ease
                }
            }
        }
        MouseArea {
            id: mouse

            anchors.fill: parent
            anchors.margins: -4
            hoverEnabled: true
            cursorShape: toggle.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
            onClicked: {
                toggle.forceActiveFocus();
                toggle.flip();
            }
        }
    }
}
