import QtQuick
import QtQuick.Controls.Basic as Controls
import LibreCorsa.Native
import "../ui"

// A dialog over the career's screen (the web's Modal): a heading with Close, a body that scrolls, and a footer that
// stays. Esc / B closes it, unless `mustAnswer`.
Controls.Popup {
    id: modal

    property string title
    property bool wide: false
    property bool mustAnswer: false
    property bool closable: !mustAnswer
    property alias subtitle: under.data
    default property alias content: body.data
    property alias footer: foot.data
    property Item opener

    /// Closed by its own Close, Esc or a press outside
    signal dismissed

    function dismiss() {
        close();
        dismissed();
    }
    function start() {
        if (!nav.focusZone("modalMain") && !nav.focusZone("modalFoot"))
            closeButton.forceActiveFocus();
    }

    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(wide ? 840 : 580, (parent ? parent.width : 580) - 32)
    height: Math.min(implicitHeight, (parent ? parent.height : 600) - 32)
    padding: 0
    modal: true
    focus: true
    closePolicy: Controls.Popup.NoAutoClose

    onAboutToShow: {
        opener = parent && parent.Window.window ? parent.Window.activeFocusItem : null;
        scroll.contentY = 0;
    }
    onOpened: {
        UiSounds.cue("open", sheet);
        // Its parts are there a step later
        Qt.callLater(modal.start);
    }
    onClosed: {
        UiSounds.cue("close", sheet);
        if (opener && opener.visible && opener.enabled)
            opener.forceActiveFocus(Qt.OtherFocusReason);
    }

    Controls.Overlay.modal: Rectangle {
        color: Theme.alpha(Theme.void_, 0.8)
    }

    background: Rectangle {
        radius: Theme.sheetRadius
        color: Qt.rgba(12 / 255, 14 / 255, 20 / 255, 0.98)
        border.width: 1
        border.color: Theme.white(0.09)
    }

    contentItem: FocusScope {
        id: sheet

        implicitHeight: head.height + body.height + 32 + (foot.children.length > 0 ? footer.height : 0)

        Keys.onPressed: event => event.accepted = nav.takeKey(event.key, event.modifiers, event.isAutoRepeat)

        FocusNav {
            id: nav

            root: sheet
            enabled: modal.opened
            autoFocus: false
            onBack: if (modal.closable)
                modal.dismiss()
        }
        Connections {
            target: sheet.Window.window
            function onActiveFocusItemChanged() {
                const item = modal.opened ? sheet.Window.activeFocusItem : null;
                if (item)
                    scroll.keep(item);
            }
        }

        Item {
            id: head

            width: parent.width
            height: Math.max(36, words.height) + 32

            Column {
                id: words

                x: 24
                y: 16
                width: parent.width - 48 - 44
                spacing: 8

                UiText {
                    width: parent.width
                    role: "h2"
                    wrapMode: Text.Wrap
                    text: modal.title
                }
                Flow {
                    id: under

                    width: parent.width
                    spacing: 8
                    visible: children.length > 0
                }
            }
            IconButton {
                id: closeButton

                visible: modal.closable
                anchors.right: parent.right
                anchors.rightMargin: 24
                y: 14
                size: "sm"
                icon: "close"
                label: "Close"
                onClicked: modal.dismiss()
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
        Flickable {
            id: scroll

            function keep(item) {
                let inside = false;
                for (let p = item; p; p = p.parent)
                    inside = inside || p === contentItem;
                if (!inside)
                    return;
                const box = item.mapToItem(contentItem, 0, 0, item.width, item.height);
                if (box.y - 20 < contentY)
                    contentY = Math.max(0, box.y - 20);
                else if (box.y + box.height + 20 > contentY + height)
                    contentY = Math.min(Math.max(0, contentHeight - height), box.y + box.height + 20 - height);
            }

            y: head.height
            width: parent.width
            height: parent.height - y - (footer.visible ? footer.height : 0)
            contentWidth: width
            contentHeight: body.height + 32
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Controls.ScrollBar.vertical: Controls.ScrollBar {}

            Column {
                id: body

                x: 24
                y: 16
                width: scroll.width - 48
                spacing: 16
            }
        }
        Item {
            id: footer

            visible: foot.children.length > 0
            y: parent.height - height
            width: parent.width
            height: foot.childrenRect.height + 25

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Item {
                id: foot

                Nav.zone: "modalFoot"
                x: 24
                y: 13
                width: parent.width - 48
                height: childrenRect.height
            }
        }
    }
}
