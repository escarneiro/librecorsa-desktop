pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"
import "../race" as Race

// A room's race control over the whole race, for its race directors: the flags, a message to everybody, and for the
// host another start (the web's RaceControlConsole)
Card {
    id: card

    required property QtObject room
    readonly property var is: room.control
    readonly property bool over: is.kind === "chequered"
    property string limit: "80"
    property bool refused: false
    property string asks: ""

    readonly property var questions: ({
        red: { title: "Stop the race with a red flag?", confirm: "Red flag",
            text: "Every driver slows to 80 km/h and returns to the pit lane. Then wave green to resume, or restart the race in running order." },
        chequered: { title: "Show the chequered flag?", confirm: "Chequered flag",
            text: "The race ends when the leader completes the lap it's on. Everyone else finishes on their next crossing of the line." },
        order: { title: "Restart the race in running order?", confirm: "Restart",
            text: "This race ends for everyone and a new one starts with the grid in the order the cars are running now." },
        grid: { title: "Restart the race from the grid?", confirm: "Restart",
            text: "This race ends for everyone and a new one starts, lined up as the lobby lines it up." }
    })

    function show(kind) {
        refused = !room.wave(kind, Number(limit));
    }
    function ask(what) {
        asks = what;
        question.open();
    }
    function send() {
        const text = message.text.trim();
        if (text === "")
            return;
        refused = !room.tellAll(text);
        if (!refused)
            message.text = "";
    }

    title: "Race control"
    description: "Flags cover the whole race. Each car is judged on its own speed under them: too fast for too long is a 5 s penalty when the room has penalties on."
    spacing: 14
    action: Row {
        spacing: 8

        Race.Flag {
            anchors.verticalCenter: parent.verticalCenter
            kind: card.is.drawn || "green"
        }
        UiText {
            objectName: "controlFlag"
            anchors.verticalCenter: parent.verticalCenter
            size: 14
            weight: 600
            text: card.is.words ?? ""
        }
    }

    Flow {
        width: parent.width
        spacing: 8

        Segmented {
            objectName: "controlLimit"
            options: (card.is.limits ?? []).map(n => ({ id: String(n), label: n + " km/h" }))
            value: card.limit
            onChosen: id => card.limit = id
        }
        Button {
            objectName: "controlFcy"
            size: "sm"
            enabled: !card.over
            text: "Full-course yellow"
            onClicked: card.show("fcy")
        }
        Button {
            objectName: "controlVsc"
            size: "sm"
            enabled: !card.over
            text: "Virtual safety car"
            onClicked: card.show("vsc")
        }
        Button {
            objectName: "controlGreen"
            size: "sm"
            enabled: card.is.neutral === true && card.is.ending !== true
            text: "Green flag"
            onClicked: card.show("green")
        }
        Button {
            objectName: "controlRed"
            size: "sm"
            variant: "danger"
            enabled: !card.over && card.is.kind !== "red"
            text: "Red flag"
            onClicked: card.ask("red")
        }
        Button {
            objectName: "controlChequered"
            size: "sm"
            icon: "chequered"
            enabled: !card.over
            text: "Chequered flag"
            onClicked: card.ask("chequered")
        }
    }
    UiText {
        width: parent.width
        role: "hint"
        wrapMode: Text.Wrap
        text: "Green comes 10 s after you call it. The chequered flag ends the race at the end of the leader's lap."
    }
    TextField {
        id: message

        objectName: "controlMessage"
        width: parent.width
        label: "Message to every driver"
        hint: "Shown on everyone's race control feed"
        maximumLength: 80
        onAccepted: card.send()
        trailing: Button {
            objectName: "controlSend"
            size: "sm"
            variant: "ghost"
            enabled: message.text.trim() !== ""
            text: "Send"
            onClicked: card.send()
        }
    }
    Flow {
        visible: card.is.hosts === true
        width: parent.width
        spacing: 8

        Button {
            objectName: "controlRestartOrder"
            size: "sm"
            icon: "restart"
            text: "Restart in running order"
            onClicked: card.ask("order")
        }
        Button {
            objectName: "controlRestartGrid"
            size: "sm"
            icon: "grid"
            text: "Restart from the grid"
            onClicked: card.ask("grid")
        }
    }
    UiText {
        objectName: "controlRefused"
        visible: card.refused
        width: parent.width
        size: 14
        color: Theme.loss
        wrapMode: Text.Wrap
        text: "That can't be done now: the race isn't running, or the result is final."
    }

    ConfirmDialog {
        id: question

        objectName: "controlQuestion"
        title: card.questions[card.asks]?.title ?? ""
        text: card.questions[card.asks]?.text ?? ""
        confirmLabel: card.questions[card.asks]?.confirm ?? ""
        cancelLabel: "Cancel"
        icon: "warning"
        onConfirmed: {
            if (card.asks === "red" || card.asks === "chequered")
                card.show(card.asks);
            else
                card.room.startAgain(card.asks === "order");
        }
    }
}
