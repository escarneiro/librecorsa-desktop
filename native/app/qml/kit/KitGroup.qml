import QtQuick
import "../ui"

// One group of the kit: its heading, a caption and what it shows, 20 px below
Column {
    id: group

    property string title
    property string caption
    default property alias content: body.data

    spacing: 20

    TextMetrics {
        id: ch

        font.family: Theme.sans
        font.pixelSize: 16
        text: "0"
    }

    Column {
        // 72ch of the page's 16 px text
        width: Math.min(group.width, 72 * ch.advanceWidth)
        spacing: 8

        UiText {
            width: parent.width
            role: "h2"
            text: group.title
            wrapMode: Text.Wrap
        }
        UiText {
            width: parent.width
            role: "hint"
            size: 13
            text: group.caption
            wrapMode: Text.Wrap
        }
    }

    Column {
        id: body

        width: group.width
        spacing: 20
    }
}
