import QtQuick
import "../ui"

// A part with its state written under it
Column {
    id: kitState

    property string name
    default property alias part: slot.data

    spacing: 8

    Item {
        id: slot

        width: childrenRect.width
        height: childrenRect.height
    }
    UiText {
        role: "hint"
        text: kitState.name
    }
}
