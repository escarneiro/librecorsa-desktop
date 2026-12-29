import QtQuick
import LibreCorsa.Native
import "../ui"
import "../hud/layouts.js" as Layouts

// Every HUD layout as a grid of pictures (the web's HudLayoutPicker.tsx), as wide as the card lets them be: the game's own,
// then those after other open-source projects' HUDs, each with its author and a link to its source under it
Column {
    id: picker

    /// The one chosen
    property string value
    readonly property int columns: width >= 620 ? 4 : width >= 480 ? 3 : 2

    signal chosen(string id)

    spacing: 16

    component Credit: Item {
        id: said

        property string text
        property string link

        width: line.width
        height: 16

        Row {
            id: line

            spacing: 4
            UiText {
                role: "hint"
                size: 11
                lineHeightFactor: 1.45
                font.underline: true
                color: over.containsMouse ? Theme.chalk : Theme.slate
                text: said.text
            }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "externalLink"; size: 12; colour: over.containsMouse ? Theme.chalk : Theme.slate }
        }
        MouseArea {
            id: over

            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Qt.openUrlExternally(said.link)
        }
    }

    component Grid: Flow {
        id: grid

        property var layouts: []

        width: picker.width
        spacing: 8

        Repeater {
            model: grid.layouts

            Column {
                id: cell

                required property var modelData

                width: Math.floor((picker.width - (picker.columns - 1) * grid.spacing) / picker.columns)
                spacing: 4

                MediaTile {
                    objectName: "hudLayout-" + cell.modelData.id
                    width: parent.width
                    title: cell.modelData.label
                    source: "qrc:/hud/" + cell.modelData.id + ".png"
                    chosen: cell.modelData.id === picker.value
                    Nav.entry: chosen
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: cell.modelData.label
                    Accessible.description: cell.modelData.detail + (cell.modelData.author ? ". By " + cell.modelData.author : "")
                    Accessible.checked: chosen
                    onSelected: picker.chosen(cell.modelData.id)
                }
                // For the pointer only: the pad and the arrows go from tile to tile
                Row {
                    visible: cell.modelData.author !== undefined
                    x: 13
                    spacing: 6

                    Credit {
                        objectName: "hudCredit-" + cell.modelData.id
                        text: "by " + (cell.modelData.author ?? "") + " · " + (cell.modelData.licence ?? "")
                        link: cell.modelData.link ?? ""
                    }
                    // The author's own site
                    Credit {
                        objectName: "hudCreditSite-" + cell.modelData.id
                        visible: link !== ""
                        text: cell.modelData.site ?? ""
                        link: cell.modelData.siteLink ?? ""
                    }
                }
            }
        }
    }

    Grid { layouts: Layouts.layouts.filter(l => !l.author) }
    Column {
        width: parent.width
        spacing: 4
        UiText { role: "rowLabel"; text: "Third-party" }
        UiText { width: parent.width; role: "hint"; wrapMode: Text.Wrap; text: "Recreated from other open-source HUD projects, credited to their authors." }
    }
    Grid { layouts: Layouts.layouts.filter(l => l.author) }
}
