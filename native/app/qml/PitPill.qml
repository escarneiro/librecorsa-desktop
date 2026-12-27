import QtQuick
import "garage"
import "ui"

// How a pit stop goes, at the HUD's top centre (the web's PitStopOverlay.tsx): the call on the way in, the limiter and
// the way to the box in the lane, the crew's countdown, and the green light out. Outside the lane only a limiter that
// the driver switched on. `pit` is HudModel's.
Item {
    id: pill

    required property var pit
    readonly property bool working: (pit.work ?? -1) >= 0
    readonly property var tones: ({ neutral: Theme.alpha(Theme.fog, 0.4), info: Theme.alpha(Theme.info, 0.6), good: Theme.alpha(Theme.gain, 0.7),
                                    warn: Theme.alpha(Theme.caution, 0.6), bad: Theme.alpha(Theme.loss, working ? 0.6 : 0.7) })

    visible: pit.badge !== undefined
    width: Math.max(working ? 256 : 240, words.implicitWidth + (side.visible || key.visible ? 12 + ends.width : 0) + 20)
    height: working ? 43 : 32

    BoxShadow {
        anchors.fill: parent
        radius: Theme.rowRadius
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.rowRadius
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: pill.tones[pill.pit.ring ?? "neutral"]
    }
    Row {
        id: words

        x: 10
        y: 6
        height: 20
        spacing: 12

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            tone: pill.pit.tone ?? "neutral"
            variant: pill.pit.tone === "neutral" ? "soft" : "solid"
            size: "sm"
            icon: pill.pit.done ? "success" : "pitLane"
            text: pill.pit.badge ?? ""
        }
        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            CompoundGlyph {
                anchors.verticalCenter: parent.verticalCenter
                visible: pill.working
                width: 15
                height: 15
                compound: pill.pit.compound ?? ""
            }
            UiText {
                objectName: "pitLine"
                anchors.verticalCenter: parent.verticalCenter
                role: "title"
                size: 15
                lineHeightFactor: 1
                color: pill.pit.urgent ? Theme.caution : Theme.chalk
                text: pill.pit.line ?? ""
            }
        }
    }
    Row {
        id: ends

        anchors.right: parent.right
        anchors.rightMargin: 10
        y: 6
        height: 20
        spacing: 12

        UiText {
            id: side

            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            role: "data"
            size: pill.pit.tone === "warn" ? 11 : 12
            color: pill.pit.fault ? Theme.loss : pill.pit.tone === "warn" ? Theme.fog : Theme.chalk
            text: pill.pit.side ?? ""
        }
        UiText {
            id: key

            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            role: "data"
            size: 11
            color: Theme.fog
            text: pill.pit.key ?? ""
        }
    }
    // The crew's work, from left to right
    Rectangle {
        visible: pill.working
        x: 10
        y: 31
        width: parent.width - 20
        height: 4
        radius: 2
        color: Theme.titanium

        Rectangle {
            width: parent.width * Math.max(0, pill.pit.work ?? 0)
            height: 4
            radius: 2
            color: Theme.loss
        }
    }
}
