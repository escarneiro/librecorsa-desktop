import QtQuick
import "../ui"

// A card of the show: dark glass, printed over, with a volt edge at its top and right (the web's cards of
// `PreRaceShow.tsx`)
Item {
    id: sheet

    property color edge: Theme.volt
    default property alias inside: content.data

    implicitHeight: content.childrenRect.height + 3

    BoxShadow {
        anchors.fill: parent
        offsetY: Theme.sheetShadow.y
        blur: Theme.sheetShadow.blur
        colour: Theme.sheetShadow.colour
    }
    Rectangle {
        anchors.fill: parent
        topRightRadius: Theme.cardRadius
        color: Theme.alpha(Theme.void_, 0.92)
    }
    Print {
        y: 3
        width: parent.width - 3
        height: parent.height - 3
    }
    CardEdge {
        anchors.fill: parent
        colour: sheet.edge
    }
    Item {
        id: content

        y: 3
        width: parent.width - 3
        height: parent.height - 3
    }
}
