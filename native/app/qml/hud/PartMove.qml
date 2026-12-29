import QtQuick

// Where the player has put a group of the HUD (hud_editor_model.hpp): the last of a panel's `transform`, over the scale that
// its layout gives it. It moves the panel by a share of the window and sizes it about its own corner, or about the group's
// (`originX`, `originY`) where the panel isn't the one in that corner. A hidden one is drawn faint while it is edited.
Matrix4x4 {
    id: move

    /// HudEditorModel
    required property QtObject editor
    required property Item target
    /// "top-left", "bottom-center", "center"...
    required property string part
    /// In the pixels of the panel's parent
    property real originX: target.x + (part.endsWith("left") ? 0 : part.endsWith("right") ? target.width : target.width / 2)
    property real originY: target.y + (part.startsWith("top") ? 0 : part.startsWith("bottom") ? target.height : target.height / 2)

    readonly property var placed: editor?.parts[part]
    readonly property real size: placed?.scale ?? 1
    readonly property bool away: placed?.hidden ?? false

    property Binding fade: Binding {
        target: move.target
        property: "opacity"
        value: move.editor?.editing ? 0.28 : 0
        when: move.away
    }
    // Out of sight it takes no clicks either
    property Binding rest: Binding {
        target: move.target
        property: "enabled"
        value: false
        when: move.away
    }

    matrix: Qt.matrix4x4(size, 0, 0, (originX - target.x) * (1 - size) + (placed?.x ?? 0) / 100 * (target.parent?.width ?? 0),
                         0, size, 0, (originY - target.y) * (1 - size) + (placed?.y ?? 0) / 100 * (target.parent?.height ?? 0),
                         0, 0, 1, 0,
                         0, 0, 0, 1)

    // Whichever comes first, as the panel is made
    function join() {
        if (editor && target)
            editor.add(part, target);
    }
    Component.onCompleted: join()
    onEditorChanged: join()
    onPartChanged: join()
}
