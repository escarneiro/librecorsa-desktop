import QtQuick

// A part of the show that comes in: "in" (from a little below), "left" or "right" (from that side), "wipe" (opened from
// its left edge) or "title" (opened as it slides in)
Item {
    id: part

    property string enters: "in"
    property int after: 0
    property int lasts: enters === "wipe" ? 520 : enters === "title" ? 560 : enters === "in" ? 440 : 480
    property real shown: 0
    readonly property bool opens: enters === "wipe" || enters === "title"
    default property alias inside: content.data

    implicitWidth: content.childrenRect.width
    implicitHeight: content.childrenRect.height

    Entrance {
        of: part
        after: part.after
        lasts: part.lasts
    }
    // What opens is cut at its right; the rest may cast a shadow
    Item {
        width: part.opens ? part.width * part.shown : part.width
        height: part.height
        clip: part.opens && part.shown < 1
        opacity: part.enters === "title" ? 0.2 + 0.8 * part.shown : part.opens ? 1 : part.shown

        Item {
            id: content

            width: part.width
            height: part.height
        }
        transform: Translate {
            x: part.enters === "left" ? -84 * (1 - part.shown) : part.enters === "right" ? 84 * (1 - part.shown)
               : part.enters === "title" ? -24 * (1 - part.shown) : 0
            y: part.enters === "in" ? 16 * (1 - part.shown) : 0
        }
    }
}
