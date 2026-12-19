import QtQuick
import "../ui"

KitGroup {
    id: group

    title: "Text fields"
    caption: "44 px on a well, the label above it. The focus is the volt edge and halo; an error turns the edge crimson and says how to fix it."

    KitScene {
        width: parent.width

        Sheet {
            width: parent.width

            Grid {
                id: fields

                readonly property real cell: (width - columnSpacing) / 2

                width: parent.width
                columns: 2
                columnSpacing: 20
                rowSpacing: 24

                TextField {
                    width: fields.cell
                    label: "Driver name"
                    text: "Alp"
                    hint: "Shown on the timing tower and online boards"
                    maximumLength: 24
                }
                TextField {
                    id: code

                    width: fields.cell
                    label: "Lobby code"
                    text: "KQZ4"
                    onTextChanged: if (text !== text.toUpperCase()) text = text.toUpperCase()
                    error: text.length !== 6 ? "A lobby code is six characters, like KQZ4TR. Check the invite and try again." : ""
                }
                TextField {
                    width: fields.cell
                    label: "Search circuits"
                    placeholder: "Name, country or layout"
                    icon: "search"
                    forceCursor: true
                }
                TextField {
                    width: fields.cell
                    label: "Server address"
                    text: "eu-west.librecorsa.net"
                    disabled: true
                    hint: "Set by the host"
                }
            }
        }
    }

    Grid {
        width: parent.width
        columns: 2
        columnSpacing: 20
        rowSpacing: 20

        TextField {
            width: (parent.width - 20) / 2
            label: "Driver name"
            text: "Alp"
        }
        TextField {
            width: (parent.width - 20) / 2
            label: "What happened"
            rows: 3
            hint: "Multiline: a text area on the same well"
        }
    }
}
