import QtQuick
import "../ui"

// The line under a table of keys or buttons (the web's StatusPill): what it waits for, or what the last press did
Rectangle {
    id: line

    property string text
    /// "live" while it waits, "info" or "idle"
    property string tone: "idle"

    implicitHeight: Math.max(36, words.height + 12)
    radius: Theme.rowRadius
    color: Theme.void_
    border.width: 1
    border.color: tone === "live" ? Theme.alpha(Theme.volt, 0.35) : tone === "info" ? Theme.line : Theme.alpha(Theme.line, 0.6)

    StatusDot {
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        colour: line.tone === "live" ? Theme.cyan : Theme.slate
        live: line.tone === "live"
    }
    UiText {
        id: words

        objectName: "bindingStatus"
        x: 28
        width: parent.width - 40
        anchors.verticalCenter: parent.verticalCenter
        role: "hint"
        wrapMode: Text.Wrap
        color: line.tone === "live" ? Theme.chalk : line.tone === "info" ? Theme.fog : Theme.slate
        text: line.text
    }
}
