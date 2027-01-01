pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Two players without any server, and a relay of one's own (the web's "More ways to connect")
Column {
    id: ways

    required property QtObject scene
    readonly property QtObject room: scene.room
    readonly property string stage: room.status.byHand ?? ""
    readonly property var values: scene.settingValues
    property bool saved: false
    property string relayError

    component Words: Column {
        property string title
        property string intro

        width: ways.width
        spacing: 2

        UiText {
            size: 15
            weight: 600
            text: parent.title
        }
        UiText {
            width: parent.width
            role: "hint"
            wrapMode: Text.Wrap
            text: parent.intro
        }
    }

    spacing: 12

    Words {
        title: "Connect by hand"
        intro: "Two players, straight to each other and without a server: each sends the other a token, in a chat say."
    }
    Flow {
        width: parent.width
        spacing: 8

        Button {
            objectName: "roomOffer"
            size: "sm"
            enabled: ways.stage !== "answer"
            text: "1. Create offer (host)"
            onClicked: {
                token.text = "";
                ways.room.offerByHand();
            }
        }
        Button {
            objectName: "roomAnswer"
            size: "sm"
            enabled: token.text.trim() !== "" && ways.stage !== "offer"
            text: "2. Accept offer"
            onClicked: {
                ways.room.answerByHand(token.text);
                token.text = "";
            }
        }
        Button {
            objectName: "roomTakeAnswer"
            size: "sm"
            enabled: token.text.trim() !== "" && ways.stage === "offer"
            text: "3. Accept answer (host)"
            onClicked: {
                ways.room.takeAnswerByHand(token.text);
                token.text = "";
            }
        }
    }
    TextField {
        id: token

        objectName: "roomToken"
        width: parent.width
        label: "Remote token"
        placeholder: "Paste token"
    }
    UiText {
        visible: ways.stage === "accepted" && ways.room.status.state !== "connected"
        size: 14
        weight: 500
        color: Theme.gain
        text: "Answer accepted. Connecting…"
    }
    TextField {
        objectName: "roomOwnToken"
        visible: (ways.stage === "offer" || ways.stage === "answer") && text !== ""
        width: parent.width
        label: "Your token"
        readOnly: true
        text: ways.room.status.token ?? ""
        trailing: Button {
            property bool copied: false

            size: "sm"
            icon: copied ? "copied" : "copy"
            text: copied ? "Copied" : "Copy"
            onClicked: {
                ways.room.copyToken();
                copied = true;
            }
        }
    }
    Button {
        visible: ways.stage !== ""
        size: "sm"
        variant: "ghost"
        text: "Reset"
        onClicked: {
            token.text = "";
            ways.room.leave();
        }
    }

    Rectangle {
        width: parent.width
        height: 1
        color: Theme.line
    }
    Words {
        title: "Custom TURN relay"
        intro: "Optional relay server for restricted networks."
    }
    TextField {
        id: relay

        objectName: "roomRelay"
        width: parent.width
        label: "Relay address"
        placeholder: "turn:host:3478"
        text: ways.values["desktop.relay"] ?? ""
        error: ways.relayError
        onTextChanged: ways.relayError = ""
    }
    Row {
        width: parent.width
        spacing: 10

        TextField {
            id: relayUser

            width: (parent.width - 10) / 2
            label: "Username"
            text: ways.values["desktop.relayUser"] ?? ""
        }
        TextField {
            id: relayPassword

            width: (parent.width - 10) / 2
            label: "Password"
            secret: true
            text: ways.values["desktop.relayPassword"] ?? ""
        }
    }
    Row {
        spacing: 8

        Button {
            objectName: "roomRelaySave"
            size: "sm"
            enabled: relay.text.trim() !== ""
            icon: ways.saved ? "success" : ""
            text: ways.saved ? "Saved" : "Save"
            onClicked: {
                const address = relay.text.trim();
                if (!/^turns?:/.test(address)) {
                    ways.relayError = "Address must start with turn: or turns:";
                    return;
                }
                ways.scene.setSettings({ "desktop.relay": address, "desktop.relayUser": relayUser.text.trim(), "desktop.relayPassword": relayPassword.text });
                ways.saved = true;
            }
        }
        Button {
            size: "sm"
            variant: "ghost"
            text: "Clear"
            onClicked: {
                relay.text = relayUser.text = relayPassword.text = "";
                ways.saved = false;
                ways.scene.setSettings({ "desktop.relay": "", "desktop.relayUser": "", "desktop.relayPassword": "" });
            }
        }
    }
}
