import QtQuick
import QtQuick.Controls
import LibreCorsa.Native
import "ui"
import "kit"

// The design system as it is built: every part, size and state on one page, after the web's /kit, which it is checked
// against in pictures. `--kit` shows it; `--kit NAME` shows one group alone, at the top.
Rectangle {
    id: kit

    // Given to every page; the kit doesn't use them
    property var scene
    property var input
    property var sound
    property var force
    /// One group's name ("type-roles", "buttons", "setting-rows", "choices", "tabs-and-lists", "text-fields",
    /// "surfaces", "badges", "prompts", "a-settings-screen", "over-scene"), or "" for all but the last
    property string only

    function shows(name) {
        // The scene shows through the last, so it is never shown with the others
        return only === name || (only === "" && name !== "over-scene");
    }

    color: only === "over-scene" ? "transparent" : Theme.void_

    // Every part on the page is reached by the arrows, a pad and the pointer. The page starts with no focus, as the
    // web's does, so its pictures show only the cursors it forces.
    FocusNav {
        root: groups
        autoFocus: false
    }

    Flickable {
        id: page

        anchors.fill: parent
        contentHeight: groups.height + 40 + 96
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: groups

            readonly property real pageWidth: Math.min(1320, page.width)

            x: (page.width - pageWidth) / 2 + 24
            y: 40
            width: pageWidth - 48
            spacing: 64

            KitTypeRoles {
                width: parent.width
                visible: kit.shows("type-roles")
            }
            KitButtons {
                width: parent.width
                visible: kit.shows("buttons")
            }
            KitRows {
                width: parent.width
                visible: kit.shows("setting-rows")
            }
            KitChoices {
                width: parent.width
                visible: kit.shows("choices")
            }
            KitTabs {
                width: parent.width
                visible: kit.shows("tabs-and-lists")
            }
            KitFields {
                width: parent.width
                visible: kit.shows("text-fields")
            }
            KitSurfaces {
                width: parent.width
                visible: kit.shows("surfaces")
            }
            KitBadges {
                width: parent.width
                visible: kit.shows("badges")
            }
            KitPrompts {
                width: parent.width
                visible: kit.shows("prompts")
            }
            KitSettings {
                width: parent.width
                visible: kit.shows("a-settings-screen")
            }
            KitOverScene {
                width: parent.width
                visible: kit.shows("over-scene")
            }
        }
    }
}
