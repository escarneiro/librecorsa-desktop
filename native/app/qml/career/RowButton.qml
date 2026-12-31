import QtQuick
import LibreCorsa.Native
import "../ui"

// A wide row that opens something: what is in it is its owner's
Rectangle {
    id: row

    property bool still: false
    property bool lit: false
    property color ground: Theme.well
    readonly property bool cursor: activeFocus
    readonly property bool ownRing: true

    signal clicked

    function press() {
        if (still)
            return;
        UiSounds.cue("confirm", row);
        clicked();
    }

    radius: Theme.rowRadius
    color: mouse.containsMouse && !still ? Theme.white(0.05) : lit ? Theme.titanium : ground
    border.width: cursor ? 2 : 1
    border.color: cursor ? Theme.volt : lit ? Theme.alpha(Theme.chalk, 0.6) : Theme.line
    activeFocusOnTab: !still

    Keys.onReturnPressed: press()
    Keys.onEnterPressed: press()
    Keys.onSpacePressed: press()

    MouseArea {
        id: mouse

        anchors.fill: parent
        enabled: !row.still
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.press()
    }
}
