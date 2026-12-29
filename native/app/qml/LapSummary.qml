import QtQuick
import "race" as Race
import "ui"

// What the lap just driven was like (the web's LapSummary.tsx): a line that goes by itself after a few seconds, and
// opens into a card with the sectors, the speeds and each corner's lowest speed against the best before. `lap` is
// HudModel's.
Item {
    id: summary

    required property var lap
    property bool open: false
    /// Nothing passes meanwhile
    property bool waiting: false
    /// The tallest that the card may be
    property real room: 900

    signal opened
    signal folded
    signal closed
    /// The lap is wanted as a file
    signal savedAsked
    /// The telemetry page is wanted
    signal telemetryAsked

    readonly property bool shown: lap.title !== undefined
    readonly property int number: lap.number ?? 0

    visible: shown
    width: 440
    height: open ? card.height : line.height
    onNumberChanged: {
        away.restart();
        appear.restart();
    }

    NumberAnimation {
        id: appear

        target: summary
        property: "opacity"
        from: 0
        to: 1
        duration: 200
    }
    Timer {
        id: away

        interval: 6000
        running: summary.shown && summary.visible && !summary.open && !summary.waiting && !over.hovered
        onTriggered: summary.closed()
    }
    HoverHandler {
        id: over
    }

    // The gap's arrow, or a bar with none
    component Arrow: Item {
        property int trend: 0
        property color ink

        width: 10
        height: 10
        Race.Trend {
            anchors.centerIn: parent
            visible: parent.trend !== 0
            up: parent.trend > 0
            size: 10
            colour: parent.ink
        }
        Rectangle {
            anchors.centerIn: parent
            visible: parent.trend === 0
            width: 8
            height: 2
            radius: 1
            color: parent.ink
        }
    }
    component StatusBadge: Badge {
        id: status

        property var state_: ({})
        visible: (state_.words ?? "") !== ""
        text: state_.words ?? ""
        tone: state_.tone ?? "neutral"
        icon: state_.icon ?? ""
        leading: state_.trend === undefined ? null : arrow

        Component {
            id: arrow

            Arrow {
                trend: status.state_.trend ?? 0
                ink: status.look.ink
            }
        }
    }
    // A figure with what it is under it
    component Figure: Well {
        property alias value: value.text
        property alias words: words.text
        property alias ink: value.color

        height: figure.height + 20
        Column {
            id: figure

            x: 12
            y: 10
            width: parent.width - 24
            spacing: 2
            UiText {
                id: value

                width: parent.width
                role: "data"
                size: 18
                lineHeightFactor: 1.25
                elide: Text.ElideRight
            }
            UiText {
                id: words

                width: parent.width
                role: "hint"
                lineHeightFactor: 1.25
                wrapMode: Text.Wrap
            }
        }
    }

    // The line
    Item {
        id: line

        objectName: "lapLine"
        visible: !summary.open
        anchors.right: parent.right
        width: row.width + 14 + 8 + 36 + 8
        height: 50

        BoxShadow {
            anchors.fill: parent
            radius: Theme.rowRadius
            offsetY: Theme.popShadow.y
            blur: Theme.popShadow.blur
            colour: Theme.popShadow.colour
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.rowRadius
            color: Theme.alpha(Theme.void_, 0.84)
            border.width: 1
            border.color: Theme.white(0.1)
        }
        MouseArea {
            id: opener

            objectName: "lapOpener"
            width: row.x + row.width + 4
            height: parent.height
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: summary.opened()
        }
        Row {
            id: row

            x: 15
            height: parent.height
            spacing: 14
            opacity: opener.containsMouse ? 0.85 : 1

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "data"
                size: 12
                color: Theme.slate
                text: summary.lap.title ?? ""
            }
            UiText {
                objectName: "lapTime"
                anchors.verticalCenter: parent.verticalCenter
                role: "data"
                size: 24
                lineHeightFactor: 1
                text: summary.lap.time ?? ""
            }
            StatusBadge {
                objectName: "lapStatus"
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                state_: summary.lap.line ?? ({})
            }
            // A best sector is a full bar, a slower one only its outline
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Repeater {
                    model: summary.lap.sectors ?? []

                    Rectangle {
                        required property var modelData

                        anchors.verticalCenter: parent.verticalCenter
                        width: 22
                        height: modelData.slower ? 6 : 8
                        radius: height / 2
                        color: modelData.slower ? "transparent" : modelData.colour
                        border.width: modelData.slower ? 1.5 : 0
                        border.color: modelData.colour
                    }
                }
            }
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "next"
                size: 12
                colour: Theme.slate
            }
        }
        IconButton {
            anchors.right: parent.right
            anchors.rightMargin: 7
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            icon: "close"
            label: "Dismiss lap summary"
            activeFocusOnTab: false
            onClicked: summary.closed()
        }
    }

    // The glass blurs the scene, not the rest of the HUD: that is kept from showing through
    Rectangle {
        anchors.fill: card
        visible: card.visible
        radius: Theme.sheetRadius
        color: Theme.alpha(Theme.void_, 0.88)
    }
    // The card
    Sheet {
        id: card

        objectName: "lapCard"
        visible: summary.open
        width: parent.width
        padding: 20
        height: Math.min(implicitHeight, summary.room)

        Flickable {
            width: parent.width
            height: Math.min(inside.height, summary.room - 40)
            contentHeight: inside.height
            interactive: contentHeight > height
            clip: interactive
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: inside

                width: parent.width
                spacing: 14

                Column {
                    width: parent.width
                    spacing: 8

                    Item {
                        width: parent.width
                        height: 36

                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "h3"
                            text: summary.lap.title ?? ""
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            StatusBadge {
                                anchors.verticalCenter: parent.verticalCenter
                                state_: summary.lap.card ?? ({})
                            }
                            IconButton {
                                objectName: "lapFolder"
                                size: "sm"
                                icon: "expand"
                                label: "Collapse lap summary"
                                activeFocusOnTab: false
                                onClicked: summary.folded()
                            }
                        }
                    }
                    UiText {
                        role: "data"
                        size: 46
                        lineHeightFactor: 1
                        tracking: -0.02
                        text: summary.lap.time ?? ""
                    }
                }

                Row {
                    id: sectors

                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: summary.lap.sectors ?? []

                        Figure {
                            required property var modelData

                            width: (sectors.width - 12) / 3
                            value: modelData.time
                            words: modelData.words
                            ink: modelData.colour
                        }
                    }
                }
                Row {
                    id: figures

                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: summary.lap.figures ?? []

                        Figure {
                            required property var modelData

                            width: (figures.width - 18) / 4
                            value: modelData.value
                            words: modelData.words
                        }
                    }
                }
                Well {
                    width: parent.width
                    height: 47

                    UiText {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        size: 13
                        weight: 600
                        color: Theme.fog
                        text: "Theoretical best"
                    }
                    UiText {
                        objectName: "lapTheoretical"
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        role: "data"
                        size: 18
                        text: summary.lap.theoretical ?? ""
                    }
                }

                // The lowest speed through each corner; the pointer picks whose figures show
                Well {
                    id: chart

                    readonly property var corners: summary.lap.corners ?? []
                    property int pointed: -1
                    readonly property int picked: pointed >= 0 && pointed < corners.length ? pointed : summary.lap.picked ?? 0
                    readonly property var now: corners[picked] ?? null
                    readonly property real step: (bars.width + 3) / Math.max(1, corners.length)

                    width: parent.width
                    height: chartInside.height + 22

                    Column {
                        id: chartInside

                        x: 12
                        y: 12
                        width: parent.width - 24
                        spacing: 8

                        Item {
                            width: parent.width
                            height: 18

                            UiText {
                                id: chartTitle

                                size: 13
                                weight: 600
                                lineHeightFactor: 1.25
                                color: Theme.fog
                                text: "Minimum speed per corner"
                            }
                            Row {
                                id: reading

                                anchors.right: parent.right
                                visible: chart.now !== null
                                spacing: 6

                                UiText {
                                    id: cornerNumber

                                    role: "data"
                                    size: 12
                                    text: "T" + (chart.now?.number ?? "")
                                }
                                UiText {
                                    objectName: "lapCornerName"
                                    role: "data"
                                    size: 12
                                    color: Theme.slate
                                    width: Math.min(implicitWidth, chartInside.width - chartTitle.width - cornerNumber.width - cornerSpeed.width - cornerChange.width - 30)
                                    elide: Text.ElideRight
                                    text: chart.now?.name ?? ""
                                }
                                UiText {
                                    id: cornerSpeed

                                    role: "data"
                                    size: 12
                                    color: Theme.fog
                                    text: chart.now?.speed ?? ""
                                }
                                UiText {
                                    id: cornerChange

                                    role: "data"
                                    size: 12
                                    color: chart.now?.colour ?? Theme.slate
                                    text: chart.now?.change ?? ""
                                }
                            }
                        }
                        UiText {
                            visible: chart.corners.length === 0
                            role: "hint"
                            text: "No corner data for this lap."
                        }
                        Item {
                            id: bars

                            objectName: "lapBars"
                            visible: chart.corners.length > 0
                            width: parent.width
                            height: 84

                            Repeater {
                                model: chart.corners

                                Rectangle {
                                    required property var modelData
                                    required property int index

                                    x: index * chart.step
                                    width: chart.step - 3
                                    height: parent.height * modelData.height / 100
                                    y: parent.height - height
                                    radius: Math.min(width, height) / 2
                                    color: modelData.changed ? modelData.colour : Theme.keyline

                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: -2
                                        visible: index === chart.picked
                                        radius: Math.min(width, height) / 2
                                        color: "transparent"
                                        border.width: 2
                                        border.color: Theme.chalk
                                    }
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                onPositionChanged: mouse => chart.pointed = Math.max(0, Math.min(chart.corners.length - 1, Math.floor(mouse.x / chart.step)))
                                onExited: chart.pointed = -1
                            }
                        }
                        Item {
                            visible: chart.corners.length > 0
                            width: parent.width
                            height: 14

                            Repeater {
                                model: chart.corners

                                UiText {
                                    required property var modelData
                                    required property int index

                                    x: index * chart.step
                                    width: chart.step - 3
                                    horizontalAlignment: Text.AlignHCenter
                                    role: "data"
                                    size: 11
                                    lineHeightFactor: 1.25
                                    color: index === chart.picked ? Theme.chalk : Theme.slate
                                    text: modelData.number
                                }
                            }
                        }
                        Row {
                            visible: chart.corners.length > 0
                            spacing: 16

                            Repeater {
                                model: [{ words: "Faster", colour: Theme.gain }, { words: "Slower", colour: Theme.caution },
                                        { words: "Same", colour: Theme.keyline }]

                                Row {
                                    required property var modelData

                                    spacing: 6
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: modelData.colour
                                    }
                                    UiText {
                                        role: "hint"
                                        text: modelData.words
                                    }
                                }
                            }
                        }
                    }
                }

                Row {
                    anchors.right: parent.right
                    spacing: 8

                    Button {
                        objectName: "lapAnalyser"
                        size: "sm"
                        variant: "ghost"
                        text: "Lap telemetry"
                        activeFocusOnTab: false
                        onClicked: summary.telemetryAsked()
                    }
                    Button {
                        objectName: "lapSaver"
                        size: "sm"
                        variant: "ghost"
                        text: "Save ghost file"
                        activeFocusOnTab: false
                        onClicked: summary.savedAsked()
                    }
                    Button {
                        objectName: "lapCloser"
                        size: "sm"
                        text: "Close"
                        activeFocusOnTab: false
                        onClicked: summary.closed()
                    }
                }
            }
        }
    }
}
