pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A season's start: what it fixes, and then what it is about
Item {
    id: both

    required property QtObject careers
    readonly property var season: careers.career.season || ({})
    readonly property bool open: ask.visible || told.visible

    function start() {
        ask.open();
    }

    component Fact: Item {
        id: fact

        property string label
        property string value
        property string note

        width: parent ? parent.width : 0
        height: 42

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "fieldLabel"
            text: fact.label
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            UiText {
                role: "data"
                size: 15
                color: Theme.chalk
                text: fact.value
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                role: "hint"
                text: fact.note
            }
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
    }

    ModalSheet {
        id: ask

        objectName: "careerStartCard"
        title: "Start this season?"
        subtitle: UiText {
            role: "hint"
            text: both.season.series || ""
        }

        UiText {
            text: "Locked for this season"
        }
        Row {
            spacing: 12

            CareerCar {
                width: 96
                height: 54
                pad: 4
                car: both.season.car
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter

                UiText {
                    role: "hint"
                    text: "Car"
                }
                UiText {
                    role: "rowLabel"
                    text: both.season.car ? both.season.car.title : ""
                }
            }
        }
        Column {
            width: parent.width

            Fact {
                label: "Rounds"
                value: both.season.rounds || ""
            }
            UiText {
                width: parent.width
                bottomPadding: 10
                height: lineCount * lineBox + 10
                role: "hint"
                wrapMode: Text.Wrap
                text: (both.season.circuitNames || []).join(", ")
            }
            Fact {
                label: "Promotion"
                value: both.season.places || ""
                note: both.season.gridText || ""
            }
            Fact {
                label: "Mulligans"
                value: String(both.season.mulligans)
                note: both.season.bonus || ""
            }
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
        }
        UiText {
            width: parent.width
            role: "hint"
            wrapMode: Text.Wrap
            text: "You can still change race length, AI level, damage and qualifying between rounds."
        }

        footer: Item {
            width: parent ? parent.width : 0
            height: 44

            Button {
                anchors.right: go.left
                anchors.rightMargin: 10
                variant: "ghost"
                text: "Close"
                onClicked: ask.dismiss()
            }
            Button {
                id: go

                objectName: "careerStartConfirm"
                anchors.right: parent.right
                variant: "primary"
                icon: "race"
                text: "Start season"
                Nav.entry: true
                onClicked: {
                    ask.close();
                    if (both.careers.startSeason())
                        told.open();
                }
            }
        }
    }
    ModalSheet {
        id: told

        objectName: "careerObjectivesCard"
        title: "Season objectives"
        subtitle: [
            Badge {
                size: "sm"
                tone: "info"
                text: both.season.series || ""
            },
            UiText {
                height: 20
                verticalAlignment: Text.AlignVCenter
                role: "hint"
                text: both.season.car ? `${both.season.car.title}   ${both.season.rounds}` : ""
            }
        ]

        UiText {
            width: parent.width
            wrapMode: Text.Wrap
            text: "Finish in the promotion places to move up, and complete bonus objectives for extra season score."
        }
        Column {
            width: parent.width

            Fact {
                height: 48
                label: both.season.target || ""
                value: "Promotion"
            }
            Repeater {
                model: both.season.aims || []

                Fact {
                    required property var modelData

                    height: 48
                    label: modelData.title
                    value: modelData.bonus
                }
            }
        }

        footer: Item {
            width: parent ? parent.width : 0
            height: 44

            Button {
                objectName: "careerObjectivesDone"
                anchors.right: parent.right
                variant: "primary"
                icon: "race"
                text: "Go to season"
                Nav.entry: true
                onClicked: told.dismiss()
            }
        }
    }
}
