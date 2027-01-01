import QtQuick
import "../ui"

// A flag that is out, at the HUD's top centre: its badge, what to do, and behind the virtual safety car the seconds to
// spare (the web's RaceIncidentFeed.tsx); or what is to be served in the pits. `call` is RaceModel's `safetyCar`,
// `flag`, `director` or `toServe`.
Item {
    id: notice

    required property var call
    property bool slim: false
    readonly property bool plate: call.spare !== undefined
    readonly property bool big: call.big === true && !slim

    visible: call.flag !== undefined
    width: words.x + words.width + (big ? 20 : slim ? 10 : plate ? 14 : 12)
    height: big ? 48 : slim ? 28 : plate ? 36 : 32

    NoticeGlass {
        anchors.fill: parent
        ring: ({
            warn: Theme.alpha(Theme.caution, 0.7),
            bad: Theme.alpha(Theme.loss, 0.8),
            info: Theme.alpha(Theme.info, notice.call.big === true ? 1 : 0.6)
        })[notice.call.ring] ?? Theme.white(0.07)
        thick: notice.call.big === true && notice.call.ring === "info"
        urgent: notice.call.urgent === true
    }
    Component {
        id: cloth

        Flag {
            size: notice.big ? 20 : 16
            pole: Theme.badgeLook(notice.call.tone ?? "neutral", "solid").ink
            kind: notice.call.flag || "yellow"
        }
    }
    Row {
        id: words

        x: notice.big ? 8 : notice.slim ? 4 : 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: notice.big ? 12 : notice.slim ? 6 : notice.plate ? 10 : 8

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            tone: notice.call.tone ?? "neutral"
            variant: "solid"
            size: notice.big ? "lg" : "sm"
            icon: notice.call.icon ?? ""
            leading: notice.call.icon ? null : cloth
            text: notice.call.badge ?? ""
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            visible: notice.plate && text !== ""
            role: "data"
            size: notice.slim ? 13 : 16
            lineHeightFactor: 1
            color: notice.call.tooFast === true ? Theme.loss : Theme.gain
            text: notice.call.spare ?? ""
        }
        UiText {
            objectName: "flagText"
            anchors.verticalCenter: parent.verticalCenter
            role: notice.plate ? "hudLbl" : "disp"
            size: notice.plate ? 9 : notice.big ? 20 : notice.slim ? 12 : 13
            lineHeightFactor: 1.1
            color: notice.plate ? Theme.fog : Theme.chalk
            text: notice.call.text ?? ""
        }
    }
}
