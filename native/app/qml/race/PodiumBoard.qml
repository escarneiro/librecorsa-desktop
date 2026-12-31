pragma ComponentBehavior: Bound

import QtQuick
import "../ui"

// The podium over the circuit from the air: the first three on their steps, the fourth to the tenth beside them, and
// the race's fastest lap, and what a career's round did to the championship (the web's PodiumBoard.tsx).
Item {
    id: page

    /// RaceShow's board, and how much of its time is over
    required property var board
    property real share: 0
    property string circuit

    signal skipAsked

    readonly property var podium: board.podium ?? []
    readonly property var rest: board.rest ?? []
    readonly property var fastest: board.fastest ?? null
    /// In a career's round
    readonly property var championship: board.championship ?? null
    readonly property var inks: ({ lost: Theme.loss, running: Theme.info, lapped: Theme.fog, plain: Theme.chalk })
    /// It is laid out for a window of at least this size, and made smaller for one that isn't
    readonly property real fit: Math.min(1, width / 1100, height / 640)

    component Entrance: SequentialAnimation {
        id: entrance

        property Item of
        property int after: 0
        property int lasts: 440

        running: true

        PauseAnimation {
            duration: entrance.after
        }
        NumberAnimation {
            target: entrance.of
            property: "shown"
            from: 0
            to: 1
            duration: entrance.lasts
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.ease
        }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0.7) }
            GradientStop { position: 0.4; color: Theme.alpha(Theme.void_, 0.3) }
            GradientStop { position: 1; color: Theme.alpha(Theme.void_, 0.9) }
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: page.skipAsked()
    }

    Item {
        id: laid

        width: page.width / page.fit
        height: page.height / page.fit
        scale: page.fit
        transformOrigin: Item.TopLeft

        // The circuit, and how far they went
        Item {
            id: bug

            property real shown: 0

            x: 40
            y: 24
            width: plate.width * shown
            height: 38
            clip: true

            Entrance {
                of: bug
                lasts: 520
            }
            Rectangle {
                id: plate

                width: words.width + 34
                height: parent.height
                topRightRadius: Theme.rowRadius
                color: Theme.alpha(Theme.void_, 0.9)

                Rectangle {
                    width: 6
                    height: parent.height
                    color: Theme.volt
                }
                Rectangle {
                    width: parent.width - parent.topRightRadius
                    height: 2
                    color: Theme.volt
                }
                Row {
                    id: words

                    x: 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, laid.width - 300)
                        elide: Text.ElideRight
                        role: "disp"
                        size: 18
                        lineHeightFactor: 1
                        text: page.circuit
                    }
                    Rectangle {
                        visible: laps.visible
                        anchors.verticalCenter: parent.verticalCenter
                        width: 1
                        height: 14
                        color: Theme.line
                    }
                    UiText {
                        id: laps

                        readonly property int count: page.board.laps ?? 0
                        /// A career's series and round
                        readonly property string round: page.board.round ?? ""

                        objectName: "podiumBug"
                        visible: text !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        role: "mono"
                        size: 13
                        weight: 700
                        color: Theme.fog
                        text: round !== "" ? round : count > 1 ? count + " laps" : count === 1 ? "1 lap" : ""
                    }
                }
            }
        }

        Row {
            id: cards

            readonly property real room: laid.width - 80 - (tower.visible ? tower.width + 32 : 0)
            readonly property real wide: Math.min(860, room)

            x: 40 + (room - width) / 2
            anchors.bottom: extras.top
            anchors.bottomMargin: 12
            spacing: 12

            Repeater {
                model: [2, 1, 3]

                Item {
                    id: card

                    required property int modelData
                    readonly property var who: page.podium.find(it => it.position === modelData) ?? null
                    readonly property bool winner: modelData === 1
                    readonly property bool mine: who?.player === true
                    readonly property color colour: who?.colour ?? Theme.slate
                    readonly property color accent: mine ? Theme.volt : colour
                    readonly property int delay: winner ? 120 : modelData === 2 ? 320 : 480
                    property real shown: 0

                    objectName: who !== null ? "podiumCard" : ""
                    anchors.bottom: parent?.bottom
                    width: Math.min(winner ? 290 : 250, (cards.wide - 24) / 3)
                    height: face.height + step.height

                    Entrance {
                        of: card
                        after: card.delay
                    }

                    Rectangle {
                        id: face

                        visible: card.who !== null
                        width: parent.width
                        height: picture.height + foot.height
                        opacity: card.shown
                        transform: Translate {
                            y: 16 * (1 - card.shown)
                        }
                        topRightRadius: Theme.cardRadius
                        color: Theme.alpha(Theme.void_, 0.94)
                        border.width: card.mine ? 1 : 0
                        border.color: Theme.alpha(Theme.volt, 0.7)

                        // In the driver's colour
                        Rectangle {
                            id: picture

                            width: parent.width
                            height: driver.height + 46
                            topRightRadius: Theme.cardRadius
                            color: Theme.carbon

                            Print {
                                anchors.fill: parent
                                halftone: true
                                corner: Theme.cardRadius
                                ink: Theme.alpha(card.colour, 0.7)
                            }
                            Rectangle {
                                width: parent.width - parent.topRightRadius
                                height: 3
                                color: card.accent
                            }
                            UiText {
                                anchors.right: parent.right
                                anchors.rightMargin: 4
                                anchors.bottom: parent.bottom
                                role: "disp"
                                size: 110
                                lineHeightFactor: 1
                                color: Theme.alpha(Theme.chalk, 0.08)
                                text: card.who?.number ?? card.modelData
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 48
                                gradient: Gradient {
                                    GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0) }
                                    GradientStop { position: 1; color: Theme.void_ }
                                }
                            }
                            UiText {
                                objectName: text !== "" ? "podiumNumber" : ""
                                visible: text !== ""
                                anchors.right: parent.right
                                anchors.rightMargin: 14
                                y: 11
                                role: "disp"
                                size: 24
                                lineHeightFactor: 1
                                text: card.who?.number ?? ""
                            }
                            Rectangle {
                                width: place.implicitWidth + 24
                                height: 48
                                color: card.mine || card.winner ? Theme.volt : Theme.alpha(Theme.void_, 0.92)

                                UiText {
                                    id: place

                                    anchors.centerIn: parent
                                    role: "disp"
                                    size: 36
                                    lineHeightFactor: 1
                                    color: card.mine || card.winner ? Theme.void_ : Theme.chalk
                                    text: "P" + card.modelData
                                }
                            }
                            DriverSilhouette {
                                id: driver

                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                width: implicitWidth
                                height: Math.min(card.winner ? 200 : 170, laid.height * (card.winner ? 0.22 : 0.18))
                                colour: card.colour
                                // The third looks the other way
                                transform: Scale {
                                    origin.x: driver.width / 2
                                    xScale: card.modelData === 3 ? -1 : 1
                                }
                            }
                        }
                        Rectangle {
                            id: foot

                            y: picture.height
                            width: parent.width
                            height: 96
                            color: Theme.void_

                            Rectangle {
                                width: parent.width
                                height: 3
                                color: card.accent
                            }
                            Rectangle {
                                x: 14
                                y: 13
                                width: 6
                                height: 40
                                color: card.accent
                            }
                            Column {
                                x: 30
                                y: 13 + (40 - height) / 2
                                width: parent.width - 44

                                UiText {
                                    visible: text !== ""
                                    width: parent.width
                                    elide: Text.ElideRight
                                    role: "rowLabel"
                                    size: 14
                                    lineHeightFactor: 1.1
                                    color: Theme.fog
                                    text: card.who?.first ?? ""
                                }
                                UiText {
                                    objectName: "podiumName"
                                    width: parent.width
                                    elide: Text.ElideRight
                                    role: "disp"
                                    size: 24
                                    lineHeightFactor: 1.05
                                    color: card.mine ? Theme.volt : Theme.chalk
                                    text: card.who?.last ?? ""
                                }
                            }
                            Rectangle {
                                x: 14
                                y: 59
                                width: parent.width - 28
                                height: 1
                                color: Theme.alpha(Theme.line, 0.8)
                            }
                            Badge {
                                visible: card.mine
                                x: 14
                                y: 67
                                tone: "player"
                                variant: "solid"
                                size: "sm"
                                text: "You"
                            }
                            UiText {
                                visible: !card.mine
                                x: 14
                                y: 69
                                role: "mono"
                                size: 13
                                weight: 800
                                tracking: 0.12
                                color: Theme.slate
                                text: card.who?.code ?? ""
                            }
                            Rectangle {
                                anchors.right: parent.right
                                anchors.rightMargin: 14
                                y: 65
                                width: time.implicitWidth + 16
                                height: 24
                                radius: Theme.nubRadius
                                color: Theme.carbon

                                UiText {
                                    id: time

                                    objectName: "podiumGap"
                                    anchors.centerIn: parent
                                    role: "data"
                                    size: 13
                                    lineHeightFactor: 1
                                    color: page.inks[card.who?.tone ?? "plain"]
                                    text: card.who?.gap ?? ""
                                }
                            }
                        }
                    }
                    Rectangle {
                        id: step

                        visible: card.who !== null
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: [96, 64, 40][card.modelData - 1]
                        color: Theme.alpha(Theme.carbon, 0.92)
                        transform: Scale {
                            origin.y: step.height
                            yScale: 0.2 + 0.8 * card.shown
                        }

                        Rectangle {
                            width: parent.width
                            height: 2
                            color: card.mine ? Theme.volt : Theme.line
                        }
                        UiText {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 5
                            role: "disp"
                            size: 34
                            lineHeightFactor: 1
                            color: [Theme.podiumGold, Theme.podiumSilver, Theme.podiumBronze][card.modelData - 1]
                            text: card.modelData
                        }
                    }
                }
            }
        }

        // The fastest lap: who, and how fast
        Item {
            id: extras

            property real shown: 0

            anchors.horizontalCenter: cards.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 68
            width: bars.width * shown
            height: page.fastest !== null || page.championship !== null ? 38 : 0
            clip: true

            Entrance {
                of: extras
                after: 720
                lasts: 520
            }
            Row {
                id: bars

                spacing: 12

                Rectangle {
                    id: lap

                    objectName: "podiumFastest"
                    visible: page.fastest !== null
                    width: cells.width
                    height: 38
                    color: Theme.alpha(Theme.void_, 0.92)

                    Row {
                        id: cells

                        height: parent.height

                        Rectangle {
                            width: title.width + 28
                            height: parent.height
                            color: Theme.alpha(Theme.best, 0.15)

                            Row {
                                id: title

                                x: 14
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "lapTimes"
                                    size: 14
                                    colour: Theme.bestInk
                                }
                                UiText {
                                    anchors.verticalCenter: parent.verticalCenter
                                    role: "data"
                                    size: 14
                                    tracking: 0.04
                                    lineHeightFactor: 1
                                    color: Theme.bestInk
                                    text: "Fastest lap"
                                }
                            }
                        }
                        Item {
                            width: by.width + 28
                            height: parent.height

                            Row {
                                id: by

                                x: 14
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 8
                                    height: 8
                                    radius: 4
                                    color: page.fastest?.colour ?? "transparent"
                                }
                                UiText {
                                    anchors.verticalCenter: parent.verticalCenter
                                    role: "data"
                                    size: 14
                                    tracking: 0.04
                                    lineHeightFactor: 1
                                    color: page.fastest?.player ? Theme.volt : Theme.chalk
                                    text: [page.fastest?.first, page.fastest?.last].filter(it => it).join(" ")
                                }
                            }
                        }
                        Item {
                            width: figure.implicitWidth + 28
                            height: parent.height

                            Rectangle {
                                width: 1
                                height: parent.height
                                color: Theme.alpha(Theme.line, 0.85)
                            }
                            UiText {
                                id: figure

                                anchors.centerIn: parent
                                role: "data"
                                size: 14
                                tracking: 0.04
                                lineHeightFactor: 1
                                color: Theme.best
                                text: page.fastest?.lap ?? ""
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 2
                        color: Theme.best
                    }
                }

                // What the round did to the player's championship
                Rectangle {
                    id: season

                    readonly property var it: page.championship ?? ({})

                    objectName: "podiumChampionship"
                    visible: page.championship !== null
                    width: won.width
                    height: 38
                    color: Theme.alpha(Theme.void_, 0.92)

                    Row {
                        id: won

                        height: parent.height

                        Rectangle {
                            width: scored.implicitWidth + 28
                            height: parent.height
                            color: Theme.volt

                            UiText {
                                id: scored

                                anchors.centerIn: parent
                                role: "data"
                                size: 14
                                weight: 800
                                tracking: 0.04
                                lineHeightFactor: 1
                                color: Theme.void_
                                text: season.it.scored ?? ""
                            }
                        }
                        Item {
                            visible: season.it.place !== undefined
                            width: stands.width + 28
                            height: parent.height

                            Row {
                                id: stands

                                x: 14
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8

                                UiText {
                                    anchors.verticalCenter: parent.verticalCenter
                                    role: "data"
                                    size: 14
                                    tracking: 0.04
                                    lineHeightFactor: 1
                                    text: season.it.place ?? ""
                                }
                                UiText {
                                    readonly property int moved: season.it.moved ?? 0

                                    objectName: "podiumMoved"
                                    visible: moved !== 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    role: "data"
                                    size: 14
                                    lineHeightFactor: 1
                                    color: moved > 0 ? Theme.gain : Theme.loss
                                    text: (moved > 0 ? "▲ " : "▼ ") + Math.abs(moved)
                                }
                            }
                        }
                        Item {
                            width: total.implicitWidth + 28
                            height: parent.height

                            Rectangle {
                                width: 1
                                height: parent.height
                                color: Theme.alpha(Theme.line, 0.85)
                            }
                            UiText {
                                id: total

                                anchors.centerIn: parent
                                role: "data"
                                size: 14
                                tracking: 0.04
                                lineHeightFactor: 1
                                color: Theme.fog
                                text: season.it.total ?? ""
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 2
                        color: Theme.volt
                    }
                }
            }
        }

        // From the fourth on
        Rectangle {
            id: tower

            property real shown: 0

            visible: page.rest.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 40
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 68
            width: 380
            height: rows.height + 3
            topRightRadius: Theme.cardRadius
            color: Theme.alpha(Theme.void_, 0.94)
            opacity: shown
            transform: Translate {
                x: 84 * (1 - tower.shown)
            }

            Entrance {
                of: tower
                after: 560
                lasts: 480
            }
            Column {
                id: rows

                y: 3
                width: parent.width

                Repeater {
                    model: page.rest

                    Rectangle {
                        id: row

                        required property int index
                        required property var modelData
                        readonly property bool mine: modelData.player
                        readonly property bool apart: page.board.apart === true && index === page.rest.length - 1

                        objectName: "podiumRow"
                        width: rows.width
                        height: 37
                        color: mine ? Theme.volt : "transparent"
                        // Clear of the rounded corner
                        topRightRadius: index === 0 ? Theme.cardRadius - 3 : 0

                        Rectangle {
                            visible: row.index > 0
                            width: parent.width
                            height: row.apart ? 2 : 1
                            color: row.apart ? Theme.line : Theme.alpha(Theme.line, 0.6)
                        }
                        UiText {
                            x: 14
                            width: 28
                            horizontalAlignment: Text.AlignHCenter
                            anchors.verticalCenter: parent.verticalCenter
                            role: "data"
                            size: 14
                            weight: 800
                            color: row.mine ? Theme.void_ : Theme.fog
                            text: row.modelData.position
                        }
                        Rectangle {
                            x: 52
                            anchors.verticalCenter: parent.verticalCenter
                            width: 6
                            height: 20
                            color: row.modelData.colour
                            border.width: row.mine ? 1 : 0
                            border.color: Theme.alpha(Theme.void_, 0.5)
                        }
                        Row {
                            x: 68
                            anchors.verticalCenter: parent.verticalCenter
                            width: rows.width - 82 - gap.width - 10
                            clip: true
                            spacing: 4

                            UiText {
                                visible: text !== ""
                                role: "body"
                                weight: row.mine ? 600 : 400
                                color: row.mine ? Theme.alpha(Theme.void_, 0.85) : Theme.fog
                                text: row.modelData.first ?? ""
                            }
                            UiText {
                                objectName: "podiumRowName"
                                role: "body"
                                weight: 800
                                font.capitalization: row.modelData.first ? Font.AllUppercase : Font.MixedCase
                                color: row.mine ? Theme.void_ : Theme.chalk
                                text: row.modelData.last ?? ""
                            }
                        }
                        UiText {
                            id: gap

                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            role: "data"
                            size: 13
                            color: row.mine ? Theme.void_ : page.inks[row.modelData.tone]
                            text: row.modelData.gap
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width - parent.topRightRadius
                height: 3
                color: Theme.volt
            }
        }

        Button {
            objectName: "podiumContinue"
            anchors.right: parent.right
            anchors.rightMargin: 40
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 14
            variant: "primary"
            size: "sm"
            prompt: "Esc"
            padPrompt: "a"
            text: "Continue"
            onClicked: page.skipAsked()
        }
    }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 2
        color: Theme.alpha(Theme.line, 0.6)

        Rectangle {
            width: parent.width * page.share
            height: parent.height
            color: Theme.volt
        }
    }
}
