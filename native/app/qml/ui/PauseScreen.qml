pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native

// A page of the pause menu's (the web's pause menu panels): over the paused car, which is dimmed and blurred behind
// it, with a heading and Close. B / Esc closes it, from a part outside `firstZone` onto that first.
FocusScope {
    id: screen

    property string title
    /// Close's objectName
    property string closeName
    /// Where the cursor starts
    property string firstZone
    property var prompts: []
    default property alias content: body.data

    signal closed

    function open() {
        opener = Window.activeFocusItem;
        visible = true;
        forceActiveFocus();
        flick.contentY = 0;
        if (!nav.focusZone(screen.firstZone))
            Qt.callLater(() => nav.focusZone(screen.firstZone));
    }
    function close() {
        visible = false;
        if (opener)
            opener.forceActiveFocus();
        opener = null;
        screen.closed();
    }
    /// Where the focus was: it goes back there on closing
    property Item opener: null

    // Kept in view: the scroll follows the cursor
    function keepInView(item) {
        if (!item || !isInside(item, flick.contentItem))
            return;
        const box = item.mapToItem(flick.contentItem, 0, 0, item.width, item.height);
        const margin = 24;
        if (box.y - margin < flick.contentY)
            flick.contentY = Math.max(0, box.y - margin);
        else if (box.y + box.height + margin > flick.contentY + flick.height)
            flick.contentY = Math.min(flick.contentHeight - flick.height, box.y + box.height + margin - flick.height);
    }
    function isInside(item, outer) {
        for (let p = item; p; p = p.parent)
            if (p === outer)
                return true;
        return false;
    }
    Connections {
        target: screen.Window.window
        function onActiveFocusItemChanged() {
            if (screen.visible)
                screen.keepInView(screen.Window.activeFocusItem);
        }
    }

    visible: false
    anchors.fill: parent
    z: 890

    // What is behind, dimmed and blurred
    GlassArea {
        anchors.fill: parent
        visible: screen.visible
    }
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(Theme.void_.r, Theme.void_.g, Theme.void_.b, 0.9)
        MouseArea {
            anchors.fill: parent
            onWheel: w => w.accepted = false
        }
    }

    FocusNav {
        id: nav

        root: screen
        enabled: screen.visible && screen.activeFocus
        autoFocus: false
        rowReset: true
        onBack: {
            if (nav.focusInZone(screen.firstZone) || !nav.focusZone(screen.firstZone))
                screen.close();
        }
    }

    Flickable {
        id: flick

        anchors.fill: parent
        anchors.topMargin: 24
        anchors.bottomMargin: 16
        contentWidth: width
        contentHeight: page.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Controls.ScrollBar.vertical: Controls.ScrollBar {}

        Column {
            id: page

            x: Math.max(40, (flick.width - width) / 2)
            width: Math.min(1100, flick.width - 80)
            spacing: 20

            // Header: the title and Close
            Item {
                width: parent.width
                height: Math.max(heading.height, closeButton.height) + 17

                UiText {
                    id: heading

                    anchors.verticalCenter: closeButton.verticalCenter
                    role: "h1"
                    text: screen.title
                }
                Button {
                    id: closeButton

                    objectName: screen.closeName
                    anchors.right: parent.right
                    variant: "ghost"
                    size: "sm"
                    icon: "close"
                    text: "Close"
                    prompt: Navigation.pad ? "" : "Esc"
                    padPrompt: "b"
                    Nav.skip: true
                    onClicked: screen.close()
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }

            Column {
                id: body

                width: parent.width
                spacing: 20
            }

            PromptBar {
                width: parent.width
                prompts: screen.prompts
            }
        }
    }
}
