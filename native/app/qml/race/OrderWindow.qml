pragma ComponentBehavior: Bound

import QtQuick
import "../ui"
import "../garage"

// The order window in a race (the web's BladeOrder.tsx): its header with the lap and the flag, and the leader with the
// four cars round the player. Hard plates, in the HUD's pixels.
Column {
    id: order

    /// RaceModel
    required property QtObject race
    readonly property var header: race.header
    readonly property var rows: race.order
    readonly property color plate: "#e608090d"
    readonly property color deep: "#f508090d"

    // The columns: place, stripe, driver, tyre, gap, last lap
    readonly property real driverX: 46
    readonly property real tyreX: width - 94 - 78 - 22
    readonly property real gapEnd: width - 94
    readonly property real lastEnd: width - 12

    component Mono: UiText {
        role: "data"
        lineHeightFactor: 1
    }
    component Heading: Mono {
        anchors.verticalCenter: parent.verticalCenter
        size: 10
        weight: 700
        font.letterSpacing: 1.6
        font.capitalization: Font.AllUppercase
        color: Theme.slate
    }

    Rectangle {
        objectName: "hudRaceHeader"
        width: parent.width
        height: 36
        color: order.plate

        Item {
            id: session

            width: word.implicitWidth + 28
            height: parent.height

            UiText {
                id: word

                x: 14
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 17
                text: "RACE"
            }
            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: "#1fffffff"
            }
        }
        Row {
            anchors.left: session.right
            anchors.leftMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7

            Mono {
                objectName: "hudRaceLap"
                anchors.verticalCenter: parent.verticalCenter
                size: 16
                weight: 700
                font.capitalization: Font.AllUppercase
                color: order.header.lastLap ? Theme.caution : Theme.chalk
                text: order.header.counter ?? ""
            }
            Mono {
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                size: 12
                weight: 600
                color: Theme.slate
                text: order.header.of ?? ""
            }
        }
        Rectangle {
            objectName: "hudRaceFlag"
            visible: (order.header.flag ?? "none") !== "none"
            anchors.right: parent.right
            width: said.implicitWidth + 22
            height: parent.height
            color: ({ green: Theme.green, finalLap: Theme.chalk, finish: Theme.chalk, yellow: Theme.amber, doubleYellow: Theme.amber, blue: Theme.cyan })[order.header.flag] ?? Theme.loss

            Row {
                id: said

                x: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                // The flag on a dark chip, so that its cloth shows on a block of its own colour
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 20
                    height: 20
                    color: Theme.void_

                    Flag {
                        anchors.centerIn: parent
                        visible: order.header.flag !== "retired"
                        kind: ({ green: "green", disqualified: "black", yellow: "yellow", doubleYellow: "doubleYellow", blue: "blue" })[order.header.flag] ?? "chequered"
                    }
                    Icon {
                        anchors.centerIn: parent
                        visible: order.header.flag === "retired"
                        name: "damage"
                        size: 14
                    }
                }
                Mono {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 11
                    weight: 800
                    font.letterSpacing: 1.54
                    font.capitalization: Font.AllUppercase
                    color: Theme.void_
                    text: order.header.word ?? ""
                }
                Mono {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text !== ""
                    size: 11
                    weight: 800
                    color: Theme.void_
                    text: order.header.note ?? ""
                }
            }
        }
    }
    Rectangle {
        width: parent.width
        height: 22
        color: order.deep
        visible: order.rows.length > 0

        Heading {
            x: order.driverX
            text: "Driver"
        }
        Heading {
            x: order.gapEnd - width
            text: order.race.toLeader ? "Gap" : "Int"
        }
        Heading {
            x: order.lastEnd - width
            text: "Last"
        }
    }
    Repeater {
        // Over a count: the rows stay when their gaps change
        model: order.rows.length

        Column {
            id: place

            required property int index
            readonly property var row: order.rows[index] ?? ({})
            readonly property color ink: row.player ? Theme.void_ : Theme.chalk

            width: order.width

            Rectangle {
                objectName: "hudOrderRow"
                width: parent.width
                height: 30
                color: place.row.player ? Theme.volt : order.plate
                opacity: place.row.out ? 0.55 : 1

                Rectangle {
                    width: parent.width
                    height: 1
                    color: "#0dffffff"
                }
                Rectangle {
                    width: 30
                    height: parent.height
                    color: place.row.player ? Theme.void_ : Theme.chalk

                    Mono {
                        anchors.centerIn: parent
                        size: 14
                        weight: 800
                        color: place.row.player ? Theme.volt : Theme.void_
                        text: place.row.position ?? ""
                    }
                }
                Rectangle {
                    visible: !place.row.player
                    x: 30
                    width: 5
                    height: parent.height
                    color: place.row.colour ?? "transparent"
                }
                Row {
                    x: order.driverX
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 15
                        weight: 600
                        lineHeightFactor: 1
                        color: place.ink
                        text: place.row.code ?? ""
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: place.row.computer === true
                        variant: "outline"
                        size: "hud"
                        text: "AI"
                    }
                    Rectangle {
                        visible: (place.row.penalty ?? "") !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: penalty.implicitWidth + 12
                        height: 16
                        color: place.row.player ? Theme.loss : Theme.alpha(Theme.loss, 0.18)

                        Mono {
                            id: penalty

                            anchors.centerIn: parent
                            size: 9
                            weight: 700
                            color: place.row.player ? Theme.void_ : Theme.lossInk
                            text: place.row.penalty ?? ""
                        }
                    }
                }
                CompoundGlyph {
                    x: order.tyreX + 3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    compound: place.row.compound ?? ""
                }
                Row {
                    x: order.gapEnd - width
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Icon {
                        visible: !!place.row.finished && !place.row.out
                        anchors.verticalCenter: parent.verticalCenter
                        name: "chequered"
                        size: 14
                        colour: place.ink
                    }
                    Trend {
                        visible: (place.row.trend ?? 0) !== 0
                        anchors.verticalCenter: parent.verticalCenter
                        up: (place.row.trend ?? 0) > 0
                        colour: up ? Theme.gain : Theme.loss
                    }
                    Mono {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 14
                        weight: 700
                        font.capitalization: Font.AllUppercase
                        color: place.ink
                        text: place.row.gap ?? ""
                    }
                }
                Mono {
                    x: order.lastEnd - width
                    anchors.verticalCenter: parent.verticalCenter
                    size: 14
                    color: (place.row.last ?? "").startsWith("-") ? (place.row.player ? Theme.alpha(Theme.void_, 0.6) : Theme.slate)
                         : place.row.player ? Theme.void_ : Theme.fog
                    text: place.row.last ?? ""
                }
            }
            // The leader is pinned: some are left out under them
            Rectangle {
                visible: place.index === 0 && order.race.orderBroken
                width: parent.width
                height: 3
                color: order.deep
            }
        }
    }
}
