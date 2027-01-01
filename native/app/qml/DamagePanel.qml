import QtQuick
import "ui"

// What is broken on the car, under the circuit's map (the web's DamageWidget.tsx, hard-edged as its Blade layout has
// it): the car from above, how much in all, and a puncture or the part that is worst off. `damage` is HudModel's.
Rectangle {
    id: panel

    required property var damage
    property bool open: false
    readonly property var tones: ({ line: Theme.line, fog: Theme.fog, caution: Theme.caution, loss: Theme.loss })

    visible: damage.overall !== undefined
    implicitWidth: row.width + 26
    height: row.height + 18
    color: Theme.alpha(Theme.void_, 0.84)
    border.width: 1
    border.color: Theme.alpha("white", 0.1)

    Row {
        id: row

        x: 13
        y: 9
        spacing: 10

        CarFromAbove {
            anchors.verticalCenter: parent.verticalCenter
            width: 34
            height: 60
            damage: panel.damage
            open: panel.open
            wheels: true
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            UiText {
                role: "hudLbl"
                text: "Damage"
            }
            UiText {
                objectName: "damageOverall"
                role: "data"
                size: 18
                lineHeightFactor: 1
                color: panel.tones[panel.damage.tone ?? "fog"]
                text: panel.damage.overall ?? ""
            }
            Row {
                spacing: 4

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: panel.damage.puncture ?? false
                    name: "puncture"
                    size: 12
                    colour: Theme.loss
                }
                UiText {
                    objectName: "damageWorst"
                    role: "hudLbl"
                    color: panel.damage.puncture ? Theme.loss : Theme.slate
                    text: panel.damage.puncture ? "Puncture" : panel.damage.worst ?? ""
                }
            }
        }
    }
}
