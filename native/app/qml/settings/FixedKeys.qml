pragma ComponentBehavior: Bound

import QtQuick
import "../ui"
import "rows.js" as Defs

// The keys that stay as they are, so they can be found (the web's FixedKeysCard)
Column {
    id: card

    readonly property var texts: Defs.texts.fixedKeys

    width: parent ? parent.width : implicitWidth
    spacing: 4

    Repeater {
        model: [
            { label: card.texts.pause, keys: ["Esc"] },
            { label: card.texts.moveView, keys: ["Alt", card.texts.arrows] },
            { label: "Field of view", keys: ["[", "]"] },
            { label: card.texts.switchTabs, keys: ["Q", "E"] },
            { label: "Full screen", keys: ["F11"] }
        ]

        Item {
            id: row

            required property var modelData

            width: card.width
            height: 44

            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "body"
                text: row.modelData.label
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Repeater {
                    model: row.modelData.keys

                    KeyCap {
                        required property string modelData

                        text: modelData
                    }
                }
            }
        }
    }
}
