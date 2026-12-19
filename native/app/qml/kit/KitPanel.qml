import QtQuick
import "../ui"

// The web kit's Panel (SymbolsSection): a card in carbon at 80 % with a white 7 % hairline, an h3 title and a hint
// under it, then its rows 12 apart
Item {
    id: panel

    property string title
    property string caption
    default property alias content: body.data

    implicitHeight: column.height + 36

    Rectangle {
        anchors.fill: parent
        radius: Theme.cardRadius
        color: Theme.alpha(Theme.carbon, 0.8)
        border.width: 1
        border.color: Theme.white(0.07)
    }
    Column {
        id: column

        x: 18
        y: 18
        width: parent.width - 36
        spacing: 12

        Column {
            width: parent.width
            spacing: 4
            visible: panel.title !== ""

            UiText {
                width: parent.width
                role: "h3"
                text: panel.title
            }
            UiText {
                width: parent.width
                role: "hint"
                text: panel.caption
                visible: text !== ""
                wrapMode: Text.Wrap
            }
        }
        Column {
            id: body

            width: parent.width
            spacing: 12
        }
    }
}
