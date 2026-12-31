pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// A season's bonus objectives, how far along each is (the web's ObjectiveRow)
Column {
    id: list

    property var aims: []

    spacing: 6

    Repeater {
        model: list.aims

        Well {
            id: aim

            required property var modelData
            readonly property bool lit: modelData.done || modelData.change !== ""

            width: list.width
            border.color: modelData.badge.tone === "bad" ? Theme.loss : Theme.line
            height: lines.height + 18

            Column {
                id: lines

                x: 13
                y: 9
                width: parent.width - 26
                spacing: 4

                Item {
                    width: parent.width
                    height: Math.max(20, words.height)

                    UiText {
                        id: words

                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - state.width - 12
                        role: "fieldLabel"
                        wrapMode: Text.Wrap
                        color: aim.lit ? Theme.chalk : Theme.fog
                        text: aim.modelData.title
                    }
                    Badge {
                        id: state

                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: aim.modelData.done ? "solid" : "soft"
                        tone: aim.modelData.badge.tone
                        icon: aim.modelData.badge.icon
                        text: aim.modelData.badge.text
                    }
                }
                UiText {
                    visible: aim.modelData.share >= 0
                    role: "rowLabel"
                    size: 14
                    text: aim.modelData.detail || ""
                }
                Bar {
                    visible: aim.modelData.share >= 0
                    width: parent.width
                    share: aim.modelData.share
                    tone: aim.modelData.tone
                }
            }
        }
    }
}
