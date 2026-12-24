import QtQuick
import LibreCorsa.Native

// A round button holding one icon, in the same variants as Button: `md` 44 px, `sm` 36 px
Item {
    id: button

    property string variant: "ghost"
    property string size: "md"
    /// A lucide icon (Icon.qml)
    property string icon
    /// What it does, as the web's aria-label
    property string label
    property bool forceCursor: false

    signal clicked

    readonly property bool cursor: activeFocus || forceCursor

    function press() {
        if (!enabled)
            return;
        UiSounds.cue("confirm", button);
        clicked();
    }

    implicitWidth: size === "sm" ? 36 : 44
    implicitHeight: implicitWidth
    activeFocusOnTab: true
    opacity: !enabled ? 0.4 : 1
    scale: mouse.pressed && enabled ? 0.96 : 1

    Behavior on scale {
        NumberAnimation {
            duration: Theme.stateMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.ease
        }
    }

    Keys.onReturnPressed: press()
    Keys.onEnterPressed: press()
    Keys.onSpacePressed: press()

    ButtonFace {
        id: face

        variant: button.variant
        cursor: button.cursor
        outlineShown: button.forceCursor || Navigation.focusShown
        hovered: mouse.containsMouse
        pressed: mouse.pressed
        disabled: !button.enabled
    }

    Icon {
        anchors.centerIn: parent
        name: button.icon
        size: button.size === "sm" ? 16 : 20
        colour: face.ink
    }

    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.press()
    }
}
