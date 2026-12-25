import QtQuick

// A keyboard key (the web's prompts/KeyCap): a 22 px pill with the key's name in chip text, or an arrow key drawn.
// The "ink" tone is for a cap inside a volt button. One cap per key.
Rectangle {
    id: cap

    property string text
    /// "up", "down", "left" or "right": the arrow drawn instead of a name
    property string arrow
    /// "default", or "ink" inside a volt button
    property string tone: "default"
    /// 11 px in prompts; a button's own prompt (the kit's DemoKey) is 10
    property real textSize: 11
    /// Each side of the name: 6 px inside a 1 px border in prompts; the kit's DemoKey draws its edge inside, so 6
    property real sidePadding: 7

    readonly property var arrowIcon: ({ up: "keyUp", down: "keyDown", left: "keyLeft", right: "keyRight" })

    implicitHeight: 22
    implicitWidth: arrow !== "" ? 22 : Math.max(22, label.implicitWidth + 2 * sidePadding)
    radius: height / 2
    color: Theme.void_
    border.width: 1
    // Squared, in a scaled HUD: an edge between two pixels would be lost
    antialiasing: true
    border.color: tone === "ink" ? Theme.void_ : Theme.keyline

    UiText {
        id: label

        anchors.centerIn: parent
        visible: cap.arrow === ""
        role: "chipText"
        size: cap.textSize
        lineHeightFactor: 1
        color: cap.tone === "ink" ? Theme.volt : Theme.chalk
        text: cap.text
    }
    Icon {
        anchors.centerIn: parent
        visible: cap.arrow !== ""
        name: cap.arrowIcon[cap.arrow] || ""
        size: 12
        colour: cap.tone === "ink" ? Theme.volt : Theme.chalk
    }
}
