import QtQuick
import LibreCorsa.Native

// The frosted sheet over the scene (the web's .lc-glass), one per screen region: the scene blurred behind it, a dark
// tint, a hairline edge, a lit top edge and a deep shadow. Its children go inside the padding, at the width it is
// given; it is as tall as they are.
Item {
    id: sheet

    default property alias content: body.data
    property real padding: 20

    implicitHeight: body.childrenRect.height + 2 * padding

    BoxShadow {
        anchors.fill: parent
        radius: Theme.sheetRadius
        offsetY: Theme.sheetShadow.y
        blur: Theme.sheetShadow.blur
        colour: Theme.sheetShadow.colour
    }
    GlassArea {
        anchors.fill: parent
        radius: Theme.sheetRadius
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.sheetRadius
        color: Qt.rgba(12 / 255, 14 / 255, 20 / 255, 0.76)
        border.width: 1
        border.color: Theme.white(0.09)
    }
    // inset 0 1px 0 white 7 %, inside the edge
    BoxShadow {
        anchors.fill: parent
        anchors.margins: 1
        radius: Theme.sheetRadius - 1
        offsetY: 1
        colour: Theme.white(0.07)
        inset: true
    }

    Item {
        id: body

        anchors.fill: parent
        anchors.margins: sheet.padding
    }
}
