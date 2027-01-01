pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// Who is in the room, what keeps this player from racing in it, and the host's start or a guest's ready (the web's
// drivers card of its MultiplayerPanel)
Card {
    id: card

    required property QtObject scene
    readonly property QtObject room: scene.room
    readonly property var status: room.status
    readonly property var warnings: room.warnings
    readonly property bool hosts: status.hosts === true
    readonly property bool runs: status.racing === true || status.qualifying === true
    readonly property var mine: room.players.find(p => p.me) ?? ({})
    /// Pressed, and not yet echoed by the host
    property var pendingReady: null
    readonly property bool ready: pendingReady ?? mine.ready === true
    property bool picksCar: false
    property var leaving: ({})

    title: "Drivers"
    description: {
        const host = room.players.find(p => p.host);
        return host ? "Host: " + host.name : "";
    }
    spacing: 12
    action: Row {
        spacing: 8

        Badge {
            visible: card.status.qualifying === true
            tone: "info"
            text: "Qualifying"
        }
        Badge {
            variant: "outline"
            text: String(card.room.players.length)
        }
    }

    onMineChanged: if (pendingReady === (mine.ready === true))
        pendingReady = null
    Timer {
        running: card.pendingReady !== null
        interval: 3000
        onTriggered: card.pendingReady = null
    }

    component Warning: Well {
        id: warning

        property string text
        default property alias content: extra.data

        width: parent.width
        height: visible ? words.height + extra.height + (extra.height > 0 ? 10 : 0) + 20 : 0

        Row {
            x: 14
            y: 10
            spacing: 8

            Icon {
                y: 1
                name: "warning"
                size: 16
                colour: Theme.caution
            }
            UiText {
                id: words

                width: warning.width - 52
                size: 14
                weight: 500
                color: Theme.caution
                wrapMode: Text.Wrap
                text: warning.text
            }
        }
        Flow {
            id: extra

            x: 14
            y: 20 + words.height
            width: parent.width - 28
            spacing: 6
        }
    }

    Column {
        width: parent.width

        Repeater {
            model: card.room.players.length

            Item {
                id: line

                required property int index
                readonly property var is: card.room.players[index] ?? ({})

                objectName: "roomPlayer"
                width: parent.width
                height: Math.max(52, words.height + 20, marks.height + 20)

                Rectangle {
                    width: 4
                    height: 32
                    radius: 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: line.is.colour ?? "transparent"
                }
                Column {
                    id: words

                    x: 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - marks.width - 28
                    spacing: 3

                    Row {
                        spacing: 8

                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "mono"
                            size: 12
                            weight: 700
                            color: Theme.slate
                            text: line.is.code ?? ""
                        }
                        UiText {
                            width: Math.min(implicitWidth, words.width - x - (you.visible ? you.width + 8 : 0))
                            elide: Text.ElideRight
                            size: 15
                            weight: 600
                            color: Theme.chalk
                            text: line.is.name ?? ""
                        }
                        Badge {
                            id: you

                            anchors.verticalCenter: parent.verticalCenter
                            visible: line.is.me === true
                            size: "sm"
                            tone: "player"
                            text: "You"
                        }
                        Badge {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: line.is.computer === true
                            variant: "outline"
                            size: "sm"
                            text: "AI"
                        }
                    }
                    UiText {
                        width: parent.width
                        elide: Text.ElideRight
                        role: "hint"
                        text: [line.is.number ? "#" + line.is.number : "", line.is.team, line.is.car].filter(Boolean).join(" · ")
                    }
                }
                Row {
                    id: marks

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: line.is.lap !== undefined && line.is.lap !== ""
                        size: "sm"
                        tone: line.is.lap === "No time" ? "neutral" : "info"
                        variant: line.is.lap === "No time" ? "outline" : "soft"
                        text: line.is.lap ?? ""
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: line.is.host === true
                        size: "sm"
                        icon: "host"
                        text: "Host"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: line.is.director === true && !line.is.host
                        size: "sm"
                        tone: "info"
                        text: "Race director"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: line.is.wrongCar === true
                        size: "sm"
                        tone: "warn"
                        icon: "warning"
                        text: "Wrong class"
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: line.is.relayed === true
                        size: "sm"
                        tone: "info"
                        icon: "relay"
                        text: "Relayed"
                    }
                    Badge {
                        readonly property int trip: line.is.trip ?? -1

                        objectName: "roomPing"
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !line.is.me && (line.is.steps ?? -1) >= 0
                        size: "sm"
                        icon: trip < 0 ? "" : "latency"
                        variant: trip < 0 ? "outline" : "soft"
                        tone: trip < 0 ? "neutral" : trip < 80 ? "good" : trip < 160 ? "warn" : "bad"
                        text: trip < 0 ? "Measuring" : line.is.loss < 0 ? `${trip} ms` : `${trip} ms · ${line.is.loss}% loss`
                    }
                    Button {
                        objectName: "roomChangeCar"
                        visible: line.is.me === true && !line.is.watches && !card.status.locked && card.room.cars.length > 1
                        size: "sm"
                        variant: "ghost"
                        text: "Change car"
                        onClicked: card.picksCar = !card.picksCar
                    }
                    Button {
                        objectName: "roomCalls" + line.index
                        visible: line.is.inRace === true
                        size: "sm"
                        text: "Calls"
                        onClicked: directorCard.ask(line.is.peer)
                    }
                    Button {
                        objectName: "roomEntry" + line.index
                        visible: card.hosts && !line.is.computer && !card.status.racing
                        size: "sm"
                        variant: "ghost"
                        text: "Number"
                        onClicked: entryCard.ask(line.is)
                    }
                    Button {
                        objectName: "roomDirector" + line.index
                        visible: card.hosts && !line.is.me && !line.is.computer && !card.status.racing
                        size: "sm"
                        variant: "ghost"
                        text: line.is.director ? "Not director" : "Make director"
                        onClicked: card.room.setDirector(line.is.peer, !line.is.director)
                    }
                    Button {
                        objectName: "roomKick" + line.index
                        visible: card.hosts && !line.is.me && !line.is.computer
                        size: "sm"
                        variant: "ghost"
                        text: "Kick"
                        onClicked: {
                            card.leaving = line.is;
                            kickCard.open();
                        }
                    }
                    Badge {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !card.status.qualifying && !line.is.watches && !line.is.computer
                        size: "sm"
                        tone: line.is.ready ? "good" : "neutral"
                        variant: line.is.ready ? "soft" : "outline"
                        icon: line.is.ready ? "success" : ""
                        text: line.is.ready ? "Ready" : "Not ready"
                    }
                }
                Rectangle {
                    visible: line.index < card.room.players.length - 1
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.white(0.05)
                }
            }
        }
    }
    Row {
        visible: card.picksCar && !card.status.locked
        spacing: 12

        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "hint"
            text: "Cars allowed in this room:"
        }
        Select {
            objectName: "roomCars"
            width: 260
            placeholder: "Pick a car"
            value: card.scene.carId
            options: card.room.cars
            onChosen: id => {
                card.picksCar = false;
                card.room.switchCar(id);
            }
        }
    }

    Warning {
        objectName: "roomCircuitWarning"
        visible: text !== ""
        text: card.warnings.circuit ?? ""

        Button {
            objectName: "roomSwitchCircuit"
            visible: card.warnings.canSwitch === true
            size: "sm"
            text: "Switch circuit"
            loading: card.scene.loading
            onClicked: card.room.switchCircuit()
        }
    }
    Warning {
        objectName: "roomCarWarning"
        visible: text !== ""
        text: card.warnings.car ?? ""

        Repeater {
            model: card.warnings.car ? card.room.cars : []

            Button {
                required property var modelData

                size: "sm"
                text: modelData.label
                onClicked: card.room.switchCar(modelData.id)
            }
        }
    }

    SettingRow {
        label: card.hosts ? "Run the race from outside, don't drive" : "Watch, don't drive"
        hint: card.hosts ? "You watch and direct the races from outside, off the grid. This program still runs the room, so keep it open."
                         : "Follow any car with the cameras. You're left off the grid from the next race."

        Toggle {
            objectName: "roomWatch"
            checked: card.status.watches === true
            onToggled: on => card.room.setWatching(on)
        }
    }

    // The host pressed Start: everybody sees the seconds left, and the host can call it off
    Well {
        objectName: "roomCountdown"
        visible: (card.status.starting ?? 0) > 0 && !card.status.racing
        width: parent.width
        height: 60

        Column {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            UiText {
                size: 15
                weight: 600
                text: (card.room.choices.qualifying !== "0" && !card.status.qualifying ? "Qualifying starting in " : "Race starting in ") + card.status.starting
            }
            UiText {
                role: "hint"
                text: card.hosts ? "Everyone in the room sees this countdown." : "Get ready: the host is taking everyone to the track."
            }
        }
        Button {
            objectName: "roomCallOff"
            visible: card.hosts
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            text: "Cancel"
            onClicked: card.room.callOff()
        }
    }

    Button {
        objectName: "roomStart"
        visible: card.hosts
        width: parent.width
        variant: "primary"
        size: "lg"
        icon: card.status.racing ? "" : "drive"
        enabled: !card.status.racing && !(card.status.starting > 0)
        reason: card.status.racing ? "" : card.status.blocked ?? ""
        text: card.status.racing ? "Race in progress"
            : card.status.qualifying ? "Start race now"
            : card.room.choices.qualifying !== "0" ? `Start ${card.room.choices.qualifying} min qualifying` : "Start race"
        onClicked: card.room.start()
    }
    Button {
        objectName: "roomEnd"
        visible: card.hosts && card.runs && !(card.status.starting > 0)
        width: parent.width
        variant: "danger"
        text: card.status.qualifying ? "End qualifying" : "End race for everyone"
        onClicked: endCard.open()
    }
    Button {
        objectName: "roomReady"
        visible: !card.hosts && card.status.watches !== true
        width: parent.width
        variant: card.ready ? "secondary" : "primary"
        size: "lg"
        icon: card.ready ? "success" : ""
        enabled: card.ready || !card.status.missing
        reason: card.status.blocked ?? ""
        text: card.ready ? "Ready" : "Ready up"
        onClicked: {
            const next = !card.ready;
            card.pendingReady = next;
            card.room.setReady(next);
        }
    }
    UiText {
        visible: text !== ""
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        role: "hint"
        text: card.status.blocked ? card.status.blocked
            : card.hosts ? ""
            : card.status.racing ? "Race in progress."
            : card.status.qualifying ? "Qualifying in progress." : "Waiting for host to start."
    }

    ConfirmDialog {
        id: endCard

        objectName: "roomEndCard"
        title: card.status.qualifying ? "End qualifying?" : "End race for all?"
        text: "Returns all drivers to the lobby."
        confirmLabel: card.status.qualifying ? "End qualifying" : "End race"
        cancelLabel: card.status.qualifying ? "Keep qualifying" : "Keep racing"
        icon: "warning"
        onConfirmed: card.room.end()
    }
    EntryCard {
        id: entryCard

        room: card.room
    }
    DirectorCard {
        id: directorCard

        room: card.room
    }
    ConfirmDialog {
        id: kickCard

        objectName: "roomKickCard"
        title: `Remove ${card.leaving.name ?? ""}?`
        text: "They'll be removed immediately and won't be able to rejoin this room."
        confirmLabel: "Remove"
        cancelLabel: "Keep"
        icon: "warning"
        onConfirmed: card.room.remove(card.leaving.peer)
    }
}
