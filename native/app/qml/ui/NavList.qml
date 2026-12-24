pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// The left column of a settings screen (the web's NavList): up and down choose a category as the cursor lands on it.
// The chosen one is raised, the cursor volt; a count of changed settings may sit on the right.
FocusScope {
    id: list

    /// [{ id, label, icon, count }]
    property var items: []
    property string value
    property string forceCursorOn
    /// The zone of the pane beside it: right enters it at its entry
    property string paneZone

    signal chosen(string id)

    function take(id) {
        UiSounds.cue("tab", list);
        chosen(id);
    }
    /// Chooses the category that many along; false past either end, where the menu navigation carries on
    function stepBy(sign) {
        let i = -1;
        for (let k = 0; k < items.length; k++)
            if (items[k].id === value)
                i = k;
        i += sign;
        if (i < 0 || i >= items.length)
            return false;
        take(items[i].id);
        return true;
    }
    /// Where the cursor is, for the menu navigation
    function navBox() {
        for (const child of column.children)
            if (child.isChosen)
                return child.mapToItem(list, 0, 0, child.width, child.height);
        return Qt.rect(0, 0, width, height);
    }

    implicitWidth: 240
    implicitHeight: column.height
    activeFocusOnTab: true
    // Hovering would switch the pane under the pointer
    Nav.hover: false
    Nav.chosen: true

    Keys.onUpPressed: event => event.accepted = stepBy(-1)
    Keys.onDownPressed: event => event.accepted = stepBy(1)
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home && items.length > 0) {
            take(items[0].id);
            event.accepted = true;
        } else if (event.key === Qt.Key_End && items.length > 0) {
            take(items[items.length - 1].id);
            event.accepted = true;
        }
    }
    // The pane sits on the right: right enters it at its own entry, not at whatever is nearest
    Keys.onRightPressed: event => event.accepted = paneZone !== "" && Navigation.focusZone(list, paneZone)

    Column {
        id: column

        width: parent.width
        spacing: 4

        Repeater {
            model: list.items

            Item {
                id: entry

                required property var modelData
                readonly property bool isChosen: modelData.id === list.value

                width: column.width
                height: 48
                scale: press.pressed ? 0.985 : 1

                PillFace {
                    id: face

                    radius: Theme.rowRadius
                    chosen: entry.isChosen
                    cursor: list.forceCursorOn === entry.modelData.id || (list.activeFocus && entry.isChosen)
                    hovered: press.containsMouse
                    pressed: press.pressed
                }
                Icon {
                    id: icon

                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    name: entry.modelData.icon || ""
                    size: 20
                    colour: face.cursor ? Theme.void_ : entry.isChosen ? Theme.chalk : press.containsMouse ? Theme.fog : Theme.slate
                    visible: name !== ""
                }
                UiText {
                    x: icon.visible ? 14 + 20 + 12 : 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 14 - (count.visible ? count.width + 12 : 0)
                    role: "title"
                    lineHeightFactor: 1.25
                    elide: Text.ElideRight
                    color: face.ink
                    text: entry.modelData.label
                }
                Rectangle {
                    id: count

                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(20, figure.implicitWidth + 12)
                    height: 20
                    radius: 10
                    color: face.cursor ? Theme.alpha(Theme.void_, 0.15) : Theme.titanium
                    visible: (entry.modelData.count || 0) > 0

                    UiText {
                        id: figure

                        anchors.centerIn: parent
                        role: "chipText"
                        lineHeightFactor: 1
                        color: face.cursor ? Theme.void_ : Theme.fog
                        font.features: ({ "tnum": 1 })
                        text: String(entry.modelData.count || "")
                    }
                }
                MouseArea {
                    id: press

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        list.forceActiveFocus();
                        if (!entry.isChosen)
                            list.take(entry.modelData.id);
                    }
                }
            }
        }
    }
}
