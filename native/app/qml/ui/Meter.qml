import QtQuick

// A labelled 0 to 1 bar (the web's Meter): the label, an 8 px titanium track, the fill in its tone, the value
Item {
    id: meter

    property string label
    property real value: 0
    /// "neutral", "player", "info", "good", "best", "warn" or "bad"
    property string tone: "good"
    /// In place of the percentage
    property string detail
    property real labelWidth: 80

    readonly property real shown: Math.max(0, Math.min(1, isFinite(value) ? value : 0))
    readonly property color fill: ({
            neutral: Theme.fog,
            player: Theme.volt,
            info: Theme.info,
            good: Theme.gain,
            best: Theme.best,
            warn: Theme.caution,
            bad: Theme.loss
        })[tone] || Theme.gain

    implicitHeight: Math.max(name.height, figure.height)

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
        width: meter.width - x - 12 - figure.width
        height: 8
        radius: 4
        color: Theme.titanium
        clip: true

        Rectangle {
            width: parent.width
            height: parent.height
            radius: 4
            x: (meter.shown - 1) * parent.width
            color: meter.fill

            Behavior on x {
                NumberAnimation {
                    duration: Theme.moveMs
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.ease
                }
            }
        }
    }
    UiText {
        id: figure

        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        width: 56
        horizontalAlignment: Text.AlignRight
        role: "data"
        size: 12
        color: Theme.chalk
        text: meter.detail !== "" ? meter.detail : Math.round(meter.shown * 100) + "%"
    }
}
