import QtQuick

// One toast (the web's Toast): a pill with the tone's icon and one line. The tone shows by icon and hairline, never by
// fill.
Item {
    id: toast

    /// "neutral", "info", "good", "warn" or "bad"
    property string tone: "neutral"
    property string text
    /// In place of the tone's
    property string icon: look.icon
    /// Room kept at its end for buttons laid over it
    property real endRoom: 0

    readonly property var looks: ({
            neutral: { icon: "info", colour: Theme.slate, edge: Theme.line },
            info: { icon: "info", colour: Theme.info, edge: Theme.alpha(Theme.info, 0.5) },
            good: { icon: "success", colour: Theme.gain, edge: Theme.alpha(Theme.gain, 0.5) },
            warn: { icon: "warning", colour: Theme.caution, edge: Theme.alpha(Theme.caution, 0.5) },
            bad: { icon: "error", colour: Theme.loss, edge: Theme.alpha(Theme.loss, 0.5) }
        })
    readonly property var look: looks[tone] || looks.neutral

    implicitWidth: 14 + 20 + 10 + line.implicitWidth + 20
    implicitHeight: Math.max(44, line.height + 12)

    BoxShadow {
        anchors.fill: parent
        radius: height / 2
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.alpha(Theme.carbon, 0.95)
        border.width: 1
        border.color: toast.look.edge
    }
    Icon {
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        name: toast.icon
        size: 20
        colour: toast.look.colour
    }
    UiText {
        id: line

        x: 14 + 20 + 10
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, toast.width - x - 20 - toast.endRoom)
        size: 14
        weight: 600
        lineHeightFactor: 1.375
        color: Theme.chalk
        text: toast.text
        wrapMode: Text.Wrap
    }
}
