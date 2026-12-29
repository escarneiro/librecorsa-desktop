pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// Who is who among the cars of the first three, in the order they stand: second, first, third (the web's
// PodiumOverlay.tsx)
Item {
    id: names

    /// RaceShow's places
    required property var places
    property string circuit

    signal skipAsked

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0.55) }
            GradientStop { position: 0.4; color: Theme.alpha(Theme.void_, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.void_, 0.75) }
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: names.skipAsked()
    }
    UiText {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 20
        width: Math.min(implicitWidth, parent.width - 32)
        elide: Text.ElideRight
        role: "h2"
        text: names.circuit
    }
    Row {
        id: columns

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: skip.top
        anchors.bottomMargin: 16
        width: Math.min(760, parent.width - 32)
        spacing: 16

        Repeater {
            model: [2, 1, 3]

            Item {
                id: place

                required property int modelData
                readonly property var who: names.places.find(it => it.position === modelData) ?? null
                readonly property bool winner: modelData === 1
                property real risen: 0

                objectName: "podiumPlace"
                anchors.bottom: parent?.bottom
                width: (columns.width - 2 * columns.spacing) / 3
                height: lines.height
                opacity: risen
                transform: Translate {
                    y: 16 * (1 - place.risen)
                }
                SequentialAnimation {
                    running: true

                    PauseAnimation {
                        duration: place.winner ? 150 : place.modelData === 2 ? 400 : 650
                    }
                    NumberAnimation {
                        target: place
                        property: "risen"
                        to: 1
                        duration: 400
                        easing.type: Easing.BezierSpline
                        easing.bezierCurve: Theme.ease
                    }
                }

                Column {
                    id: lines

                    visible: place.who !== null
                    width: parent.width
                    spacing: 6

                    UiText {
                        anchors.horizontalCenter: parent.horizontalCenter
                        role: "disp"
                        size: place.winner ? 64 : 46
                        color: place.who?.player ? Theme.volt : Theme.chalk
                        text: ["1st", "2nd", "3rd"][place.modelData - 1]
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 4
                            height: 16
                            radius: 2
                            color: place.who?.colour ?? "transparent"
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "body"
                            size: place.winner ? 22 : 18
                            weight: 700
                            color: Theme.chalk
                            text: place.who?.code ?? ""
                        }
                    }
                    // As high for all three, so that the names stand in a line
                    Item {
                        width: parent.width
                        height: 20

                        Badge {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: place.who?.player === true
                            tone: "player"
                            variant: "solid"
                            size: "sm"
                            text: "You"
                        }
                    }
                }
            }
        }
    }
    UiText {
        id: skip

        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 20
        role: "hint"
        color: Theme.fog
        text: "Skip"
    }
}
