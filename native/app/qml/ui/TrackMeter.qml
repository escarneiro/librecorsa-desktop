import QtQuick

// A live input's bar on a dark track (the web's TrackMeter, setup-ui.tsx): 0 to 1 from the left, or -1 to 1 from the
// middle for steering. It follows the hand: no easing.
Item {
    id: meter

    property string label
    property real value: 0
    property color colour: Theme.throttle
    property bool centred: false
    /// In place of the percentage
    property string detail
    property bool compact: false

    readonly property real shown: Math.max(centred ? -1 : 0, Math.min(1, isFinite(value) ? value : 0))
    readonly property real labelWidth: compact ? 72 : 84
    readonly property real figureWidth: compact ? 56 : 74

    implicitHeight: Math.max(name.height, figure.height, 10)

    UiText {
        id: name

        anchors.verticalCenter: parent.verticalCenter
        width: meter.labelWidth
        role: "lbl"
        text: meter.label
        elide: Text.ElideRight
    }
    Rectangle {
        id: track

        anchors.verticalCenter: parent.verticalCenter
        x: meter.labelWidth + 12
        width: Math.max(0, meter.width - x - 12 - meter.figureWidth)
        height: 10
        radius: 5
        color: Theme.void_

        Rectangle {
            objectName: "fill"
            readonly property real half: track.width / 2

            x: !meter.centred ? 0 : meter.shown < 0 ? half * (1 + meter.shown) : half
            width: meter.centred ? Math.abs(meter.shown) * half : meter.shown * track.width
            height: parent.height
            radius: 5
            color: meter.colour
        }
        Rectangle {
            visible: meter.centred
            x: Math.round(track.width / 2)
            width: 1
            height: parent.height
            color: Theme.alpha(Theme.chalk, 0.5)
        }
        Rectangle {
            anchors.fill: parent
            radius: 5
            color: "transparent"
            border.width: 1
            border.color: Theme.line
        }
    }
    UiText {
        id: figure

        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        width: meter.figureWidth
        horizontalAlignment: Text.AlignRight
        role: "data"
        size: 12
        color: Math.abs(meter.shown) < 0.005 ? Theme.slate : meter.centred ? meter.colour : Theme.chalk
        text: meter.detail !== "" ? meter.detail
            : meter.centred ? (meter.shown >= 0 ? "+" : "−") + Math.abs(Math.round(meter.shown * 100)) : Math.round(meter.shown * 100) + "%"
    }
}
