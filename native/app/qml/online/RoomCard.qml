pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A private room: opened, joined, its code, and what the connection does (the room card of the web's MultiplayerPanel)
Card {
    id: card

    required property QtObject scene
    readonly property QtObject room: scene.room
    readonly property var status: room.status
    readonly property bool inRoom: (status.code ?? "") !== "" && status.state !== "failed"
    /// Said before anything is asked of the network
    property string joinHint
    readonly property bool joinReady: room.codeOf(code.text).length >= 3
    readonly property bool ownBad: own.text !== "" && !room.isOwnCode(own.text)

    /// The button that was pressed is gone in a room, and the cursor goes to the next thing to do
    property bool movesOn: false
    onInRoomChanged: {
        if (inRoom && movesOn)
            Qt.callLater(() => copy.forceActiveFocus());
        movesOn = false;
    }

    function join() {
        if (!joinReady) {
            joinHint = "Enter at least 3 characters.";
            return;
        }
        joinHint = "";
        room.join(code.text, joinPassword.text);
    }
    function host(fresh) {
        if (!fresh && ownBad)
            return;
        movesOn = !inRoom;
        room.host(fresh ? "" : own.text, fresh ? "" : password.text);
        code.text = "";
        joinHint = "";
    }

    readonly property bool asksPassword: status.asksPassword === true
    onAsksPasswordChanged: if (asksPassword)
        Qt.callLater(() => joinPassword.takeFocus())

    title: "Private room"
    spacing: 14
    action: Badge {
        objectName: "roomBadge"
        tone: ({ connected: "good", failed: "bad", idle: "neutral" })[card.status.state] ?? "info"
        variant: card.status.state === "idle" ? "outline" : "soft"
        text: ({
            connected: card.status.links + " connected", connecting: "Connecting", waiting: "Waiting for players",
            reconnecting: "Reconnecting"
        })[card.status.state] ?? "Not connected"
    }

    // Once in a room its own code leaves the field; one that asks for a password goes back into it
    Connections {
        target: card.room
        function onStatusChanged() {
            if (card.inRoom && card.status.state !== "failed" && card.status.inLobby)
                code.text = "";
        }
    }

    Well {
        visible: card.inRoom
        width: parent.width
        height: codeWords.height + 24

        Column {
            id: codeWords

            x: 16
            y: 12
            width: parent.width - 32
            spacing: 4

            UiText {
                objectName: "roomCode"
                role: "mono"
                size: 44
                weight: 700
                font.letterSpacing: 6
                lineHeightFactor: 1
                text: card.status.code ?? ""
            }
            UiText {
                role: "hint"
                text: card.status.hidden ? "Room code hidden (streamer mode)" : "Room code"
            }
            UiText {
                visible: card.status.protectedByPassword === true
                width: parent.width
                role: "hint"
                wrapMode: Text.Wrap
                text: "This room has a password. Drivers need it to join."
            }
        }
    }
    Row {
        visible: card.inRoom
        width: parent.width
        spacing: 8

        Button {
            id: copy

            property bool copied: false

            objectName: "roomCopy"
            Nav.entry: true
            width: (parent.width - 8) * 0.56
            variant: card.status.inLobby && card.room.players.length > 1 ? "secondary" : "primary"
            icon: copied ? "copied" : "copy"
            text: copied ? "Code copied" : "Copy room code"
            onClicked: {
                card.room.copyCode();
                copied = true;
                flash.restart();
            }

            Timer {
                id: flash

                interval: 2000
                onTriggered: copy.copied = false
            }
        }
        Button {
            objectName: "roomLeave"
            width: (parent.width - 8) * 0.44
            icon: "leave"
            text: card.status.hosts ? "Close room" : "Leave room"
            onClicked: {
                if (card.room.players.length > 1 && (card.status.hosts || card.status.racing))
                    leaveCard.open();
                else
                    card.room.leave();
            }
        }
    }

    Button {
        objectName: "roomHost"
        Nav.entry: true
        visible: !card.inRoom
        width: parent.width
        variant: card.joinReady ? "secondary" : "primary"
        enabled: !card.ownBad
        text: "Host a room"
        onClicked: card.host(false)
    }
    Disclosure {
        objectName: "roomOptions"
        visible: !card.inRoom
        width: parent.width
        moreLabel: "Room code and password"
        lessLabel: "Room code and password"

        TextField {
            id: own

            bottomPadding: 10

            objectName: "roomOwnCode"
            width: parent.width
            label: "Room code (optional)"
            placeholder: "Room code"
            maximumLength: 6
            hint: card.ownBad ? "" : "3 to 6 letters or numbers. Keep the same code every week and your league's drivers always find you."
            error: card.ownBad ? "Use 3 to 6 letters or numbers." : ""
            onTextChanged: {
                const clean = card.room.codeOf(text);
                if (clean !== text)
                    text = clean;
            }
        }
        TextField {
            id: password

            bottomPadding: 8
            objectName: "roomPassword"
            width: parent.width
            label: "Password (optional)"
            secret: true
            maximumLength: 64
            hint: "Drivers type it to join. Passwords are case-sensitive."
        }
    }

    TextField {
        id: code

        objectName: "roomJoinCode"
        width: parent.width
        label: card.inRoom ? "Join another room" : "Join a friend's room"
        placeholder: "Room code"
        // As "LC-ABC123" too
        maximumLength: 10
        secret: card.status.hidden === true
        error: card.joinHint !== "" ? card.joinHint : card.status.joinFailed ? card.status.words : ""
        onTextChanged: {
            if (text !== text.toUpperCase())
                text = text.toUpperCase();
            card.joinHint = "";
        }
        onAccepted: card.join()
        trailing: Button {
            objectName: "roomJoin"
            size: "sm"
            variant: card.joinReady && !card.inRoom ? "primary" : "secondary"
            text: "Join"
            onClicked: card.join()
        }
    }
    TextField {
        id: joinPassword

        objectName: "roomJoinPassword"
        visible: card.status.asksPassword === true || text !== ""
        width: parent.width
        label: "Room password"
        secret: true
        maximumLength: 64
        hint: "Passwords are case-sensitive."
        onAccepted: card.join()
    }
    SettingRow {
        visible: !card.inRoom
        label: "Join as a spectator"
        hint: "Watch the room's races live from any car, without driving"

        Toggle {
            objectName: "roomWatchOnly"
            checked: card.status.watches === true
            onToggled: on => card.room.setWatching(on)
        }
    }
    Button {
        objectName: "roomNew"
        visible: card.inRoom && card.status.hosts === true && !card.status.locked
        size: "sm"
        variant: "ghost"
        text: "New room"
        onClicked: card.host(true)
    }
    UiText {
        objectName: "roomWords"
        visible: !["idle", "connected"].includes(card.status.state) && !card.status.joinFailed
        width: parent.width
        size: 14
        weight: card.status.state === "failed" ? 500 : 400
        color: card.status.state === "failed" ? Theme.loss : Theme.slate
        wrapMode: Text.Wrap
        text: card.status.words ?? ""
    }
    SettingRow {
        label: "Streamer mode"
        hint: "Hides the room code on screen. Copy room code still copies the real one."

        Toggle {
            objectName: "roomStreamer"
            checked: card.scene.settingValues["desktop.hideRoomCode"] === true
            onToggled: on => card.scene.setSettings({ "desktop.hideRoomCode": on })
        }
    }

    ConfirmDialog {
        id: leaveCard

        objectName: "roomLeaveCard"
        title: card.status.hosts ? "Close the room?" : "Leave the room?"
        text: card.status.hosts ? "The other drivers lose it, and a race under way ends." : "The race goes on without you."
        confirmLabel: card.status.hosts ? "Close room" : "Leave room"
        cancelLabel: "Stay"
        icon: "leave"
        onConfirmed: card.room.leave()
    }
}
