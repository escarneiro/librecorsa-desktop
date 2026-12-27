pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// A row of choices in one pill (the web's Segmented): the chosen one raised and white, the cursor volt. Left and right
// choose the next usable option and stop at the ends.
FocusScope {
    id: group

    /// [{ id, label, disabled, icon }]; `icon` is for `iconPart`
    property var options: []
    property string value
    /// "md" 40 px or "sm" 36 px options
    property string size: "md"
    property bool disabled: false
    property bool inRow: false
    /// Shows the cursor on this option without the focus (the kit)
    property string forceCursorOn
    /// The options share the width it is given (the web's `fill`)
    property bool fill: false
    /// With `fill`: each option takes room by its label instead of an equal share
    property bool byContent: false
    /// Drawn before each label: an item with an `icon`
    property Component iconPart: null

    signal chosen(string id)

    function indexOf(id) {
        for (let i = 0; i < options.length; i++)
            if (options[i].id === id)
                return i;
        return -1;
    }
    function stepBy(sign) {
        if (disabled)
            return;
        let i = indexOf(value);
        for (;;) {
            i += sign;
            if (i < 0 || i >= options.length)
                return;
            if (!options[i].disabled)
                break;
        }
        // The cursor goes along with the choice
        UiSounds.cue("move", group);
        chosen(options[i].id);
    }

    /// Where the cursor is, for the menu navigation
    function navBox() {
        for (const child of pills.children)
            if (child.isChosen)
                return child.mapToItem(group, 0, 0, child.width, child.height);
        return Qt.rect(0, 0, width, height);
    }

    implicitWidth: pills.width + 8
    implicitHeight: pills.height + 8
    activeFocusOnTab: true
    Nav.chosen: true

    Keys.onLeftPressed: stepBy(-1)
    Keys.onRightPressed: stepBy(1)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.void_
        border.width: 1
        border.color: Theme.line
    }

    Row {
        id: pills

        x: 4
        y: 4

        Repeater {
            model: group.options

            Item {
                id: pill

                required property var modelData
                readonly property bool isChosen: modelData.id === group.value
                readonly property bool off: group.disabled || modelData.disabled === true

                readonly property real own: words.width + (group.byContent ? 24 : 28)

                width: {
                    const n = group.options.length;
                    if (!group.fill || n === 0)
                        return own;
                    if (!group.byContent)
                        return (group.width - 8) / n;
                    // What is left over is shared out evenly
                    let all = 0;
                    for (const child of pills.children)
                        all += child.own || 0;
                    return own + Math.max(0, (group.width - 8 - all) / n);
                }
                height: group.size === "md" ? 40 : 36
                opacity: off ? 0.4 : 1
                scale: press.pressed && !off ? 0.985 : 1

                PillFace {
                    id: face

                    chosen: pill.isChosen
                    cursor: group.forceCursorOn === pill.modelData.id || (group.activeFocus && pill.isChosen)
                    hovered: press.containsMouse && !pill.off
                    pressed: press.pressed && !pill.off
                }
                Row {
                    id: words

                    anchors.centerIn: parent
                    spacing: 6

                    Loader {
                        anchors.verticalCenter: parent.verticalCenter
                        active: group.iconPart !== null
                        visible: active
                        sourceComponent: group.iconPart
                        onLoaded: item.icon = pill.modelData.icon
                    }
                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "body"
                        size: group.size === "md" ? 14 : 13
                        weight: 600
                        lineHeightFactor: 1.25
                        color: face.ink
                        text: pill.modelData.label
                    }
                }
                MouseArea {
                    id: press

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: pill.off ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                    onClicked: {
                        group.forceActiveFocus();
                        if (pill.off || !pill.isChosen)
                            UiSounds.cue(pill.off ? "refuse" : "confirm", pill);
                        if (!pill.off && !pill.isChosen)
                            group.chosen(pill.modelData.id);
                    }
                }
            }
        }
    }
}
