pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native
import "../ui"
import "texts.js" as Texts

// The pause menu's Garage (the web's pause menu Garage panel): the Garage over the paused car, its changes on the car
// at once. B / Esc closes it (from a row, onto the pages first).
FocusScope {
    id: screen

    required property QtObject scene
    property string className
    property string classColour
    property var qualityBadges: ({})

    signal closed
    /// The assists row's Settings
    signal settingsAsked

    function open() {
        opener = Window.activeFocusItem;
        visible = true;
        forceActiveFocus();
        flick.contentY = 0;
        if (!nav.focusZone("garage-pages"))
            Qt.callLater(() => nav.focusZone("garage-pages"));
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
            if (nav.focusInZone("garage-pages") || !nav.focusZone("garage-pages"))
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
                    text: Texts.texts.title
                }
                Button {
                    id: closeButton

                    objectName: "garageClose"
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

            GarageSheet {
                objectName: "garageSheet"
                width: parent.width
                scene: screen.scene
                car: screen.scene.content.car || ({})
                className: screen.className
                classColour: screen.classColour
                qualityBadges: screen.qualityBadges
                // The car stays while paused: choosing another is the title screen's
                canChangeCar: false
                onOpenSettings: screen.settingsAsked()
            }

            PromptBar {
                width: parent.width
                prompts: [{ action: "move", label: "Move" }, { action: "adjust", label: "Change" }, { action: "back", label: "Back" }]
            }
        }
    }
}
