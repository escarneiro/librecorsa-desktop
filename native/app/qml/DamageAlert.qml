import QtQuick
import "ui"

// What has just broken, for a few seconds at the HUD's top centre (the web's DamageAlert.tsx): a hard plate with a solid
// tag, crimson and pulsing when the car is badly hurt, else amber. `alert` is HudModel's.
Item {
    id: plate

    required property var alert
    readonly property bool critical: alert.critical ?? false
    readonly property color ink: critical ? Theme.chalk : Theme.void_

    visible: alert.title !== undefined
    width: tag.width + words.width + 29
    height: Math.max(44, words.height + 14)

    BoxShadow {
        anchors.fill: parent
        offsetY: plate.critical ? 12 : Theme.popShadow.y
        blur: plate.critical ? 34 : Theme.popShadow.blur
        colour: plate.critical ? "#59ff2a3c" : Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        color: Theme.alpha(Theme.void_, 0.92)
        border.width: 1
        border.color: Theme.alpha("white", 0.1)
    }
    // Twice each 1.4 s, 5 px round it, as the HUD's other urgent notices
    Rectangle {
        id: pulse

        anchors.fill: parent
        anchors.margins: -5
        color: "transparent"
        border.width: 5
        border.color: "#47ff2a3c"
        visible: plate.critical
        opacity: 0

        SequentialAnimation {
            running: plate.critical && plate.visible
            loops: Animation.Infinite

            NumberAnimation { target: pulse; property: "opacity"; from: 0; to: 1; duration: 252; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 0; duration: 448; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 1; duration: 252; easing.type: Easing.InOutSine }
            NumberAnimation { target: pulse; property: "opacity"; to: 0; duration: 448; easing.type: Easing.InOutSine }
        }
    }
    Rectangle {
        id: tag

        width: tagRow.width + 20
        height: parent.height
        color: plate.critical ? Theme.loss : Theme.caution

        Row {
            id: tagRow

            anchors.centerIn: parent
            spacing: 6

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: plate.alert.icon ?? "damage"
                size: 14
                colour: plate.ink
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "mono"
                size: 11
                weight: 800
                tracking: 0.12
                lineHeightFactor: 1
                font.capitalization: Font.AllUppercase
                color: plate.ink
                text: plate.alert.badge ?? ""
            }
        }
    }
    Column {
        id: words

        anchors.left: tag.right
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        UiText {
            objectName: "damageAlertTitle"
            role: "disp"
            size: 16
            tracking: 0.04
            lineHeightFactor: 1
            font.capitalization: Font.AllUppercase
            text: plate.alert.title ?? ""
        }
        UiText {
            role: "hudLbl"
            color: Theme.fog
            text: plate.alert.detail ?? ""
        }
    }
}
