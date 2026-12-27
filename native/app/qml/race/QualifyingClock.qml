import QtQuick
import "../ui"

// Qualifying's clock at the HUD's top centre: the time left and the best lap that counts; once the time is up, whether
// the lap under way is worth finishing (the web's QualifyingHud.tsx). `now` is HudModel's `qualifying`.
Item {
    id: clock

    required property var now
    readonly property bool lastLap: now.lastLap === true

    visible: now.line !== undefined
    width: words.width + 20
    height: 32

    BoxShadow {
        anchors.fill: parent
        radius: 16
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: 16
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: Theme.alpha(Theme.chalk, 0.1)
    }
    Row {
        id: words

        x: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Badge {
            anchors.verticalCenter: parent.verticalCenter
            tone: "neutral"
            variant: "solid"
            size: "sm"
            icon: clock.lastLap ? "" : "lapTimes"
            leading: clock.lastLap ? flag : null
            text: clock.lastLap ? "Last lap" : "Qualifying"
        }
        UiText {
            objectName: "qualifyingLine"
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 15
            lineHeightFactor: 1
            text: clock.now.line ?? ""
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "hudLbl"
            color: Theme.fog
            text: "Best"
        }
        UiText {
            objectName: "qualifyingBest"
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 13
            lineHeightFactor: 1
            color: clock.now.hasBest ? Theme.best : Theme.chalk
            text: clock.now.best ?? ""
        }
    }
    Component {
        id: flag

        Flag {
            size: 14
            kind: "chequered"
        }
    }
}
