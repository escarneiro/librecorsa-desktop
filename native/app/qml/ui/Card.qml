import QtQuick

// Content inside a sheet (the web's Card): carbon at 82 %, a white 9 % hairline, no blur, no shadow. It names itself
// with `title`, and may have a line under it and an action on the right. Its children are rows, 4 px apart unless
// `spacing` says otherwise, at its inner width.
Item {
    id: card

    property string title
    property string description
    default property alias content: body.data
    /// Right of the title: a reset button, a status badge
    property alias action: actionSlot.data
    property real padding: 18
    property alias spacing: body.spacing

    /// A hidden action makes no header (the web leaves it out)
    readonly property bool hasHeader: title !== "" || Array.from(actionSlot.children).some(c => c.visible)

    implicitHeight: column.implicitHeight + 2 * padding

    Rectangle {
        anchors.fill: parent
        radius: Theme.cardRadius
        color: Theme.alpha(Theme.carbon, 0.82)
        border.width: 1
        border.color: Theme.white(0.09)
    }

    Column {
        id: column

        x: card.padding
        y: card.padding
        width: card.width - 2 * card.padding
        spacing: 12

        Item {
            width: parent.width
            height: Math.max(32, heading.implicitHeight, actionSlot.childrenRect.height)
            visible: card.hasHeader

            Column {
                id: heading

                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - actionSlot.childrenRect.width - 12
                spacing: 4

                UiText {
                    width: parent.width
                    role: "h3"
                    text: card.title
                    visible: card.title !== ""
                    elide: Text.ElideRight
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    text: card.description
                    visible: card.description !== ""
                    wrapMode: Text.Wrap
                }
            }
            Item {
                id: actionSlot

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: childrenRect.width
                height: childrenRect.height
            }
        }

        Column {
            id: body

            width: parent.width
            spacing: 4
        }
    }
}
