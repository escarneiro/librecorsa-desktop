pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// A row of choices in one pill (the web's Segmented): the chosen one raised and white, the cursor volt. Left and right
// choose the next usable option and stop at the ends.
FocusScope {
    id: group

    /// [{ id, label, disabled }]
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

                width: group.fill && group.options.length > 0 ? (group.width - 8) / group.options.length : label.width + 28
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
                UiText {
                    id: label

                    anchors.centerIn: parent
                    role: "body"
                    size: group.size === "md" ? 14 : 13
                    weight: 600
                    lineHeightFactor: 1.25
                    color: face.ink
                    text: pill.modelData.label
                }
                MouseArea {
                    id: press

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: pill.off ? Qt.ForbiddenCursor : Qt.PointingHandCursor
                    onClicked: {
                        group.forceActiveFocus();
                        if (!pill.off && !pill.isChosen)
                            group.chosen(pill.modelData.id);
                    }
                }
            }
        }
    }
}
