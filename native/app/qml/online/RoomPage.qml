import QtQuick
import LibreCorsa.Native
import "../ui"
import "../career" as Career

// Racing with others (the web's MultiplayerPanel): the room on the left with who is in it, the race that its host has
// set up beside it
Item {
    id: page

    required property QtObject scene
    readonly property QtObject room: scene.room
    readonly property var values: scene.settingValues
    readonly property bool lobby: room.status.inLobby === true
    readonly property bool two: lobby && width >= 680
    property bool picksCircuit: false

    signal circuitAsked
    signal profileAsked

    implicitHeight: Math.max(left.height, two ? right.height : left.height + 12 + (right.visible ? right.height : 0))

    Column {
        id: left

        width: page.two ? (page.width - 12) / 2 : page.width
        spacing: 12

        UiText {
            visible: !page.room.possible
            width: parent.width
            role: "body"
            wrapMode: Text.Wrap
            text: "This copy of the program was built without racing online."
        }
        RoomCard {
            enabled: page.room.possible
            width: parent.width
            scene: page.scene
        }
        Well {
            width: parent.width
            height: 48

            Rectangle {
                id: dot

                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                radius: 6
                color: page.values["profile.color"]
            }
            UiText {
                id: ownCode

                x: 36
                anchors.verticalCenter: parent.verticalCenter
                role: "mono"
                size: 12
                weight: 700
                color: Theme.slate
                text: page.values["profile.code"]
            }
            UiText {
                objectName: "roomOwnName"
                x: ownCode.x + ownCode.width + 10
                width: edit.x - x - 8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                size: 15
                weight: 600
                text: page.values["profile.name"]
            }
            Button {
                id: edit

                objectName: "roomProfile"
                anchors.right: parent.right
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "ghost"
                icon: "edit"
                text: "Edit"
                onClicked: page.profileAsked()
            }
        }
        DriversCard {
            visible: page.lobby
            width: parent.width
            scene: page.scene
        }
        RaceControlCard {
            objectName: "raceControlCard"
            visible: page.room.control.can === true
            width: parent.width
            room: page.room
        }
        Disclosure {
            objectName: "roomMore"
            x: 8
            width: parent.width - 16
            enabled: page.room.possible
            moreLabel: "More ways to connect"
            lessLabel: "Hide"

            MoreWays {
                width: parent.width
                scene: page.scene
            }
        }
        Row {
            visible: (page.values["desktop.relay"] ?? "") !== ""
            x: 8
            spacing: 6

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "relay"
                size: 14
                colour: Theme.slate
            }
            UiText {
                role: "hint"
                text: "Using your own relay server"
            }
        }
    }
    LobbySettings {
        id: right

        objectName: "lobbySettings"
        visible: page.lobby
        x: page.two ? left.width + 12 : 0
        y: page.two ? 0 : left.height + 12
        width: left.width
        scene: page.scene
        picksCircuit: page.picksCircuit
        onCircuitAsked: page.circuitAsked()
    }

    // Before the first room under a made-up name
    Career.ModalSheet {
        id: nameCard

        objectName: "roomNameCard"
        title: "Choose your driver name"
        onDismissed: page.room.dropName()

        UiText {
            width: parent.width
            role: "hint"
            wrapMode: Text.Wrap
            text: "The other drivers see this name in the room, on track and in the results."
        }
        TextField {
            id: name

            objectName: "roomName"
            Nav.zone: "modalMain"
            width: parent.width
            label: "Driver name"
            hint: "Up to 16 characters. You can change it anytime in Settings."
            maximumLength: 16
            onAccepted: nameCard.give(text)
        }
        footer: Row {
            anchors.right: parent.right
            spacing: 8

            Button {
                objectName: "roomNameKeep"
                text: "Keep this name"
                onClicked: nameCard.give("")
            }
            Button {
                objectName: "roomNameGive"
                variant: "primary"
                text: "Continue"
                onClicked: nameCard.give(name.text)
            }
        }

        function give(text) {
            close();
            page.room.giveName(text);
        }
        function ask() {
            name.text = page.values["profile.name"];
            open();
        }
    }
    function tell() {
        if (!page.room)
            return;
        if (page.visible && page.room.asksName && !nameCard.opened)
            nameCard.ask();
        else if (!page.room.asksName && nameCard.visible)
            nameCard.close();
    }
    Connections {
        target: page.room
        function onAsksNameChanged() {
            page.tell();
        }
    }
    onVisibleChanged: tell()
    Component.onCompleted: tell()
}
