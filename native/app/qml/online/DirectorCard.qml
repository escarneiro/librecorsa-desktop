pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "../career" as Career

// A room's race director calls one driver by hand (the web's RaceDirectorDialog)
Career.ModalSheet {
    id: card

    required property QtObject room
    property string peer
    readonly property var driver: room.players.find(p => p.peer === peer) ?? ({})
    readonly property var calls: driver.calls ?? []
    readonly property bool gone: driver.disqualified === true
    property int seconds: 15
    property bool refused: false

    function ask(who) {
        peer = who;
        refused = false;
        message.text = "";
        open();
    }
    function call(kind, number) {
        refused = !room.direct(peer, kind, number ?? 0, "");
    }
    function send() {
        const text = message.text.trim();
        if (text === "")
            return;
        refused = !room.direct(peer, "message", 0, text);
        if (!refused)
            message.text = "";
    }

    component Group: Column {
        id: group

        property string label
        property string hint
        default property alias content: buttons.data

        Nav.zone: "modalMain"
        width: parent ? parent.width : 0
        spacing: 8

        UiText {
            role: "fieldLabel"
            text: group.label
        }
        Flow {
            id: buttons

            width: parent.width
            spacing: 8
        }
        UiText {
            visible: text !== ""
            width: parent.width
            role: "hint"
            wrapMode: Text.Wrap
            text: group.hint
        }
    }
    component Order: Button {
        size: "sm"
        enabled: !card.gone
    }

    objectName: "directorCard"
    title: `Race director: ${driver.name ?? ""}`

    UiText {
        width: parent.width
        role: "body"
        wrapMode: Text.Wrap
        text: "Your calls reach every driver through the race control feed, and their penalties go into the official result."
    }
    UiText {
        objectName: "directorOwes"
        visible: text !== ""
        width: parent.width
        size: 14
        color: Theme.caution
        wrapMode: Text.Wrap
        text: card.driver.owes ?? ""
    }
    Group {
        label: "Time penalty, added at the flag"

        Order {
            objectName: "directorPlus5"
            text: "+5 s"
            onClicked: card.call("time", 5)
        }
        Order {
            text: "+10 s"
            onClicked: card.call("time", 10)
        }
        Stepper {
            objectName: "directorSeconds"
            from: 1
            to: 300
            value: card.seconds
            format: v => v + " s"
            onMoved: value => card.seconds = value
        }
        Order {
            objectName: "directorGive"
            text: "Give penalty"
            onClicked: card.call("time", card.seconds)
        }
    }
    Group {
        label: "Served in the pit lane"
        hint: "Served within 3 laps, or they're disqualified. Not served by the flag: 20 s added, plus a stop-go's seconds."

        Order {
            objectName: "directorDriveThrough"
            icon: "pitLane"
            text: "Drive-through"
            onClicked: card.call("drive_through")
        }
        Repeater {
            model: card.room.control.stopGos ?? []

            Order {
                required property int modelData

                text: modelData + " s stop-go"
                onClicked: card.call("stop_go", modelData)
            }
        }
    }
    Group {
        label: "Other calls"

        Order {
            objectName: "directorWarning"
            icon: "warning"
            text: "Warning"
            onClicked: card.call("warning")
        }
        Order {
            objectName: "directorPits"
            text: "Back to the pits"
            onClicked: card.call("pits")
        }
        Order {
            objectName: "directorDq"
            variant: "danger"
            text: "Disqualify"
            onClicked: outCard.open()
        }
    }
    TextField {
        id: message

        objectName: "directorMessage"
        Nav.zone: "modalMain"
        width: parent.width
        label: "Message to this driver"
        hint: "Shown on their race control feed"
        maximumLength: 80
        onAccepted: card.send()
        trailing: Button {
            size: "sm"
            variant: "ghost"
            enabled: message.text.trim() !== ""
            text: "Send"
            onClicked: card.send()
        }
    }
    UiText {
        objectName: "directorRefused"
        visible: card.refused
        width: parent.width
        size: 14
        color: Theme.loss
        wrapMode: Text.Wrap
        text: "That call can't be made now: the result is final or the driver isn't in this race."
    }
    Column {
        Nav.zone: "modalMain"
        width: parent.width
        spacing: 4

        Row {
            width: parent.width
            spacing: 12

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "fieldLabel"
                text: card.calls.length > 0 ? `Calls this race: ${card.driver.penalty ?? 0} s in penalties` : "No calls for this driver yet"
            }
            Button {
                objectName: "directorRescindAll"
                visible: card.calls.filter(c => c.open).length > 1
                size: "sm"
                variant: "ghost"
                text: "Rescind all penalties"
                onClicked: card.call("clear", 0)
            }
        }
        Repeater {
            model: card.calls.length

            Item {
                id: line

                required property int index
                readonly property var is: card.calls[index] ?? ({})

                width: parent.width
                height: 36

                UiText {
                    id: when

                    anchors.verticalCenter: parent.verticalCenter
                    width: 84
                    role: "mono"
                    size: 12
                    color: Theme.slate
                    text: line.is.at ?? ""
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    x: when.width
                    width: parent.width - x - (rescind.visible ? rescind.width + 8 : 0)
                    elide: Text.ElideRight
                    size: 14
                    text: line.is.text ?? ""
                }
                Button {
                    id: rescind

                    objectName: "directorRescind" + line.index
                    visible: line.is.open === true
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: "ghost"
                    text: "Rescind"
                    onClicked: card.call("clear", line.is.number)
                }
            }
        }
    }

    ConfirmDialog {
        id: outCard

        objectName: "directorDqCard"
        title: `Disqualify ${card.driver.name ?? ""}?`
        text: "Their car leaves the road for everyone and they're classified last. This can't be undone in this race."
        confirmLabel: "Disqualify"
        cancelLabel: "Keep them racing"
        icon: "warning"
        onConfirmed: card.call("dq")
    }
}
