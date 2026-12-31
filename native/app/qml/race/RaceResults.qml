pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A race's classification once the player has finished or is out (the web's RaceResults.tsx): their own race at a
// glance, the table, and the race again or the main menu. The car drives itself round behind it. Under the
// table the player's last races. For later: the replay.
FocusScope {
    id: page

    /// RaceModel
    required property QtObject race
    property string circuit
    /// SceneControls::recentRaces
    property var history: []
    readonly property var sheet: race.results
    readonly property var rows: sheet.rows ?? []
    readonly property var mine: sheet.mine ?? ({})
    readonly property bool out: (sheet.out ?? "") !== ""
    /// A press this soon after it opens was meant for the car (ms)
    readonly property int early: 700
    property bool ready: false

    /// SceneControls::careerRound
    property var career: ({})
    /// In a room only its host starts it anew
    property bool canRestart: true
    readonly property bool restarts: canRestart && (career.driven !== true || career.restarts === true)
    signal restartAsked
    /// There is one to watch
    property bool replays: false
    signal replayAsked
    signal menuAsked
    signal pauseAsked

    onVisibleChanged: {
        ready = false;
        if (visible) {
            forceActiveFocus();
            Qt.callLater(() => nav.focusZone("results"));
            settle.restart();
        }
    }
    Timer {
        id: settle

        interval: page.early
        onTriggered: page.ready = true
    }
    FocusNav {
        id: nav

        root: page
        enabled: page.visible && page.activeFocus
        autoFocus: false
        // There is nothing to go back to: Esc and B pause, as in the car
        onBack: page.pauseAsked()
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.alpha(Theme.void_, 0.55)
    }
    GlassArea {
        anchors.fill: box
        visible: page.visible
    }
    Rectangle {
        id: box

        objectName: "raceResultsCard"
        anchors.centerIn: parent
        width: Math.min(760, page.width - 32)
        height: Math.min(page.height - 32, body.fixed + table.contentHeight)
        radius: Theme.sheetRadius
        color: Theme.alpha(Theme.void_, 0.86)
        border.width: 1
        border.color: Theme.line

        Item {
            id: body

            /// All but the table
            readonly property real fixed: 40 + heading.height + 16 + wells.height + 16 + titles.height + 16 + foot.height

            x: 24
            y: 20
            width: parent.width - 48
            height: parent.height - 40

            Item {
                id: heading

                width: parent.width
                height: 34

                Row {
                    anchors.verticalCenter: parent.verticalCenter

                    UiText {
                        objectName: "raceResultsOut"
                        visible: page.out
                        role: "h2"
                        size: 26
                        color: Theme.loss
                        text: page.sheet.out ?? ""
                    }
                    UiText {
                        visible: page.out
                        role: "h2"
                        size: 26
                        color: Theme.slate
                        text: " · "
                    }
                    UiText {
                        role: "h2"
                        size: 26
                        width: Math.min(implicitWidth, heading.width - badges.width - 12 - x)
                        elide: Text.ElideRight
                        text: page.circuit
                    }
                }
                Row {
                    id: badges

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Badge {
                        visible: text !== ""
                        tone: "bad"
                        icon: page.sheet.disqualified ? "trackLimits" : "damage"
                        text: page.sheet.badge ?? ""
                    }
                    Badge {
                        visible: text !== ""
                        variant: "outline"
                        text: page.sheet.laps ?? ""
                    }
                    Badge {
                        visible: text !== ""
                        tone: "warn"
                        icon: "trackLimits"
                        text: page.sheet.limits ?? ""
                    }
                    Badge {
                        objectName: "raceResultsState"
                        tone: page.sheet.closed ? "neutral" : "warn"
                        variant: page.sheet.closed ? "outline" : "soft"
                        icon: page.sheet.closed ? "check" : ""
                        text: page.sheet.state ?? ""
                    }
                }
            }

            // The player's own race: the place, the places won from the grid, the best lap
            Row {
                id: wells

                y: heading.height + 16
                spacing: 10

                component Cell: Well {
                    property alias after: hint.text
                    default property alias shown: figure.data

                    width: (body.width - 20) / 3
                    height: 64

                    Row {
                        id: figure

                        x: 16
                        y: 9
                        height: 28
                        spacing: 4
                    }
                    UiText {
                        id: hint

                        x: 16
                        y: 38
                        width: parent.width - 32
                        elide: Text.ElideRight
                        size: 13
                        color: Theme.slate
                        lineHeightFactor: 1.2
                    }
                }
                component Figure: UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "data"
                    size: 22
                    lineHeightFactor: 1.25
                }

                Cell {
                    after: page.sheet.detail ?? ""

                    Figure {
                        objectName: "raceResultsPlace"
                        color: page.out ? Theme.loss : Theme.volt
                        text: page.mine.place ?? ""
                    }
                }
                Cell {
                    readonly property int gained: page.mine.gained ?? 0

                    after: page.sheet.started ?? ""

                    Trend {
                        visible: parent.parent.gained !== 0
                        anchors.verticalCenter: parent.verticalCenter
                        size: 16
                        up: parent.parent.gained > 0
                        colour: up ? Theme.gain : Theme.loss
                    }
                    Figure {
                        readonly property int gained: page.mine.gained ?? 0

                        color: gained > 0 ? Theme.gain : gained < 0 ? Theme.loss : Theme.slate
                        text: gained !== 0 ? Math.abs(gained) : page.mine.moved ? "=" : "-"
                    }
                }
                Cell {
                    after: page.mine.fastest ? "Fastest lap" : "Best lap"

                    Figure {
                        color: page.mine.fastest ? Theme.best : Theme.chalk
                        text: page.mine.best ?? ""
                    }
                }
            }

            Item {
                id: titles

                y: wells.y + wells.height + 16
                width: parent.width
                height: 26

                component Heading: UiText {
                    role: "lbl"
                    size: 11
                    lineHeightFactor: 1
                }

                Heading {
                    x: 8
                    text: "Pos"
                }
                Heading {
                    x: table.gainedX
                    text: "+/-"
                }
                Heading {
                    x: table.driverX
                    text: "Driver"
                }
                Heading {
                    x: table.lapsEnd - width
                    text: "Laps"
                }
                Heading {
                    x: table.timeEnd - width
                    text: "Time"
                }
                Heading {
                    x: table.bestEnd - width
                    text: "Best"
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }
            Flickable {
                id: table

                readonly property real gainedX: 64
                readonly property real driverX: 118
                readonly property real bestEnd: width - 8
                readonly property real timeEnd: bestEnd - 120
                readonly property real lapsEnd: timeEnd - 180

                y: titles.y + titles.height
                width: parent.width
                height: foot.y - 16 - y
                contentWidth: width
                contentHeight: list.height + (last.visible ? last.height : 0)
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                Column {
                    id: list

                    width: parent.width

                    Repeater {
                        model: page.rows.length

                        Rectangle {
                            id: line

                            required property int index
                            readonly property var row: page.rows[index] ?? ({})

                            objectName: "raceResultsRow"
                            width: list.width
                            height: 44
                            color: row.player ? Theme.alpha(Theme.volt, 0.08) : "transparent"

                            component Mono: UiText {
                                role: "data"
                                size: 14
                                lineHeightFactor: 1.2
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Rectangle {
                                visible: !!line.row.player
                                width: 2
                                height: parent.height
                                color: Theme.volt
                            }
                            Rectangle {
                                visible: line.index < page.rows.length - 1
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: Theme.white(0.05)
                            }
                            Badge {
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                size: "sm"
                                tone: line.row.player ? "player" : line.row.place === 1 ? "best" : "neutral"
                                variant: line.row.player ? "solid" : "soft"
                                text: "P" + (line.row.place ?? "")
                            }
                            Row {
                                x: table.gainedX
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4

                                Trend {
                                    visible: (line.row.gained ?? 0) !== 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    up: (line.row.gained ?? 0) > 0
                                    colour: up ? Theme.gain : Theme.loss
                                }
                                UiText {
                                    readonly property int gained: line.row.gained ?? 0

                                    role: "data"
                                    size: 13
                                    lineHeightFactor: 1.2
                                    color: gained > 0 ? Theme.gain : gained < 0 ? Theme.loss : Theme.slate
                                    text: gained !== 0 ? Math.abs(gained) : line.row.moved ? "=" : "-"
                                }
                            }
                            Rectangle {
                                x: table.driverX
                                anchors.verticalCenter: parent.verticalCenter
                                width: 4
                                height: 16
                                radius: 2
                                color: line.row.colour ?? "transparent"
                            }
                            Row {
                                x: table.driverX + 14
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 10

                                UiText {
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: 15
                                    weight: 600
                                    lineHeightFactor: 1.2
                                    color: line.row.player ? Theme.chalk : Theme.fog
                                    text: line.row.code ?? ""
                                }
                                Badge {
                                    anchors.verticalCenter: parent.verticalCenter
                                    // Nobody in a room is the computer's
                                    visible: line.row.player === true || page.sheet.online !== true
                                    size: "sm"
                                    tone: line.row.player ? "player" : "neutral"
                                    variant: line.row.player ? "solid" : "outline"
                                    text: line.row.player ? "You" : "AI"
                                }
                            }
                            Mono {
                                x: table.lapsEnd - width
                                color: Theme.fog
                                text: line.row.laps ?? ""
                            }
                            Column {
                                x: table.timeEnd - width
                                anchors.verticalCenter: parent.verticalCenter

                                Row {
                                    anchors.right: parent.right
                                    spacing: 8

                                    Badge {
                                        visible: text !== ""
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: "sm"
                                        tone: "bad"
                                        text: line.row.penalty ?? ""
                                    }
                                    UiText {
                                        role: "data"
                                        size: 14
                                        lineHeightFactor: 1.2
                                        color: ({ lost: Theme.loss, running: Theme.info, lapped: Theme.fog })[line.row.tone] ?? Theme.chalk
                                        text: line.row.time ?? ""
                                    }
                                }
                                UiText {
                                    visible: text !== ""
                                    anchors.right: parent.right
                                    size: 11
                                    lineHeightFactor: 1.2
                                    color: Theme.fog
                                    text: line.row.why ?? ""
                                }
                            }
                            Row {
                                x: table.bestEnd - width
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Icon {
                                    visible: !!line.row.fastest
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "lapTimes"
                                    size: 12
                                    colour: Theme.best
                                }
                                UiText {
                                    role: "data"
                                    size: 14
                                    lineHeightFactor: 1.2
                                    color: line.row.fastest ? Theme.best : Theme.chalk
                                    text: line.row.best ?? ""
                                }
                            }
                        }
                    }
                }

                // This one first
                Column {
                    id: last

                    y: list.height
                    width: parent.width
                    visible: page.history.length > 0
                    topPadding: 16

                    UiText {
                        x: 8
                        role: "h3"
                        text: "Your recent races"
                        bottomPadding: 8
                    }
                    Repeater {
                        model: page.history

                        Item {
                            id: past

                            required property int index
                            required property var modelData

                            objectName: "recentRace"
                            width: last.width
                            height: 36

                            component Small: UiText {
                                anchors.verticalCenter: parent.verticalCenter
                                role: "data"
                                size: 13
                                lineHeightFactor: 1.2
                            }

                            Rectangle {
                                visible: past.index < page.history.length - 1
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: Theme.white(0.05)
                            }
                            Small {
                                x: 8
                                size: 12
                                color: Theme.slate
                                text: past.modelData.date
                            }
                            UiText {
                                x: 88
                                anchors.verticalCenter: parent.verticalCenter
                                width: gainedCell.x - 80 - x
                                elide: Text.ElideRight
                                size: 13
                                weight: 600
                                lineHeightFactor: 1.2
                                color: Theme.fog
                                text: past.modelData.circuit
                            }
                            Row {
                                x: gainedCell.x - 72
                                anchors.verticalCenter: parent.verticalCenter

                                Small {
                                    color: past.modelData.out ? Theme.loss : Theme.chalk
                                    text: past.modelData.place
                                }
                                Small {
                                    color: Theme.slate
                                    text: "/" + past.modelData.field
                                }
                            }
                            Row {
                                id: gainedCell

                                readonly property int gained: past.modelData.gained

                                x: parent.width - 160
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4

                                Trend {
                                    visible: gainedCell.gained !== 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    up: gainedCell.gained > 0
                                    colour: up ? Theme.gain : Theme.loss
                                }
                                Small {
                                    color: gainedCell.gained > 0 ? Theme.gain : gainedCell.gained < 0 ? Theme.loss : Theme.slate
                                    text: gainedCell.gained !== 0 ? Math.abs(gainedCell.gained) : past.modelData.moved ? "=" : "-"
                                }
                            }
                            Small {
                                x: parent.width - 8 - width
                                color: Theme.fog
                                text: past.modelData.best
                            }
                        }
                    }
                }
            }

            Item {
                id: foot

                Nav.zone: "results"
                y: parent.height - height
                width: parent.width
                height: 58

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                PromptBar {
                    rule: false
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    width: parent.width - buttons.width - 12
                    // Beside three buttons there is room for one
                    prompts: [...(page.replays ? [] : [{ action: "select", label: "Select" }]), { action: "back", label: "Pause" }]
                }
                Row {
                    id: buttons

                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 8

                    Button {
                        objectName: "resultsMenu"
                        text: page.career.driven === true ? "Back to career" : "Main menu"
                        icon: "leave"
                        // All there is to do once the round has its result
                        variant: page.restarts ? "secondary" : "primary"
                        Nav.entry: !page.restarts
                        onClicked: if (page.ready)
                            page.menuAsked()
                    }
                    Button {
                        objectName: "resultsReplay"
                        visible: page.replays
                        text: "Watch replay"
                        icon: "replay"
                        onClicked: if (page.ready)
                            page.replayAsked()
                    }
                    Button {
                        objectName: "resultsRestart"
                        visible: page.restarts
                        Nav.entry: true
                        variant: "primary"
                        text: "Restart race"
                        icon: "restart"
                        onClicked: if (page.ready)
                            page.restartAsked()
                    }
                }
            }
        }
    }
}
