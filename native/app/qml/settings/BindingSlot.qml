import QtQuick
import "../ui"

// A place for one key or button: what is there, or a plus; pressed, it waits for another. The cross takes it away.
Row {
    id: slot

    /// "" for an empty one
    property string text
    property bool listening: false
    /// What it says while it waits
    property string askText
    property string clearLabel
    property bool clearable: true
    property real buttonWidth: 112
    /// Room for the cross where there is none, so the places line up
    property bool aligned: true
    readonly property bool bound: text !== ""

    signal asked
    signal cleared

    spacing: 4

    Button {
        id: button

        objectName: "slot"
        width: slot.listening && slot.aligned ? slot.buttonWidth + 40 : Math.max(slot.buttonWidth, slot.aligned ? 0 : implicitWidth)
        size: "sm"
        variant: slot.listening ? "primary" : "secondary"
        icon: slot.listening || slot.bound ? "" : "add"
        text: slot.listening ? slot.askText : slot.text
        onClicked: slot.asked()
    }
    IconButton {
        objectName: "clear"
        visible: slot.bound && slot.clearable && !slot.listening
        size: "sm"
        icon: "close"
        label: slot.clearLabel
        onClicked: {
            // It goes with what it takes away
            button.forceActiveFocus();
            slot.cleared();
        }
    }
    Item {
        visible: slot.aligned && !slot.listening && !(slot.bound && slot.clearable)
        width: 36
        height: 36
    }
}
