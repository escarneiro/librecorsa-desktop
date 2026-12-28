import QtQuick
import LibreCorsa.Native
import "../ui"
import "../hud/layouts.js" as Layouts

// Every HUD layout as a grid of pictures (the web's HudLayoutPicker.tsx), as wide as the card lets them be
Flow {
    id: picker

    /// The one chosen
    property string value
    readonly property int columns: width >= 620 ? 4 : width >= 480 ? 3 : 2

    signal chosen(string id)

    spacing: 8

    Repeater {
        model: Layouts.layouts

        MediaTile {
            required property var modelData

            objectName: "hudLayout-" + modelData.id
            width: Math.floor((picker.width - (picker.columns - 1) * picker.spacing) / picker.columns)
            title: modelData.label
            source: "qrc:/hud/" + modelData.id + ".png"
            chosen: modelData.id === picker.value
            Nav.entry: chosen
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.label
            Accessible.description: modelData.detail
            Accessible.checked: chosen
            onSelected: picker.chosen(modelData.id)
        }
    }
}
