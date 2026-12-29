import QtQuick

// A group of the HUD in its corner or at the middle of its edge, scaled as the layout is and moved as the player has it
Item {
    id: corner

    /// The HudLayout
    required property Item sheet
    /// "top-left", "bottom-center"...
    required property string part
    property real edge: sheet.edge

    x: part.endsWith("left") ? edge : part.endsWith("right") ? sheet.width - edge - width : (sheet.width - width) / 2
    y: part.startsWith("bottom") ? sheet.height - sheet.edge - height : part === "top-center" ? Math.max(sheet.edge, sheet.mirrorEnd) : sheet.edge
    transform: [
        Scale {
            origin.x: corner.part.endsWith("left") ? 0 : corner.part.endsWith("right") ? corner.width : corner.width / 2
            origin.y: corner.part.startsWith("bottom") ? corner.height : 0
            xScale: corner.sheet.fit
            yScale: corner.sheet.fit
        },
        PartMove { editor: corner.sheet.editor; target: corner; part: corner.part }
    ]
}
