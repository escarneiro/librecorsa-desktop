import QtQuick
import LibreCorsa.Native
import "../ui"

// A way to bring content in, on the Mods panel: a sign, what it is, and a line on when to take it. A press takes it.
Item {
    id: tile

    property string icon
    property string title
    property string text
    property bool disabled: false

    signal clicked

    readonly property bool cursor: activeFocus
    /// Draws its own cursor ring
    readonly property bool ownRing: true

    function press() {
        UiSounds.cue(disabled ? "refuse" : "confirm", tile);
        if (!disabled)
            clicked();
    }

    implicitHeight: words.y + words.height + 18
    activeFocusOnTab: true
    opacity: disabled ? 0.4 : 1
    scale: mouse.pressed && !disabled ? 0.985 : 1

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

    Ring {
        partRadius: Theme.tileRadius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: tile.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.tileRadius
        color: mouse.containsMouse && !tile.disabled ? Theme.white(0.06) : Theme.white(0.03)
        border.width: tile.cursor ? 2 : 1
        border.color: tile.cursor ? Theme.volt : mouse.containsMouse && !tile.disabled ? Theme.keyline : Theme.line
    }
    Rectangle {
        id: sign

        x: 18
        y: 18
        width: 44
        height: 44
        radius: Theme.rowRadius
        color: tile.cursor ? Theme.volt : Theme.titanium

        Icon {
            anchors.centerIn: parent
            name: tile.icon
            size: 22
            colour: tile.cursor ? Theme.void_ : Theme.chalk
        }
    }
    Column {
        id: words

        x: 18
        y: sign.y + sign.height + 14
        width: parent.width - 36
        spacing: 4

        UiText {
            width: parent.width
            role: "title"
            size: 18
            lineHeightFactor: 1.2
            wrapMode: Text.Wrap
            text: tile.title
        }
        UiText {
            width: parent.width
            role: "hint"
            wrapMode: Text.Wrap
            text: tile.text
        }
    }
    MouseArea {
        id: mouse

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: tile.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
        onClicked: {
            tile.forceActiveFocus();
            tile.press();
        }
    }
}
