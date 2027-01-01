import QtQuick
import "../race"
import "../ui"

// One of the grid's two beside each other: place, driver, and their qualifying lap (the web's DriverCard of
// `PreRaceShow.tsx`)
ShowItem {
    id: card

    required property var who
    property bool onLeft: true
    readonly property bool mine: who.player === true
    readonly property bool pole: who.place === 1
    readonly property color colour: who.colour || Theme.slate
    readonly property color accent: mine ? Theme.volt : colour

    enters: onLeft ? "left" : "right"
    after: onLeft ? 0 : 120
    implicitWidth: 306
    implicitHeight: face.height + foot.height

    BoxShadow {
        anchors.fill: parent
        offsetY: Theme.sheetShadow.y
        blur: Theme.sheetShadow.blur
        colour: Theme.sheetShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        topRightRadius: Theme.cardRadius
        color: Theme.carbon
    }
    Item {
        id: face

        y: 3
        width: parent.width - 3
        height: driver.height + 62

        Print {
            anchors.fill: parent
            halftone: true
            corner: Theme.cardRadius
            ink: Theme.alpha(card.colour, 0.7)
        }
        UiText {
            anchors.right: parent.right
            anchors.rightMargin: -4
            anchors.bottom: parent.bottom
            role: "disp"
            size: 120
            lineHeightFactor: 1
            color: Theme.alpha(Theme.chalk, 0.08)
            text: card.who.number ?? card.who.place
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 56
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0) }
                GradientStop { position: 1; color: Theme.void_ }
            }
        }
        Rectangle {
            width: place.implicitWidth + 28
            height: 60
            color: card.mine || card.pole ? Theme.volt : Theme.alpha(Theme.void_, 0.92)

            UiText {
                id: place

                anchors.centerIn: parent
                role: "disp"
                size: 44
                lineHeightFactor: 1
                color: card.mine || card.pole ? Theme.void_ : Theme.chalk
                text: "P" + card.who.place
            }
        }
        Column {
            anchors.right: parent.right
            anchors.rightMargin: 16
            y: 10
            spacing: 4

            UiText {
                visible: card.who.number !== undefined
                anchors.right: parent.right
                role: "disp"
                size: 28
                lineHeightFactor: 1
                text: card.who.number ?? ""
            }
            Rectangle {
                visible: card.pole
                anchors.right: parent.right
                width: pole.implicitWidth + 16
                height: 21
                radius: Theme.nubRadius
                color: Theme.volt

                UiText {
                    id: pole

                    anchors.centerIn: parent
                    role: "chipText"
                    tracking: 0.06
                    lineHeightFactor: 1
                    color: Theme.void_
                    text: "Pole"
                }
            }
        }
        DriverSilhouette {
            id: driver

            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            width: implicitWidth
            height: 170
            colour: card.colour
            // Towards the cars
            transform: Scale {
                origin.x: driver.width / 2
                xScale: card.onLeft ? 1 : -1
            }
        }
    }
    CardEdge {
        anchors.fill: parent
        colour: card.accent
    }
    Rectangle {
        id: foot

        y: face.y + face.height
        width: parent.width - 3
        height: 108
        color: Theme.void_

        Rectangle {
            width: parent.width
            height: 3
            color: card.accent
        }
        Rectangle {
            x: 16
            y: 15
            width: 6
            height: 50
            color: card.accent
        }
        Column {
            x: 32
            y: 15 + (50 - height) / 2
            width: parent.width - 48

            UiText {
                visible: text !== ""
                width: parent.width
                role: "rowLabel"
                size: 15
                elide: Text.ElideRight
                color: Theme.fog
                text: card.who.first ?? ""
            }
            UiText {
                objectName: "showGridName"
                width: parent.width
                role: "disp"
                size: 30
                lineHeightFactor: 1.02
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 18
                elide: Text.ElideRight
                color: card.mine ? Theme.volt : Theme.chalk
                text: card.who.last ?? ""
            }
        }
        Rectangle {
            x: 16
            y: 72
            width: parent.width - 32
            height: 1
            color: Theme.line
        }
        Badge {
            visible: card.mine
            x: 16
            y: 79
            tone: "player"
            variant: "solid"
            size: "sm"
            text: "You"
        }
        UiText {
            visible: !card.mine
            x: 16
            y: 81
            role: "mono"
            size: 13
            weight: 800
            tracking: 0.14
            color: Theme.slate
            text: card.who.code ?? ""
        }
        Rectangle {
            visible: card.who.lap !== undefined
            anchors.right: parent.right
            anchors.rightMargin: 16
            y: 78
            width: lap.implicitWidth + 16
            height: 24
            radius: Theme.nubRadius
            color: Theme.carbon

            UiText {
                id: lap

                anchors.centerIn: parent
                role: "data"
                size: 13
                lineHeightFactor: 1
                text: card.who.lap ?? ""
            }
        }
    }
}
