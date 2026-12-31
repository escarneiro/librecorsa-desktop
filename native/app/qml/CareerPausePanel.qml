pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "ui"

// Beside the pause menu during a career's round (the web's CareerPausePanel.tsx): where the championship stands were
// the race to end in this order, the stops, clean laps and incidents so far, and the season's objectives with this
// race's part and the season's. Only to be read. `round` is SceneControls::careerRound.
Rectangle {
    id: panel

    required property var round

    objectName: "careerPausePanel"
    visible: round.title !== undefined
    implicitWidth: 400
    implicitHeight: column.height + 28
    radius: Theme.cardRadius
    color: Theme.alpha(Theme.carbon, 0.92)
    border.width: 1
    border.color: Theme.white(0.09)

    component Fact: Item {
        id: fact

        property string label
        property string value
        property bool warns: false

        width: parent ? parent.width : 0
        height: 20

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "hint"
            text: fact.label
        }
        UiText {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            role: "data"
            size: 13
            color: fact.warns ? Theme.caution : Theme.chalk
            text: fact.value
        }
    }

    Column {
        id: column

        x: 14
        y: 14
        width: parent.width - 28
        spacing: 10

        UiText {
            objectName: "careerPauseTitle"
            role: "title"
            text: panel.round.title ?? ""
        }
        Column {
            width: parent.width
            spacing: 6

            Item {
                width: parent.width
                height: 22

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "hint"
                    text: "Championship"
                }
                Row {
                    anchors.right: parent.right
                    height: parent.height
                    spacing: 8

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 13
                        text: panel.round.standing ?? ""
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        tone: panel.round.badge ? panel.round.badge.tone : "neutral"
                        text: panel.round.badge ? panel.round.badge.text : ""
                    }
                }
            }
            Repeater {
                model: panel.round.rows ?? []

                Fact {
                    required property var modelData

                    label: modelData.label
                    value: modelData.value
                    warns: modelData.warns
                }
            }
        }
        Rectangle {
            visible: (panel.round.aims ?? []).length > 0
            width: parent.width
            height: 1
            color: Theme.line
        }
        Repeater {
            model: panel.round.aims ?? []

            Column {
                id: aim

                required property var modelData

                width: column.width
                spacing: 2

                Item {
                    width: parent.width
                    height: Math.max(name.height, state.height)

                    UiText {
                        id: name

                        width: parent.width - state.width - 8
                        anchors.verticalCenter: parent.verticalCenter
                        size: 13
                        weight: 600
                        wrapMode: Text.WordWrap
                        text: aim.modelData.name
                    }
                    Badge {
                        id: state

                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        tone: aim.modelData.badge.tone
                        text: aim.modelData.badge.text
                    }
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.WordWrap
                    text: aim.modelData.line
                }
            }
        }
    }
}
