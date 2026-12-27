import QtQuick
import "../ui"
import "rows.js" as Defs

// What the gamepad says now, as the car gets it (the web's InputCheckCard)
Column {
    id: card

    required property QtObject bindings

    readonly property var texts: Defs.texts.inputCheck
    readonly property var live: bindings.livePad
    readonly property bool there: live.name !== undefined

    spacing: 12
    visible: there

    Row {
        spacing: 8

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            tone: "good"
            dot: "still"
            text: card.texts.connected
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "body"
            text: card.live.name || ""
        }
    }
    TrackMeter {
        objectName: "padSteer"
        width: card.width
        centred: true
        label: card.texts.steer
        colour: Theme.info
        value: card.live.stick || 0
    }
    TrackMeter {
        objectName: "padThrottle"
        width: card.width
        label: card.texts.throttle
        value: card.live.throttle || 0
    }
    TrackMeter {
        width: card.width
        label: card.texts.brake
        colour: Theme.brake
        value: card.live.brake || 0
    }
    TrackMeter {
        width: card.width
        visible: card.live.clutch !== undefined
        label: card.texts.clutch
        colour: Theme.azure
        value: card.live.clutch || 0
    }
}
