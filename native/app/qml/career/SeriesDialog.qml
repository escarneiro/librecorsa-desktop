pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A championship of the ladder: how it stands or ended for the player, its terms, cars and circuits
ModalSheet {
    id: dialog

    required property QtObject careers
    /// CareerPages::series
    property var series: ({})

    signal seasonAsked(int season)
    signal seriesTaken

    component Heading: UiText {
        role: "lbl"
    }

    title: series.title || ""
    subtitle: [
        Badge {
            size: "sm"
            text: dialog.series.discipline || ""
        },
        Badge {
            size: "sm"
            tone: "info"
            text: dialog.series.tier || ""
        }
    ]

    Column {
        width: parent.width
        visible: !!dialog.series.live
        spacing: 8

        Row {
            spacing: 10

            Heading {
                anchors.verticalCenter: parent.verticalCenter
                text: "Current season"
            }
            Badge {
                size: "sm"
                text: dialog.series.live ? dialog.series.live.badge.text : ""
                tone: dialog.series.live ? dialog.series.live.badge.tone : "neutral"
                icon: dialog.series.live ? dialog.series.live.badge.icon : ""
            }
        }
        Figures {
            width: parent.width
            figures: dialog.series.live ? dialog.series.live.figures : []
        }
        Item {
            width: parent.width
            height: 24

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                size: 13
                text: "Mulligans left"
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Repeater {
                    model: dialog.series.live ? dialog.series.live.most : 0

                    Rectangle {
                        required property int index

                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 5
                        color: dialog.series.live && index < dialog.series.live.left ? Theme.chalk : Theme.titanium
                        border.width: 1
                        border.color: Theme.keyline
                    }
                }
                UiText {
                    role: "data"
                    size: 13
                    color: Theme.chalk
                    text: dialog.series.live ? dialog.series.live.mulligans : ""
                }
            }
        }
    }
    Column {
        width: parent.width
        visible: !!dialog.series.record
        spacing: 8

        Row {
            spacing: 10

            Heading {
                anchors.verticalCenter: parent.verticalCenter
                text: "Your record"
            }
            Badge {
                size: "sm"
                text: dialog.series.record ? dialog.series.record.badge.text : ""
                tone: dialog.series.record ? dialog.series.record.badge.tone : "neutral"
                icon: dialog.series.record ? dialog.series.record.badge.icon : ""
            }
        }
        Figures {
            width: parent.width
            figures: dialog.series.record ? dialog.series.record.figures : []
        }
        Item {
            Nav.zone: "modalMain"
            width: parent.width
            height: 40

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "hint"
                text: dialog.series.record ? [dialog.series.record.car.title, dialog.series.record.line].join(" · ") : ""
            }
            Button {
                anchors.right: parent.right
                size: "sm"
                icon: "next"
                text: "Season summary"
                onClicked: dialog.seasonAsked(dialog.series.record.season)
            }
        }
    }
    Figures {
        width: parent.width
        columns: 2
        figures: dialog.series.figures || []
    }
    Column {
        width: parent.width
        spacing: 8

        Heading {
            text: "Cars"
        }
        Grid {
            id: cars

            width: parent.width
            columns: 2
            spacing: 8

            Repeater {
                model: dialog.series.cars || []

                Well {
                    id: car

                    required property var modelData

                    width: (cars.width - 8) / 2
                    height: 56

                    CareerCar {
                        x: 6
                        y: 6
                        width: 76
                        height: 44
                        pad: 4
                        car: car.modelData
                    }
                    Column {
                        x: 92
                        width: parent.width - x - 8
                        anchors.verticalCenter: parent.verticalCenter

                        UiText {
                            width: parent.width
                            role: "rowLabel"
                            size: 13
                            elide: Text.ElideRight
                            text: car.modelData.title
                        }
                        UiText {
                            visible: car.modelData.missing
                            role: "hint"
                            text: "Not installed"
                        }
                    }
                }
            }
        }
    }
    Column {
        id: calendar

        width: parent.width
        spacing: 4

        Heading {
            text: "Calendar"
        }
        Repeater {
            model: dialog.series.calendar || []

            Item {
                id: circuit

                required property var modelData

                width: calendar.width
                height: 24

                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 80
                    size: 13
                    elide: Text.ElideRight
                    color: circuit.modelData.missing ? Theme.slate : Theme.chalk
                    text: circuit.modelData.name
                }
                UiText {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 12
                    color: Theme.slate
                    text: circuit.modelData.length
                }
            }
        }
    }
    Column {
        width: parent.width
        spacing: 6

        Heading {
            text: "Mandatory pit stops"
        }
        UiText {
            width: parent.width
            size: 13
            wrapMode: Text.Wrap
            text: (dialog.series.stops || []).length > 0 ? dialog.series.stops.join(" · ") : "No mandatory pit stops at any race length."
        }
    }
    Column {
        width: parent.width
        spacing: 6

        Heading {
            text: "Leads to"
        }
        UiText {
            width: parent.width
            size: 13
            wrapMode: Text.Wrap
            text: (dialog.series.next || []).length > 0 ? dialog.series.next.join(", ") : "Final championship on this ladder."
        }
    }

    footer: Item {
        width: parent ? parent.width : 0
        height: 44

        Button {
            anchors.right: take.visible ? take.left : parent.right
            anchors.rightMargin: take.visible ? 10 : 0
            variant: "ghost"
            text: "Close"
            Nav.entry: !take.visible
            onClicked: dialog.dismiss()
        }
        Button {
            id: take

            objectName: "careerTakeSeries"
            anchors.right: parent.right
            visible: !!dialog.series.button
            variant: "primary"
            icon: "race"
            text: dialog.series.button || ""
            Nav.entry: visible
            onClicked: {
                dialog.close();
                dialog.careers.chooseSeries(dialog.series.id);
                dialog.seriesTaken();
            }
        }
    }
}
