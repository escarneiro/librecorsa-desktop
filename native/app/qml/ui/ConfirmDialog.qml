import QtQuick
import LibreCorsa.Native
import QtQuick.Controls.Basic as Controls

// Asks before a destructive action (the web's ConfirmDialog): a small sheet over the dimmed window with the question,
// one sentence, and the safe and danger buttons. The focus starts on the safe one and goes back to the opener on
// close; Esc, B and a press beside the sheet dismiss it. `info` explains something instead: the icon in info, the
// acknowledgement a primary button with the focus, the other choice a ghost one. While open it runs its own menu
// navigation, so the screen below takes no input.
Controls.Popup {
    id: dialog

    property string title
    property string text
    /// The destructive action's label, a verb ("Reset bindings"); for `info`, the acknowledgement ("Got it")
    property string confirmLabel
    property string cancelLabel: "Cancel"
    /// "danger" or "info"
    property string tone: "danger"
    /// Beside the question, 24 px
    property string icon

    signal confirmed
    /// The cancel button, and Esc, B and a press beside the sheet
    signal cancelled

    readonly property bool info: tone === "info"
    property Item opener

    parent: Controls.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(416, (parent ? parent.width : 416) - 32)
    padding: 24
    modal: true
    focus: true
    closePolicy: Controls.Popup.CloseOnPressOutside

    onAboutToShow: {
        opener = parent && parent.Window.window ? parent.Window.activeFocusItem : null;
        // On the safe choice each time: the sheet would keep the focus on the one taken the last time
        (info ? confirm : cancel).focus = true;
    }
    onOpened: UiSounds.cue("open", sheet)
    // Closed by a press outside: as Esc
    onClosed: {
        if (!closing) {
            UiSounds.cue("close", sheet);
            cancelled();
        }
        closing = false;
        if (opener && opener.visible && opener.enabled)
            opener.forceActiveFocus(Qt.OtherFocusReason);
    }
    property bool closing: false

    /// Closes, then emits "confirmed" or "cancelled"
    function finish(name) {
        closing = true;
        close();
        dialog[name]();
    }

    Controls.Overlay.modal: Rectangle {
        color: Theme.alpha(Theme.void_, 0.7)
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: 200
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
            NumberAnimation {
                target: rise
                property: "y"
                from: 8
                to: 0
                duration: 200
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.ease
            }
        }
    }
    exit: Transition {}

    background: Item {
        transform: Translate {
            id: rise
        }

        BoxShadow {
            anchors.fill: parent
            radius: Theme.sheetRadius
            offsetY: Theme.sheetShadow.y
            blur: Theme.sheetShadow.blur
            colour: Theme.sheetShadow.colour
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.sheetRadius
            color: Qt.rgba(12 / 255, 14 / 255, 20 / 255, 0.76)
            border.width: 1
            border.color: Theme.white(0.09)
        }
        BoxShadow {
            anchors.fill: parent
            anchors.margins: 1
            radius: Theme.sheetRadius - 1
            offsetY: 1
            colour: Theme.white(0.07)
            inset: true
        }
    }

    contentItem: FocusScope {
        id: sheet

        implicitHeight: column.implicitHeight
        transform: Translate {
            y: rise.y
        }

        // A popup keeps every key that bubbles up to it: what the buttons leave goes to the dialog's navigation
        Keys.onPressed: event => event.accepted = dialogNav.takeKey(event.key, event.modifiers, event.isAutoRepeat)

        FocusNav {
            id: dialogNav

            root: sheet
            enabled: dialog.opened
            onBack: {
                UiSounds.cue("close", sheet);
                dialog.finish("cancelled");
            }
        }

        Column {
            id: column

            width: parent.width
            spacing: 16

            Row {
                width: parent.width
                spacing: 12

                Icon {
                    id: mark

                    y: 1
                    name: dialog.icon
                    size: 24
                    colour: dialog.info ? Theme.info : Theme.crimson
                    visible: dialog.icon !== ""
                }
                Column {
                    width: parent.width - (mark.visible ? mark.width + 12 : 0)
                    spacing: 8

                    UiText {
                        width: parent.width
                        role: "h3"
                        size: 20
                        text: dialog.title
                        wrapMode: Text.Wrap
                    }
                    UiText {
                        width: parent.width
                        role: "body"
                        text: dialog.text
                        wrapMode: Text.Wrap
                    }
                }
            }
            Item {
                width: parent.width
                height: buttons.height + 4

                Row {
                    id: buttons

                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 10

                    Button {
                        id: cancel

                        visible: dialog.cancelLabel !== ""
                        variant: dialog.info ? "ghost" : "secondary"
                        text: dialog.cancelLabel
                        Nav.entry: !dialog.info
                        onClicked: dialog.finish("cancelled")
                    }
                    Button {
                        id: confirm

                        variant: dialog.info ? "primary" : "danger"
                        text: dialog.confirmLabel
                        Nav.entry: dialog.info
                        onClicked: dialog.finish("confirmed")
                    }
                }
            }
        }
    }
}
