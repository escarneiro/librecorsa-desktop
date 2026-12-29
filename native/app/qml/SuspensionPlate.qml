import QtQuick
import "ui"

// How the tyres, the suspension and the air work, for whoever sets the car up (the web's F12026ChannelsPanel.tsx).
// `now` is HudModel's `suspension`.
Item {
    id: plate

    required property var now
    /// Of the car's class, as the title screen has it
    property string className
    property string classColour: "amber"

    readonly property var corners: ["LF", "RF", "LR", "RR"]

    visible: now.wheels !== undefined
    width: 320
    height: inside.height + 26

    component Label: UiText {
        role: "data"
        size: 9
        tracking: 0.18
        lineHeightFactor: 1.4
        font.capitalization: Font.AllUppercase
        color: Theme.slate
    }
    component Figure: UiText {
        role: "data"
        size: 11
        lineHeightFactor: 1.4
    }
    component Small: UiText {
        role: "mono"
        size: 9
        lineHeightFactor: 1.4
        color: Theme.slate
    }
    component Field: Well {
        property alias words: words.text
        property alias value: value.text
        property alias ink: value.color

        radius: Theme.nubRadius
        width: (inside.width - 12) / 3
        height: 45
        border.color: Theme.titanium

        Label {
            id: words

            x: 9
            y: 7
            tracking: 0.08
        }
        Figure {
            id: value

            x: 9
            y: 21
            size: 12
        }
    }

    BoxShadow {
        anchors.fill: parent
        radius: Theme.cardRadius
        offsetY: Theme.popShadow.y
        blur: Theme.popShadow.blur
        colour: Theme.popShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.cardRadius
        color: Theme.alpha(Theme.void_, 0.84)
        border.width: 1
        border.color: Theme.white(0.1)
    }
    Column {
        id: inside

        x: 15
        y: 13
        width: parent.width - 30

        Item {
            width: parent.width
            height: 16

            Row {
                height: parent.height
                spacing: 8

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.chalk
                    text: "Suspension & aero"
                }
                Badge {
                    size: "hud"
                    colour: plate.classColour
                    text: plate.className
                }
            }
            Badge {
                anchors.right: parent.right
                size: "hud"
                text: "RAC"
            }
        }
        Item {
            width: parent.width
            height: 23

            Label {
                y: 10
                color: Theme.fog
                text: "Suspension & grip"
            }
            Small {
                anchors.right: parent.right
                y: 10
                tracking: 0.06
                font.capitalization: Font.AllUppercase
                text: "Slip · Bumpstop"
            }
        }
        Item {
            width: 1
            height: 4
        }
        Grid {
            width: parent.width
            columns: 2
            columnSpacing: 12
            rowSpacing: 6

            Repeater {
                model: 4

                Well {
                    id: wheel

                    required property int index
                    readonly property var is: (plate.now.wheels ?? [])[index] ?? ({})

                    width: (inside.width - 12) / 2
                    height: 48
                    radius: Theme.nubRadius
                    border.color: Theme.titanium

                    Label {
                        id: cornerWord

                        x: 9
                        y: 8
                        text: plate.corners[wheel.index]
                    }
                    // Half-way between what is beside it
                    Row {
                        x: (cornerWord.x + cornerWord.width + gapRow.x - width) / 2
                        y: 6

                        Figure {
                            objectName: "suspensionSlip"
                            text: wheel.is.slip ?? ""
                        }
                        Small {
                            y: 2
                            text: "%SR"
                            leftPadding: 3
                        }
                    }
                    Row {
                        id: gapRow

                        anchors.right: parent.right
                        anchors.rightMargin: 9
                        y: 7

                        Figure {
                            size: 10
                            color: wheel.is.gapColour ?? Theme.slate
                            text: wheel.is.gap ?? ""
                        }
                        Small {
                            y: 1
                            text: "mm"
                            leftPadding: 3
                        }
                    }
                    Small {
                        id: gripWord

                        x: 9
                        y: 28
                        tracking: 0.04
                        font.capitalization: Font.AllUppercase
                        text: "Grip"
                    }
                    Rectangle {
                        x: gripWord.x + gripWord.width + 6
                        y: 31
                        width: parent.width - x - 43
                        height: 6
                        radius: 3
                        color: Theme.titanium

                        Rectangle {
                            width: Math.max(wheel.is.fill > 0 ? 6 : 0, parent.width * (wheel.is.fill ?? 0))
                            height: 6
                            radius: 3
                            color: wheel.is.gripColour ?? Theme.fog
                        }
                    }
                    Figure {
                        anchors.right: parent.right
                        anchors.rightMargin: 9
                        y: 28
                        size: 9
                        color: wheel.is.gripColour ?? Theme.fog
                        text: wheel.is.grip ?? ""
                    }
                }
            }
        }
        Item {
            width: parent.width
            height: 27

            Label {
                y: 10
                color: Theme.fog
                text: "Aero & differential"
            }
        }
        Row {
            spacing: 6

            Field {
                words: "Ride height"
                value: plate.now.height ?? ""
            }
            Field {
                words: "Aero balance"
                value: plate.now.balance ?? ""
                ink: Theme.info
            }
            Field {
                words: "Diff lock"
                value: plate.now.locking ?? ""
            }
        }
        Item {
            width: parent.width
            height: 10
        }
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        Item {
            width: parent.width
            height: 49

            Label {
                y: 8
                color: Theme.fog
                text: "Driver aids"
            }
            Row {
                y: 25
                spacing: 6

                Badge {
                    tone: plate.now.traction ? "warn" : "neutral"
                    variant: plate.now.traction ? "solid" : "soft"
                    icon: "tractionControl"
                    text: "TC"
                }
                Badge {
                    tone: plate.now.abs ? "warn" : "neutral"
                    variant: plate.now.abs ? "solid" : "soft"
                    icon: "abs"
                    text: "ABS"
                }
            }
            Badge {
                anchors.right: parent.right
                y: 29
                visible: plate.now.wall === true
                tone: "bad"
                variant: "solid"
                size: "hud"
                icon: "warning"
                text: "Wall"
            }
        }
    }
}
