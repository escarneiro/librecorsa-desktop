import QtQuick
import "../ui"

// A place as "P1" (the web's PositionBadge): the player's volt, the winner's purple. "DNF" for one that is out
Badge {
    property int place: 0
    property bool me: false
    property bool out: false

    size: "sm"
    tone: out ? "bad" : me ? "player" : place === 1 ? "best" : "neutral"
    variant: me && !out ? "solid" : "soft"
    text: out ? "DNF" : place > 0 ? `P${place}` : "–"
}
