pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "../hud" as Hud
import "../race" as Race

// A room's race seen without a car of one's own: the order, the car that the camera follows, race control's calls
// and the result (the web's WatchHud.tsx). Its keys and the pad's buttons are SceneControls' (`watchKey`).
Item {
    id: page

    // SceneControls (scene_controls.hpp)
    required property QtObject scene
    // WatchModel (watch_model.hpp)
    readonly property QtObject model: scene.watch
    readonly property var is: model.is
    readonly property var car: model.car
    readonly property bool seen: car.peer !== undefined
    readonly property bool mph: scene.settingValues["speedUnit"] === "mph"
    readonly property bool numbered: model.order.some(d => d.number !== "")

    component Plate: Hud.Glass {
        radius: Theme.rowRadius
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 16
        spacing: 8

        Plate {
            anchors.verticalCenter: parent.verticalCenter
            width: session.width + 28
            height: 36
            radius: 18

            Row {
                id: session

                x: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 8
                    radius: 4
                    color: page.is.late > 0 ? Theme.caution : Theme.loss
                }
                UiText {
                    objectName: "watchState"
                    anchors.verticalCenter: parent.verticalCenter
                    role: "disp"
                    size: 15
                    text: page.is.late > 0 ? page.is.late + " s delay" : page.is.racing ? "Live" : "Watching the room"
                }
                UiText {
                    objectName: "watchLap"
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text !== ""
                    role: "data"
                    size: 14
                    color: Theme.slate
                    text: page.is.lap ?? ""
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: page.is.watchers > 0
                    role: "data"
                    size: 13
                    color: Theme.slate
                    text: page.is.watchers === 1 ? "1 spectator" : page.is.watchers + " spectators"
                }
            }
        }
        Plate {
            anchors.verticalCenter: parent.verticalCenter
            visible: (page.is.flag ?? "") !== ""
            width: flagWords.width + 24
            height: 36

            Row {
                id: flagWords

                x: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Race.Flag {
                    anchors.verticalCenter: parent.verticalCenter
                    kind: page.is.flag || "green"
                }
                UiText {
                    objectName: "watchFlag"
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                    weight: 600
                    text: page.is.flagWords ?? ""
                }
            }
        }
        Button {
            objectName: "watchControl"
            anchors.verticalCenter: parent.verticalCenter
            visible: page.is.director === true
            size: "sm"
            variant: "primary"
            icon: "penalty"
            text: "Race control"
            onClicked: page.scene.openRoomPage()
        }
        IconButton {
            objectName: "watchMenu"
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "secondary"
            icon: "menu"
            label: "Menu"
            onClicked: page.scene.paused = true
        }
    }

    // The running order
    Plate {
        visible: page.model.order.length > 0
        x: 16
        y: 64
        width: 290
        height: Math.min(page.height - 180, tower.contentHeight + 8)

        ListView {
            id: tower

            objectName: "watchOrder"
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            interactive: contentHeight > height
            // A count, so that a row stays as the list is renewed
            model: page.model.order.length

            delegate: Item {
                id: row

                required property int index
                readonly property var is: page.model.order[index] ?? ({})
                readonly property bool followed: page.seen && is.peer === page.car.peer

                width: tower.width
                height: 28

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: row.followed ? Theme.white(0.12) : over.hovered ? Theme.white(0.06) : "transparent"
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    horizontalAlignment: Text.AlignRight
                    role: "data"
                    size: 13
                    color: Theme.slate
                    text: row.is.place ?? ""
                }
                Rectangle {
                    x: 32
                    anchors.verticalCenter: parent.verticalCenter
                    width: 4
                    height: 16
                    radius: 2
                    color: row.is.colour ?? "transparent"
                }
                UiText {
                    visible: page.numbered
                    x: 40
                    width: 28
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    role: "data"
                    size: 12
                    color: Theme.fog
                    text: row.is.number ?? ""
                }
                UiText {
                    x: page.numbered ? 76 : 44
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 14
                    weight: 700
                    color: row.is.lost ? Theme.slate : Theme.chalk
                    text: row.is.code ?? ""
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 13
                        color: row.is.lost ? Theme.slate : Theme.chalk
                        text: row.is.gap ?? ""
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.is.pit === true
                        size: "sm"
                        tone: "info"
                        text: "PIT"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: (row.is.owes ?? "") !== ""
                        size: "sm"
                        tone: "warn"
                        text: row.is.owes ?? ""
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: text !== ""
                        role: "data"
                        size: 11
                        color: Theme.loss
                        text: row.is.penalty ?? ""
                    }
                }
                HoverHandler {
                    id: over
                }
                TapHandler {
                    onTapped: page.scene.watchDriver(row.is.peer)
                }
            }
        }
    }

    // Race control's calls as they come
    Plate {
        objectName: "watchCalls"
        visible: page.model.calls.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 64
        width: 320
        height: log.height + 16

        Column {
            id: log

            x: 8
            y: 8
            width: parent.width - 16
            spacing: 4

            Repeater {
                model: page.model.calls

                Row {
                    id: call

                    required property var modelData

                    width: log.width
                    spacing: 8

                    UiText {
                        width: 44
                        role: "mono"
                        size: 13
                        color: Theme.slate
                        text: call.modelData.at
                    }
                    UiText {
                        width: 34
                        role: "mono"
                        size: 13
                        weight: 700
                        text: call.modelData.code
                    }
                    UiText {
                        width: log.width - 94
                        elide: Text.ElideRight
                        size: 13
                        text: call.modelData.text
                    }
                }
            }
        }
    }

    // The result, once it is final
    Plate {
        objectName: "watchResult"
        visible: page.model.result.length > 0
        anchors.centerIn: parent
        width: Math.min(520, page.width - 660)
        height: Math.min(page.height - 260, heading.height + rows.contentHeight + 44)

        UiText {
            id: heading

            x: 16
            y: 16
            role: "disp"
            size: 20
            text: "Result"
        }
        ListView {
            id: rows

            anchors.fill: parent
            anchors.margins: 16
            anchors.topMargin: heading.height + 28
            clip: true
            interactive: contentHeight > height
            model: page.model.result

            delegate: Item {
                id: line

                required property var modelData

                width: rows.width
                height: 24

                UiText {
                    width: 24
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    role: "data"
                    size: 14
                    color: Theme.slate
                    text: line.modelData.place
                }
                Rectangle {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    width: 4
                    height: 16
                    radius: 2
                    color: line.modelData.colour
                }
                UiText {
                    x: 52
                    width: parent.width - x - times.width - 12
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    size: 14
                    text: line.modelData.name
                }
                Row {
                    id: times

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    UiText {
                        role: "data"
                        size: 14
                        color: Theme.slate
                        text: line.modelData.time
                    }
                    UiText {
                        visible: text !== ""
                        role: "data"
                        size: 12
                        color: Theme.loss
                        text: line.modelData.penalty !== "" ? line.modelData.penalty + " s" : ""
                    }
                }
            }
        }
    }

    // The car that is followed, and the cameras
    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        spacing: 8

        Plate {
            objectName: "watchNobody"
            visible: !page.seen
            anchors.horizontalCenter: parent.horizontalCenter
            width: nobody.width + 32
            height: 36

            UiText {
                id: nobody

                anchors.centerIn: parent
                size: 14
                text: "Waiting for cars on the track"
            }
        }
        Plate {
            visible: page.seen
            width: Math.min(640, page.width - 32)
            height: 56

            Rectangle {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 36
                radius: 3
                color: page.car.colour ?? "transparent"
            }
            Column {
                x: 30
                anchors.verticalCenter: parent.verticalCenter
                width: numbers.x - x - 12

                UiText {
                    objectName: "watchName"
                    width: parent.width
                    elide: Text.ElideRight
                    role: "disp"
                    size: 18
                    text: page.car.name ?? ""
                }
                UiText {
                    role: "mono"
                    size: 12
                    color: Theme.slate
                    text: (page.car.code ?? "") + (page.car.pit ? " · In the pit lane" : "")
                }
            }
            Row {
                id: numbers

                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12

                UiText {
                    objectName: "watchSpeed"
                    width: 48
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    role: "data"
                    size: 24
                    text: Math.round((page.car.kmh ?? 0) * (page.mph ? 0.621371 : 1))
                }
                Hud.Label {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 11
                    text: page.mph ? "mph" : "km/h"
                }
                UiText {
                    width: 22
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    role: "data"
                    size: 22
                    text: page.car.gear ?? ""
                }
                Repeater {
                    model: [{ share: page.car.throttle ?? 0, ink: Theme.gain }, { share: page.car.brake ?? 0, ink: Theme.loss }]

                    Item {
                        id: pedal

                        required property var modelData

                        anchors.verticalCenter: parent?.verticalCenter
                        width: 8
                        height: 36

                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: parent.height * Math.max(0.06, pedal.modelData.share)
                            radius: 2
                            color: pedal.modelData.ink
                        }
                    }
                }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6

            IconButton {
                objectName: "watchPrevious"
                size: "sm"
                variant: "secondary"
                icon: "previous"
                label: "Car ahead"
                onClicked: page.scene.watchNext(-1)
            }
            Button {
                objectName: "watchAuto"
                size: "sm"
                variant: page.model.chooses ? "primary" : "secondary"
                text: "Auto"
                onClicked: page.scene.watchDriver("")
            }
            IconButton {
                objectName: "watchNext"
                size: "sm"
                variant: "secondary"
                icon: "next"
                label: "Car behind"
                onClicked: page.scene.watchNext(1)
            }
            Button {
                objectName: "watchCamera"
                size: "sm"
                icon: "camera"
                text: "Camera"
                onClicked: page.scene.changeSeat()
            }
        }
    }
}
