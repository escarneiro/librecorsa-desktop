pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A career's season: before it, its rounds, or what comes after it
Column {
    id: page

    required property QtObject careers
    /// "next", "schedule", "standings" or "scoring"
    property string view: "next"
    readonly property var career: careers.career
    readonly property var path: career.season ? career.season.path : ({})
    readonly property bool raceDone: careers.summary.kind === "race"
    readonly property bool choosing: !raceDone && career.phase === "choosing"
    readonly property bool finished: !raceDone && career.phase === "finished"

    signal viewAsked(string id)
    signal roundAsked(int round)
    signal startAsked
    signal switchAsked
    signal circuitsAsked
    signal raceSettingsAsked
    signal tabAsked(string id)
    signal careersAsked

    spacing: 12

    Row {
        width: parent.width
        visible: !page.raceDone && !page.choosing && !page.finished
        spacing: 12

        Tabs {
            id: views

            objectName: "careerViews"
            Nav.zone: "careerViews"
            size: "sm"
            tabs: [
                { id: "next", label: "Next race" },
                { id: "schedule", label: "Schedule" },
                { id: "standings", label: "Standings" },
                { id: "scoring", label: "Scoring" }
            ]
            value: page.view
            onChosen: id => page.viewAsked(id)
        }
        // The way up the ladder, about this season
        Well {
            width: parent.width - views.width - 12
            height: 44
            clip: true

            Row {
                x: 15
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                component Step: Row {
                    id: step

                    property string words
                    property string icon
                    property color ink: Theme.fog
                    property color sign: Theme.gain
                    property bool last: false

                    visible: words !== ""
                    spacing: 8

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: step.icon !== ""
                        name: step.icon
                        size: 14
                        colour: step.sign
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "hint"
                        color: step.ink
                        text: step.words
                    }
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !step.last
                        name: "next"
                        size: 14
                        colour: Theme.dim
                    }
                }

                Repeater {
                    model: page.path.done || []

                    Step {
                        required property var modelData

                        words: modelData
                        icon: "check"
                        ink: Theme.chalk
                    }
                }
                Badge {
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    tone: "info"
                    dot: "still"
                    text: page.path.current || ""
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !!page.path.next
                    name: "next"
                    size: 14
                    colour: Theme.dim
                }
                Step {
                    words: page.path.next || ""
                    last: !page.path.top
                }
                Step {
                    words: page.path.between || ""
                    ink: Theme.slate
                }
                Step {
                    words: page.path.top || ""
                    icon: "challenge"
                    ink: Theme.slate
                    sign: Theme.slate
                    last: true
                }
            }
        }
    }

    FocusScope {
        Nav.zone: "careerMain"
        width: parent.width
        height: main.height

        Loader {
            id: main

            width: parent.width
            focus: true
            sourceComponent: page.raceDone ? done
                : page.choosing ? choose
                : page.finished ? end
                : page.view === "schedule" ? schedule
                : page.view === "standings" ? table
                : page.view === "scoring" ? scoring
                : page.career.phase === "preseason" ? before : week
        }
    }

    Component {
        id: done

        RaceDone {
            careers: page.careers
        }
    }
    Component {
        id: before

        PreSeason {
            careers: page.careers
            onStartAsked: page.startAsked()
            onSwitchAsked: page.switchAsked()
            onCircuitsAsked: page.circuitsAsked()
        }
    }
    Component {
        id: week

        NextRace {
            careers: page.careers
            onSettingsAsked: page.raceSettingsAsked()
        }
    }
    Component {
        id: schedule

        Schedule {
            careers: page.careers
            onRoundAsked: n => page.roundAsked(n)
        }
    }
    Component {
        id: table

        SeasonTable {
            careers: page.careers
        }
    }
    Component {
        id: scoring

        Scoring {
            careers: page.careers
            onRoundAsked: n => page.roundAsked(n)
        }
    }
    // Between a promotion and the next season
    Component {
        id: choose

        Column {
            spacing: 12

            Card {
                width: parent.width
                title: "Choose your next series"

                SeriesGrid {
                    width: parent.width
                    list: page.career.choices || []
                    onChosen: id => page.careers.chooseSeries(id)
                }
            }
            KeepRacingStrip {
                width: parent.width
                careers: page.careers
                last: page.career.last
            }
        }
    }
    Component {
        id: end

        Card {
            padding: 20
            spacing: 14

            Item {
                width: parent.width
                height: 72

                Column {
                    spacing: 8

                    UiText {
                        role: "h2"
                        text: page.career.end ? page.career.end.title : ""
                    }
                    Row {
                        spacing: 8

                        Badge {
                            size: "sm"
                            variant: "solid"
                            text: page.career.end ? page.career.end.badge.text : ""
                            tone: page.career.end ? page.career.end.badge.tone : "neutral"
                            icon: page.career.end ? page.career.end.badge.icon : ""
                        }
                        Badge {
                            size: "sm"
                            text: page.career.title || ""
                        }
                    }
                }
                Well {
                    anchors.right: parent.right
                    width: total.width + 40
                    height: 72

                    Column {
                        id: total

                        anchors.centerIn: parent

                        UiText {
                            anchors.right: parent.right
                            role: "hint"
                            text: "Career score"
                        }
                        UiText {
                            anchors.right: parent.right
                            role: "data"
                            size: 26
                            lineHeightFactor: 1.2
                            color: Theme.chalk
                            text: page.career.end ? page.career.end.score : ""
                        }
                    }
                }
            }
            Figures {
                width: parent.width
                figures: page.career.history ? page.career.history.figures.filter(f => ["Seasons", "Promotions", "Wins", "Podiums"].includes(f.label)) : []
            }
            KeepRacingStrip {
                width: parent.width
                careers: page.careers
                last: page.career.last
            }
            Row {
                spacing: 12

                Button {
                    variant: "primary"
                    icon: "back"
                    text: "All careers"
                    Nav.entry: true
                    onClicked: page.careersAsked()
                }
                Button {
                    text: "History"
                    onClicked: page.tabAsked("history")
                }
                Button {
                    variant: "ghost"
                    text: "Ladder"
                    onClicked: page.tabAsked("ladder")
                }
            }
        }
    }
}
