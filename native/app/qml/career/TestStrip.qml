pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// A test day on the next round's circuit, and what the ones before it brought
Well {
    id: strip

    required property QtObject careers
    /// CareerPages::testDay
    property var test: ({})
    property bool drivable: true

    visible: !!test && !!test.title
    height: visible ? Math.max(62, words.height + 26) : 0

    Icon {
        id: sign

        x: 15
        anchors.verticalCenter: parent.verticalCenter
        name: "play"
        size: 16
        colour: Theme.slate
    }
    Flow {
        id: words

        anchors.left: sign.right
        anchors.leftMargin: 8
        anchors.right: go.left
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14

        UiText {
            height: 24
            verticalAlignment: Text.AlignVCenter
            role: "rowLabel"
            size: 13
            text: strip.test.title || ""
        }
        Repeater {
            model: strip.test.figures || []

            Row {
                id: figure

                required property var modelData

                height: 24
                spacing: 6

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "hint"
                    text: figure.modelData.label
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 14
                    color: Theme.chalk
                    text: figure.modelData.value
                }
            }
        }
        Repeater {
            model: [strip.test.gap, strip.test.known].filter(b => b !== undefined)

            Item {
                id: slot

                required property var modelData

                width: pill.width
                height: 24

                Badge {
                    id: pill

                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    text: slot.modelData.text
                    tone: slot.modelData.tone
                    icon: slot.modelData.icon
                }
            }
        }
    }
    Button {
        id: go

        objectName: "careerTestDay"
        anchors.right: parent.right
        anchors.rightMargin: 15
        anchors.verticalCenter: parent.verticalCenter
        icon: "play"
        text: strip.careers.loading ? "Loading…" : "Start test day"
        reason: strip.drivable ? "" : "Its car or circuit isn't installed."
        onClicked: strip.careers.testDay()
    }
}
