pragma ComponentBehavior: Bound

import QtQuick
import "../ui"
import "../garage"

// What happens in a race, as television shows it (the web's RaceBroadcast.tsx): the battle for a place with its
// forecast, and a card for a driver who wins, leads, stops, retires or sets the fastest lap. For later: the card's
// halftone and the names and numbers of a career's drivers.
Column {
    id: broadcast

    /// RaceModel
    required property QtObject race
    readonly property var card: race.card
    readonly property var battle: race.battle

    readonly property var words: ({ winner: "Winner", newLeader: "New leader", fastestLap: "Fastest lap", pitStop: "Pit stop", retired: "Retired" })
    readonly property var compounds: ({ soft: "Soft", medium: "Medium", hard: "Hard", intermediate: "Intermediate", wet: "Wet" })

    function mixed(colour, share) {
        const c = Qt.color(colour);
        const v = Theme.void_;
        return Qt.rgba(c.r * share + v.r * (1 - share), c.g * share + v.g * (1 - share), c.b * share + v.b * (1 - share), 1);
    }

    spacing: 10

    component Ease: NumberAnimation {
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.ease
    }

    Rectangle {
        id: strip

        objectName: "raceBattle"
        readonly property int which: broadcast.battle.id ?? 0
        property real shown: 1

        visible: which > 0
        anchors.right: parent.right
        width: cells.width
        height: 38
        color: Theme.alpha(Theme.void_, 0.92)
        clip: true
        onWhichChanged: if (which > 0)
            opens.restart()
        transform: Translate {
            x: (1 - strip.shown) * 36
        }
        opacity: shown

        Ease {
            id: opens

            target: strip
            property: "shown"
            from: 0
            to: 1
            duration: 420
        }
        Row {
            id: cells

            height: parent.height

            component Cell: Rectangle {
                id: cell

                property string text
                property string dot
                property color ink: Theme.chalk
                property bool lead: false

                width: visible ? inside.width + 28 : 0
                height: cells.height
                visible: text !== ""
                color: lead ? Theme.volt : "transparent"

                Rectangle {
                    visible: !cell.lead
                    width: 1
                    height: parent.height
                    color: Theme.alpha(Theme.line, 0.85)
                }
                Row {
                    id: inside

                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Rectangle {
                        visible: cell.dot !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 8
                        radius: 4
                        color: cell.dot !== "" ? cell.dot : "transparent"
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 14
                        weight: cell.lead ? 800 : 700
                        tracking: 0.04
                        lineHeightFactor: 1
                        color: cell.ink
                        text: cell.text
                    }
                }
            }

            Cell {
                lead: true
                ink: Theme.void_
                text: broadcast.battle.title ?? ""
            }
            Cell {
                readonly property var who: broadcast.battle.ahead ?? ({})

                ink: who.player ? Theme.volt : Theme.chalk
                dot: who.colour ?? ""
                text: who.code ?? ""
            }
            Cell {
                ink: Theme.fog
                text: broadcast.battle.gap ?? ""
            }
            Cell {
                readonly property var who: broadcast.battle.behind ?? ({})

                ink: who.player ? Theme.volt : Theme.chalk
                dot: who.colour ?? ""
                text: who.code ?? ""
            }
            Cell {
                objectName: "raceForecast"
                ink: Theme.info
                text: broadcast.battle.forecast ?? ""
            }
        }
        Rectangle {
            width: parent.width
            height: 2
            color: Theme.volt
        }
    }

    Item {
        id: plate

        objectName: "raceCard"
        readonly property int which: broadcast.card.id ?? 0
        readonly property bool leaving: broadcast.card.leaving === true
        readonly property string kind: broadcast.card.kind ?? ""
        readonly property color colour: broadcast.card.colour ?? Theme.slate
        readonly property bool mine: broadcast.card.player === true
        // How far each part has come in, 0 to 1
        property real curtain: 1
        property real risen: 1
        property real slid: 1
        property real barred: 1
        property real gone: 0

        visible: which > 0
        width: 380
        height: 24 + 96 + 36
        opacity: 1 - gone
        transform: Translate {
            x: -28 * plate.gone
        }
        onWhichChanged: {
            leaves.stop();
            gone = 0;
            if (which > 0)
                comes.restart();
        }
        onLeavingChanged: if (leaving)
            leaves.restart()

        ParallelAnimation {
            id: comes

            NumberAnimation {
                target: plate
                property: "curtain"
                from: 0
                to: 1
                duration: 620
            }
            SequentialAnimation {
                PropertyAction { target: plate; property: "risen"; value: 0 }
                PauseAnimation { duration: 300 }
                Ease { target: plate; property: "risen"; to: 1; duration: 560 }
            }
            SequentialAnimation {
                PropertyAction { target: plate; property: "slid"; value: 0 }
                PauseAnimation { duration: 500 }
                Ease { target: plate; property: "slid"; to: 1; duration: 420 }
            }
            SequentialAnimation {
                PropertyAction { target: plate; property: "barred"; value: 0 }
                PauseAnimation { duration: 680 }
                Ease { target: plate; property: "barred"; to: 1; duration: 440 }
            }
        }
        NumberAnimation {
            id: leaves

            target: plate
            property: "gone"
            to: 1
            duration: 340
            easing.type: Easing.InQuad
        }

        // The driver's colour behind them
        Rectangle {
            y: 24
            width: 104
            height: 96
            gradient: Gradient {
                GradientStop { position: 0; color: plate.colour }
                GradientStop { position: 1; color: broadcast.mixed(plate.colour, 0.3) }
            }
        }
        Rectangle {
            x: 104
            y: 24
            width: parent.width - 104
            height: 96
            color: Theme.alpha(Theme.void_, 0.94)

            Rectangle {
                width: parent.width
                height: 3
                color: plate.mine ? Theme.volt : plate.colour
            }
            UiText {
                x: 14 + 36 * (1 - plate.slid)
                anchors.verticalCenter: parent.verticalCenter
                role: "disp"
                size: 26
                lineHeightFactor: 1.02
                opacity: plate.slid
                color: plate.mine ? Theme.volt : Theme.chalk
                text: broadcast.card.code ?? ""
            }
            Badge {
                visible: plate.mine
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                opacity: plate.slid
                tone: "player"
                variant: "solid"
                size: "sm"
                text: "You"
            }
        }
        // Their head past the card's top edge
        DriverSilhouette {
            x: (104 - width) / 2
            y: 120 - height + height * 0.42 * (1 - plate.risen)
            height: 112
            width: implicitWidth
            opacity: plate.risen
            colour: plate.colour
        }
        // It opens in the driver's colour, in from the left and out to the right
        Rectangle {
            readonly property real from: Math.max(0, (plate.curtain - 0.58) / 0.42)
            readonly property real to: Math.min(1, plate.curtain / 0.42)

            visible: plate.curtain < 1
            x: parent.width * from
            y: 24
            width: parent.width * (to - from)
            height: 96
            color: plate.colour
        }
        Item {
            y: 120
            width: parent.width * plate.barred
            height: 36
            clip: true

            Rectangle {
                id: bar

                readonly property color ink: plate.kind === "fastestLap" || plate.kind === "retired" ? Theme.chalk : Theme.void_

                width: plate.width
                height: 36
                color: ({ winner: Theme.podiumGold, newLeader: Theme.volt, fastestLap: Theme.best, pitStop: Theme.chalk })[plate.kind] ?? Theme.loss

                Row {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12

                    UiText {
                        objectName: "raceCardWord"
                        anchors.verticalCenter: parent.verticalCenter
                        role: "disp"
                        size: 17
                        lineHeightFactor: 1
                        color: bar.ink
                        text: broadcast.words[plate.kind] ?? ""
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 15
                        weight: 700
                        lineHeightFactor: 1
                        color: bar.ink
                        text: broadcast.card.detail ?? ""
                    }
                }
                Row {
                    readonly property string compound: broadcast.card.compound ?? ""

                    visible: compound !== ""
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    CompoundGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        compound: parent.compound
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 13
                        weight: 700
                        lineHeightFactor: 1
                        color: bar.ink
                        text: broadcast.compounds[parent.compound] ?? parent.compound
                    }
                }
            }
        }
    }
}
