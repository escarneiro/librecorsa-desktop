import QtQuick
import LibreCorsa.Native

// A choice tile (the web's OptionTile): a title and a line or two under it. Chosen is a white edge with a check, the
// cursor a volt edge and halo; Enter or Space chooses it.
Item {
    id: tile

    property bool checked: false
    property string title
    property string description
    property bool disabled: false
    /// Before the title
    property string icon
    /// The line under it in the figures' type
    property bool mono: false
    /// A small pill beside the title
    property string badge
    property bool forceCursor: false

    signal selected

    readonly property bool cursor: activeFocus || forceCursor
    /// Draws its own cursor ring, so a setting row around it doesn't
    readonly property bool ownRing: true
    /// The 1.5 px edge, as the browser draws it
    readonly property real edge: Theme.borderWidth(1.5, Screen.devicePixelRatio)

    function choose() {
        if (disabled || !checked)
            UiSounds.cue(disabled ? "refuse" : "confirm", tile);
        if (!disabled && !checked)
            selected();
    }

    implicitHeight: Math.max(56, column.height + 24 + 2 * edge)
    activeFocusOnTab: true
    Nav.chosen: tile.checked
    opacity: disabled ? 0.4 : 1

    Keys.onReturnPressed: choose()
    Keys.onEnterPressed: choose()
    Keys.onSpacePressed: choose()

    Ring {
        partRadius: Theme.tileRadius
        thickness: Theme.haloWidth
        colour: Theme.halo
        visible: tile.cursor
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.tileRadius
        color: press.pressed && !tile.disabled ? Theme.white(0.02) : tile.checked ? Theme.white(0.05) : press.containsMouse && !tile.disabled ? Theme.white(0.03) : "transparent"
        border.width: tile.cursor ? tile.edge + 1 : tile.edge
        border.color: tile.cursor ? Theme.volt : tile.checked ? Theme.alpha(Theme.chalk, 0.6) : press.containsMouse && !tile.disabled ? Theme.keyline : Theme.line
    }

    Column {
        id: column

        x: 12 + tile.edge
        y: 12 + tile.edge
        width: parent.width - 24 - 2 * tile.edge
        spacing: 4

        Item {
            width: parent.width
            height: title.height

            Icon {
                id: sign

                anchors.verticalCenter: title.verticalCenter
                name: tile.icon
                size: 16
                colour: Theme.slate
                visible: tile.icon !== ""
            }
            UiText {
                id: title

                x: sign.visible ? sign.width + 8 : 0
                width: Math.min(implicitWidth, parent.width - x - (check.visible ? check.width + 8 : 0) - (pill.visible ? pill.width + 8 : 0))
                role: "body"
                size: 15
                weight: 600
                lineHeightFactor: 1.25
                color: tile.checked ? Theme.chalk : Theme.fog
                text: tile.title
                wrapMode: Text.Wrap
            }
            Badge {
                id: pill

                x: title.x + title.width + 8
                anchors.verticalCenter: title.verticalCenter
                size: "sm"
                tone: "good"
                dot: "still"
                text: tile.badge
                visible: tile.badge !== ""
            }
            Icon {
                id: check

                anchors.right: parent.right
                y: 1
                name: "success"
                size: 16
                colour: Theme.chalk
                visible: tile.checked
            }
        }
        UiText {
            width: parent.width
            role: "body"
            size: 12
            lineHeightFactor: 1.4
            color: tile.checked ? Theme.fog : Theme.slate
            text: tile.description
            font.family: tile.mono ? Theme.mono : Theme.sans
            visible: text !== ""
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
    }

    MouseArea {
        id: press

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: tile.disabled ? Qt.ForbiddenCursor : Qt.PointingHandCursor
        onClicked: {
            tile.forceActiveFocus();
            tile.choose();
        }
    }
}
