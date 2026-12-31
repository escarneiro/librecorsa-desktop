pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native
import "../ui"

// A season's calendar out of the series' circuits, in the order they are picked
ModalSheet {
    id: dialog

    required property QtObject careers
    readonly property var season: careers.career.season || ({})
    readonly property var calendar: season.calendar || []
    readonly property int needed: season.needed || 0
    property var picked: []
    readonly property bool exact: picked.length === needed
    readonly property string circuits: needed === 1 ? "1 circuit" : `${needed} circuits`

    function toggle(id) {
        if (picked.includes(id))
            picked = picked.filter(x => x !== id);
        else if (picked.length < needed)
            picked = [...picked, id];
    }

    wide: true
    title: "Season calendar"
    onAboutToShow: picked = season.circuits || []
    subtitle: [
        UiText {
            height: 20
            verticalAlignment: Text.AlignVCenter
            text: `Choose ${dialog.circuits} from the series calendar.`
        },
        Badge {
            size: "sm"
            tone: dialog.exact ? "good" : "warn"
            text: `${dialog.picked.length} of ${dialog.needed} selected`
        },
        UiText {
            height: 20
            verticalAlignment: Text.AlignVCenter
            visible: dialog.exact
            role: "hint"
            text: "Calendar full: deselect a circuit to swap in another."
        }
    ]

    Grid {
        id: grid

        width: parent.width
        columns: 3
        spacing: 10

        Repeater {
            model: dialog.calendar.length

            RowButton {
                id: tile

                required property int index
                readonly property var circuit: dialog.calendar[index] || ({})
                readonly property int round: dialog.picked.indexOf(circuit.id)
                readonly property bool full: round < 0 && dialog.picked.length >= dialog.needed

                objectName: `careerPick${index}`
                width: (grid.width - 20) / 3
                height: 106
                radius: Theme.tileRadius
                ground: "transparent"
                lit: round >= 0
                opacity: full ? 0.45 : 1
                onClicked: dialog.toggle(circuit.id)

                UiText {
                    x: 13
                    y: 11
                    width: parent.width - 26 - (order.visible ? order.width + 8 : 0)
                    role: "rowLabel"
                    size: 14
                    elide: Text.ElideRight
                    text: tile.circuit.name || ""
                }
                UiText {
                    x: 13
                    y: 32
                    role: "hint"
                    text: tile.circuit.layout || tile.circuit.country || ""
                }
                Badge {
                    id: order

                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    y: 11
                    visible: tile.round >= 0
                    size: "sm"
                    variant: "solid"
                    tone: "good"
                    text: `R${tile.round + 1}`
                }
                UiText {
                    x: 13
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 11
                    role: "mono"
                    size: 12
                    color: Theme.slate
                    text: tile.circuit.length || ""
                }
                Sketch {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 12
                    width: 64
                    height: 36
                    thickness: 1.6
                    colour: tile.round >= 0 ? Theme.chalk : Theme.slate
                    outline: tile.circuit.outline || null
                }
            }
        }
    }

    footer: Item {
        width: parent ? parent.width : 0
        height: 44

        Button {
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            size: "sm"
            icon: "reset"
            text: "Default order"
            onClicked: dialog.picked = dialog.calendar.slice(0, dialog.needed).map(c => c.id)
        }
        Button {
            objectName: "careerPickApply"
            anchors.right: parent.right
            variant: "primary"
            text: "Apply calendar"
            reason: dialog.exact ? "" : `Select ${dialog.circuits} to continue.`
            Nav.entry: true
            onClicked: {
                dialog.close();
                dialog.careers.changeSeason({ circuits: dialog.picked });
            }
        }
    }
}
