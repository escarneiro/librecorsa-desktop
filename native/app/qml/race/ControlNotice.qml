import QtQuick
import "../ui"

// What race control and the track limits say at the HUD's top centre: a decision's badge, its words and how far it is
// to the next penalty; what is to be given back, and until when; or only that the car is off the track (the web's
// RaceControlBanner.tsx and RaceIncidentFeed.tsx). `call` is HudModel's `limits` or RaceModel's `call`.
Item {
    id: notice

    required property var call
    /// One line, without the detail
    property bool slim: false

    readonly property string kind: call.kind ?? ""
    readonly property bool owes: kind === "giveBack"
    readonly property bool off: kind === "offTrack"
    readonly property color ring: ({
        warn: Theme.alpha(Theme.caution, 0.6),
        bad: Theme.alpha(Theme.loss, 0.7),
        good: Theme.alpha(Theme.gain, 0.6)
    })[call.tone] ?? Theme.white(0.07)

    visible: kind !== ""
    width: owes ? Math.max(slim ? 0 : 240, debt.width + 20) : words.width + (slim ? 14 : 20)
    height: owes ? debt.height + (slim ? 8 : 14) : Math.max(slim ? 28 : off ? 32 : 36, words.height + (slim ? 4 : 8))

    /// How far it is to the next penalty
    component Toll: Item {
        anchors.verticalCenter: parent.verticalCenter
        visible: digits.text !== "" || dots.count > 0
        implicitWidth: digits.text !== "" ? digits.implicitWidth : pips.implicitWidth
        implicitHeight: digits.text !== "" ? digits.implicitHeight : 8

        UiText {
            id: digits

            role: "data"
            size: 12
            lineHeightFactor: 1
            color: Theme.caution
            text: notice.call.points ?? ""
        }
        Row {
            id: pips

            spacing: 4

            Repeater {
                id: dots

                model: notice.call.pips ?? 0

                Rectangle {
                    required property int index
                    readonly property bool lit: index < notice.call.filled

                    width: 8
                    height: 8
                    radius: 4
                    color: lit ? Theme.caution : "transparent"
                    border.width: lit ? 0 : 1.5
                    border.color: Theme.keyline
                }
            }
        }
    }

    NoticeGlass {
        anchors.fill: parent
        ring: notice.ring
        urgent: notice.call.urgent === true
    }
    Row {
        id: words

        visible: !notice.owes
        x: notice.slim ? 4 : 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: notice.slim ? 6 : 8

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            visible: !notice.off
            tone: notice.call.tone ?? "neutral"
            variant: "solid"
            size: "sm"
            icon: notice.call.icon ?? ""
            leading: notice.call.flag ? flag : null
            text: notice.call.badge ?? ""
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            visible: notice.off
            width: 20
            height: 20
            radius: Theme.nubRadius
            color: Theme.caution

            Icon {
                anchors.centerIn: parent
                name: "trackLimits"
                size: 14
                colour: Theme.void_
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

            UiText {
                objectName: "controlText"
                role: "disp"
                size: notice.slim ? 12 : notice.off ? 14 : 15
                lineHeightFactor: 1.1
                text: notice.call.text ?? ""
            }
            UiText {
                visible: text !== "" && !notice.slim && !notice.off
                role: "hudLbl"
                color: Theme.fog
                text: notice.call.detail ?? ""
            }
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            visible: notice.off
            role: "hudLbl"
            color: Theme.caution
            text: notice.call.detail ?? ""
        }
        Toll {}
    }
    Component {
        id: flag

        Flag {
            size: 16
            pole: Theme.badgeLook(notice.call.tone ?? "neutral", "solid").ink
            kind: notice.call.flag || "black"
        }
    }
    Column {
        id: debt

        visible: notice.owes
        x: 10
        y: notice.slim ? 4 : 6
        spacing: 6

        Row {
            spacing: 12

            Badge {
                anchors.verticalCenter: parent.verticalCenter
                tone: "warn"
                variant: "solid"
                size: "sm"
                icon: notice.call.icon ?? ""
                leading: notice.call.flag ? flag : null
                text: notice.call.badge ?? ""
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 15
                lineHeightFactor: 1
                text: notice.call.text ?? ""
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "data"
                size: 12
                lineHeightFactor: 1
                color: Theme.caution
                text: notice.call.left ?? ""
            }
        }
        Rectangle {
            visible: !notice.slim
            width: notice.width - 20
            height: 4
            radius: 2
            color: Theme.titanium

            Rectangle {
                width: parent.width * (notice.call.progress ?? 0)
                height: parent.height
                radius: 2
                color: Theme.caution
            }
        }
    }
}
