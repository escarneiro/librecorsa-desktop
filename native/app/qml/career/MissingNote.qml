import QtQuick
import "../ui"

// Why a round can't be driven here
Rectangle {
    id: note

    /// {title, text}; empty for nothing to say
    property var missing: ({})

    visible: !!missing && !!missing.title
    height: visible ? words.height + 24 : 0
    radius: Theme.rowRadius
    color: Theme.alpha(Theme.caution, 0.08)
    border.width: 1
    border.color: Theme.alpha(Theme.caution, 0.4)

    Icon {
        x: 14
        y: 13
        name: "warning"
        size: 18
        colour: Theme.caution
    }
    Column {
        id: words

        x: 44
        y: 12
        width: parent.width - x - 14
        spacing: 2

        UiText {
            width: parent.width
            role: "rowLabel"
            size: 14
            wrapMode: Text.Wrap
            text: note.missing ? note.missing.title || "" : ""
        }
        UiText {
            width: parent.width
            role: "hint"
            size: 13
            color: Theme.fog
            wrapMode: Text.Wrap
            text: note.missing ? note.missing.text || "" : ""
        }
    }
}
