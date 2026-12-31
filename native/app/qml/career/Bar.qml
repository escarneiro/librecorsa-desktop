import QtQuick
import "../ui"

// How far along something is
Rectangle {
    id: track

    property real share: 0
    property string tone: "info"

    height: 8
    radius: 4
    color: Theme.titanium
    clip: true

    Rectangle {
        width: parent.width * Math.max(0, Math.min(1, track.share))
        height: parent.height
        radius: 4
        color: ({ info: Theme.info, good: Theme.gain, warn: Theme.caution, bad: Theme.loss, neutral: Theme.fog })[track.tone] || Theme.info
    }
}
