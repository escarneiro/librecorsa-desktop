import QtQuick
import LibreCorsa.Native
import "ui"
import "hud" as Hud

// What the car that a replay follows does (the web's ReplayHud.tsx): its speed, gear, place and inputs
Hud.Glass {
    id: panel

    /// ReplayModel
    required property QtObject model
    property string speedUnit: "kmh"
    readonly property var view: model.view

    visible: view.gear !== undefined
    width: 224
    height: content.height + 20

    component Bar: Item {
        id: bar

        property string text
        property real from: 0
        property real share: 0
        /// It goes to both sides
        property bool middle: false
        property color ink

        width: content.width
        height: 14

        Hud.Label {
            id: name

            size: 9
            tracking: 0.18
            anchors.verticalCenter: parent.verticalCenter
            text: bar.text
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            x: 32
            width: parent.width - x
            height: 6
            radius: 3
            color: Theme.white(0.1)

            Rectangle {
                visible: bar.middle
                x: Math.floor(parent.width / 2)
                width: 1
                height: parent.height
                color: Theme.white(0.25)
            }
            Rectangle {
                x: parent.width * bar.from
                width: parent.width * bar.share
                height: parent.height
                radius: 3
                color: bar.ink
            }
        }
    }

    Column {
        id: content

        x: 10
        y: 10
        width: parent.width - 20
        spacing: 6

        Item {
            width: parent.width
            height: 18

            Rectangle {
                id: stripe

                anchors.verticalCenter: parent.verticalCenter
                width: 4
                height: 14
                radius: 2
                color: panel.model.car.colour ?? Theme.chalk
            }
            Hud.Mono {
                id: code

                objectName: "replayHudCode"
                anchors.verticalCenter: parent.verticalCenter
                x: 10
                size: 13
                tracking: 0.06
                text: panel.model.car.code ?? ""
            }
            Rectangle {
                visible: tag.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                x: code.x + code.width + 6
                width: tag.width + 12
                height: 18
                radius: Theme.nubRadius
                color: Theme.alpha(Theme.void_, 0.7)
                border.width: 1
                border.color: Theme.white(0.1)

                Hud.Mono {
                    id: tag

                    objectName: "replayHudTag"
                    anchors.centerIn: parent
                    size: 10
                    color: Theme.fog
                    text: panel.view.pit ? "Pit" : panel.view.offTrack ? "Off track" : ""
                }
            }
            UiText {
                objectName: "replayHudPlace"
                visible: panel.view.of > 1 && panel.view.position > 0
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                role: "data"
                size: 13
                weight: 600
                text: `P${panel.view.position}/${panel.view.of}`
            }
        }

        Item {
            width: parent.width
            height: 30

            UiText {
                id: speed

                objectName: "replayHudSpeed"
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 30
                text: Math.round((panel.view.kmh ?? 0) * (panel.speedUnit === "mph" ? 0.621371 : 1))
            }
            Hud.Label {
                size: 9
                tracking: 0.18
                x: speed.width + 4
                anchors.baseline: speed.baseline
                text: panel.speedUnit === "mph" ? "mph" : "km/h"
            }
            UiText {
                objectName: "replayHudGear"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 30
                text: panel.view.gear ?? ""
            }
        }

        Column {
            width: parent.width
            spacing: 4

            Bar { text: "THR"; share: panel.view.throttle ?? 0; ink: Theme.throttle }
            Bar { text: "BRK"; share: panel.view.brake ?? 0; ink: Theme.brake }
            Bar {
                readonly property real steering: panel.view.steering ?? 0

                text: "STR"
                middle: true
                share: Math.abs(steering) / 2
                from: steering < 0 ? 0.5 - share : 0.5
                ink: Theme.info
            }
        }

        ReplayTraceItem {
            width: parent.width
            height: 44
            model: panel.model
            throttle: Theme.throttle
            brake: Theme.brake
            steering: Theme.info
        }
    }
}
