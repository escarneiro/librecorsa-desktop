import QtQuick

// One pill for every status, tag and count (the web's Badge): sizes lg 28, md 24, sm 20 and the 16 px HUD pill;
// variants solid, soft and outline; tones by name, or a colour of the data palette by `colour`. Volt is the player's.
Item {
    id: badge

    property string text
    /// neutral, player, info, good, best, warn or bad
    property string tone: "neutral"
    /// One of the data palette instead of a tone: crimson, amber, azure, lemon, green, cyan, purple, pink, chalk, slate
    property string colour
    /// solid, soft or outline
    property string variant: "soft"
    /// lg, md, sm or hud
    property string size: "md"
    /// A leading icon by concept
    property string icon
    /// Or something else in its place
    property Component leading: null
    /// A leading status dot: "" none, "still" or "live"
    property string dot

    readonly property var look: Theme.badgeLook(colour !== "" ? colour : tone, variant)
    readonly property var metrics: ({
        lg: { height: 28, gap: 6, padding: 12, text: 12, tracking: 0.08 },
        md: { height: 24, gap: 6, padding: 10, text: 11, tracking: 0.08 },
        sm: { height: 20, gap: 4, padding: 8, text: 11, tracking: 0.04 },
        hud: { height: 16, gap: 4, padding: 6, text: 9, tracking: 0.1 }
    })[size]

    implicitHeight: metrics.height
    // The padding inside a 1 px border, transparent but for the outline variant
    implicitWidth: content.width + 2 * metrics.padding + 2

    Rectangle {
        anchors.fill: parent
        radius: Theme.nubRadius
        color: badge.look.fill
        border.width: 1
        border.color: badge.variant === "outline" ? badge.look.edge : "transparent"
    }
    Row {
        id: content

        anchors.centerIn: parent
        spacing: badge.metrics.gap

        StatusDot {
            anchors.verticalCenter: parent.verticalCenter
            colour: badge.variant === "solid" ? badge.look.inkDot : badge.look.dot
            live: badge.dot === "live"
            visible: badge.dot !== ""
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: badge.icon
            size: badge.size === "hud" ? 12 : 14
            colour: badge.look.ink
            visible: badge.icon !== ""
        }
        Loader {
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: badge.leading
            visible: badge.leading !== null
        }
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "chipText"
            size: badge.metrics.text
            tracking: badge.metrics.tracking
            lineHeightFactor: 1
            color: badge.look.ink
            text: badge.text
        }
    }
}
