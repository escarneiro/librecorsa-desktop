import QtQuick

// A keyboard key's cap, for prompts inside a button (the kit's DemoKey)
Rectangle {
    id: cap

    property string text

    implicitHeight: 22
    implicitWidth: Math.max(22, label.implicitWidth + 12)
    radius: height / 2
    color: Theme.void_
    border.width: 1
    border.color: Theme.keyline

    UiText {
        id: label

        anchors.centerIn: parent
        role: "chipText"
        size: 10
        lineHeightFactor: 1
        color: Theme.chalk
        text: cap.text
    }
}
