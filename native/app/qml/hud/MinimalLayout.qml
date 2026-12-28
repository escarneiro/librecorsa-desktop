import QtQuick
import "../race" as Race
import "../ui" as Ui

// The least a driver needs, on one small plate at the bottom centre (the web's MinimalHud.tsx): rev lights along its top; the
// speed, the gear and the delta to the best lap; under them the lap's clock, the place in the race (the best lap outside one)
// and the lap. A flag rises above it only while it isn't green.
HudLayout {
    id: hud

    bottomTaken: 101
    bottomWidth: 456

    readonly property var header: race.header
    readonly property bool flagged: racing && ["none", "green"].indexOf(header.flag ?? "none") < 0
    readonly property bool lights: racing && race.phase === "lights"

    component Strip: Mono {
        size: 15
        weight: 600
        anchors.verticalCenter: parent.verticalCenter
    }
    component Suffix: Mono {
        size: 12
        weight: 600
        color: hud.slate
        anchors.verticalCenter: parent.verticalCenter
    }

    Item {
        id: cluster

        objectName: "minimalPlate"
        width: 456
        height: 9 + 64 + 28
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hud.edge
        transform: [
            Scale {
                origin.x: cluster.width / 2
                origin.y: cluster.height
                xScale: hud.fit
                yScale: hud.fit
            },
            PartMove { editor: hud.editor; target: cluster; part: "bottom-center" }
        ]

        Rectangle {
            objectName: "minimalFlag"
            visible: hud.flagged
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.top
            anchors.bottomMargin: 6
            width: flagRow.width + 16
            height: 28
            color: ({ yellow: Ui.Theme.amber, doubleYellow: Ui.Theme.amber, blue: hud.cyan, retired: hud.loss, disqualified: hud.loss })[hud.header.flag] ?? hud.chalk

            Row {
                id: flagRow

                x: 4
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Rectangle {
                    width: 20
                    height: 20
                    color: hud.voidInk

                    Race.Flag {
                        anchors.centerIn: parent
                        visible: hud.header.flag !== "retired"
                        kind: ({ yellow: "yellow", doubleYellow: "doubleYellow", blue: "blue", disqualified: "black" })[hud.header.flag] ?? "chequered"
                        size: 16
                    }
                    Ui.Icon {
                        anchors.centerIn: parent
                        visible: hud.header.flag === "retired"
                        name: "damage"
                        size: 14
                        colour: hud.chalk
                    }
                }
                Mono {
                    anchors.verticalCenter: parent.verticalCenter
                    text: hud.header.word ?? ""
                    size: 11
                    weight: 800
                    tracking: 0.14
                    font.capitalization: Font.AllUppercase
                    color: hud.voidInk
                }
                Mono {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text !== ""
                    text: hud.header.note ?? ""
                    size: 11
                    weight: 800
                    color: hud.voidInk
                }
            }
        }

        // Filling from left to right
        Row {
            spacing: 3

            Repeater {
                model: 12

                Rectangle {
                    required property int index
                    readonly property color lit: hud.model.revStrip[index] ?? "transparent"

                    width: (456 - 33) / 12
                    height: 5
                    color: lit.a > 0 ? lit : Ui.Theme.alpha(hud.voidInk, 0.8)
                }
            }
        }

        Rectangle {
            y: 9
            width: parent.width
            height: 64
            color: hud.plate

            Column {
                anchors.right: gear.left
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Tight {
                    objectName: "minimalSpeed"
                    anchors.right: parent.right
                    text: hud.model.speed
                    size: 40
                    tracking: -0.03
                }
                TightLabel {
                    anchors.right: parent.right
                    text: hud.model.speedUnit
                }
            }
            Rectangle {
                id: gear

                anchors.horizontalCenter: parent.horizontalCenter
                width: 96
                height: parent.height
                color: hud.model.shift ? hud.cyan : hud.volt

                Text {
                    anchors.centerIn: parent
                    text: hud.model.gear
                    font.family: Ui.Theme.display
                    font.pixelSize: 60
                    font.bold: true
                    font.italic: true
                    color: hud.voidInk
                }
            }
            Column {
                anchors.left: gear.right
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                TightLabel {
                    text: "Δ Best lap"
                }
                Tight {
                    text: hud.model.delta
                    size: 24
                    tracking: -0.02
                    color: hud.model.deltaColor
                }
                Rectangle {
                    objectName: "hudDeltaBar"
                    visible: hud.settings["hud.deltaBar"]
                    width: 96
                    height: 4
                    color: hud.titanium

                    Rectangle {
                        x: hud.model.deltaGaining ? parent.width / 2 - width : parent.width / 2
                        width: parent.width / 2 * hud.model.deltaBar
                        height: parent.height
                        color: hud.model.deltaColor
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: 1
                        height: 10
                        color: hud.fog
                    }
                }
            }
        }

        Rectangle {
            y: 73
            width: parent.width
            height: 28
            color: hud.deep

            Rectangle {
                width: parent.width
                height: 1
                color: "#12ffffff"
            }
            Row {
                x: 14
                height: parent.height
                spacing: 6

                Ui.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: hud.model.lapInvalid
                    name: "trackLimits"
                    size: 12
                    colour: hud.loss
                }
                Strip {
                    text: hud.model.lapClock
                    color: hud.model.lapInvalid ? hud.loss : hud.chalk
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                height: parent.height
                spacing: 6

                Strip {
                    visible: hud.racing
                    text: "P" + hud.race.position
                }
                Suffix {
                    visible: hud.racing
                    text: "/" + hud.race.field
                }
                Label {
                    visible: !hud.racing
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Best"
                }
                Strip {
                    visible: !hud.racing
                    text: hud.model.best
                    color: hud.model.best.indexOf("-") === 0 ? hud.slate : hud.chalk
                }
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 14
                height: parent.height
                spacing: 6

                Strip {
                    objectName: "minimalLap"
                    text: hud.racing ? hud.header.counter ?? "" : hud.model.lapWord
                    font.capitalization: Font.AllUppercase
                }
                Suffix {
                    visible: hud.racing && text !== ""
                    text: hud.header.of ?? ""
                }
            }
        }
    }
}
