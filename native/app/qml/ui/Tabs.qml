pragma ComponentBehavior: Bound

import QtQuick
import LibreCorsa.Native

// A strip of tabs (the web's Tabs): a tab is chosen as the cursor lands on it, so left and right switch pages. The
// chosen tab is raised, the cursor volt. `wrap` lets a long strip run onto more lines in a card-cornered box.
FocusScope {
    id: bar

    /// [{ id, label, icon, badge, dot }]: `badge` is a short figure after the label, `dot` a status dot's colour there
    property var tabs: []
    property string value
    /// "md" 40 px or "sm" 36 px tabs
    property string size: "md"
    property bool wrap: false
    /// Keys to show either side, as "Q" and "E" (none when empty)
    property string previousKey
    property string nextKey
    /// Shows the cursor on this tab without the focus (the kit)
    property string forceCursorOn

    signal chosen(string id)

    function indexOf(id) {
        for (let i = 0; i < tabs.length; i++)
            if (tabs[i].id === id)
                return i;
        return -1;
    }
    function take(id) {
        UiSounds.cue("tab", bar);
        chosen(id);
    }
    /// Chooses the tab that many along; false past either end, where the menu navigation carries on
    function stepBy(sign) {
        const i = indexOf(value) + sign;
        if (i < 0 || i >= tabs.length)
            return false;
        take(tabs[i].id);
        return true;
    }
    function entries() {
        const all = [];
        for (const child of (wrap ? flow : row).children)
            if (child.modelData !== undefined)
                all.push(child);
        return all;
    }
    /// Where the cursor is, for the menu navigation
    function navBox() {
        for (const e of entries())
            if (e.isChosen)
                return e.mapToItem(bar, 0, 0, e.width, e.height);
        return Qt.rect(0, 0, width, height);
    }
    /// Up or down to the nearest tab on another line of a wrapping strip
    function across(dir) {
        if (!wrap)
            return false;
        const list = entries();
        const boxes = [];
        let from = null;
        for (const e of list) {
            const box = e.mapToItem(bar, 0, 0, e.width, e.height);
            boxes.push(box);
            if (e.isChosen)
                from = box;
        }
        const i = from ? Navigation.nearest(from, boxes, dir) : -1;
        if (i < 0)
            return false;
        take(list[i].modelData.id);
        return true;
    }

    implicitWidth: line.width
    implicitHeight: line.height
    activeFocusOnTab: true
    // Hovering would switch the page under the pointer
    Nav.hover: false
    Nav.chosen: true

    Keys.onLeftPressed: event => event.accepted = stepBy(-1)
    Keys.onRightPressed: event => event.accepted = stepBy(1)
    Keys.onUpPressed: event => event.accepted = across("up")
    Keys.onDownPressed: event => event.accepted = across("down")
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Home && tabs.length > 0) {
            take(tabs[0].id);
            event.accepted = true;
        } else if (event.key === Qt.Key_End && tabs.length > 0) {
            take(tabs[tabs.length - 1].id);
            event.accepted = true;
        }
    }

    Row {
        id: line

        spacing: 8

        KeyCap {
            anchors.verticalCenter: parent.verticalCenter
            text: bar.previousKey
            textSize: 10
            sidePadding: 6
            visible: bar.previousKey !== ""
        }

        Item {
            id: strip

            anchors.verticalCenter: parent.verticalCenter
            width: bar.wrap ? bar.width : row.width + 8
            height: (bar.wrap ? flow.height : row.height) + 8

            Rectangle {
                anchors.fill: parent
                radius: bar.wrap ? Theme.cardRadius : height / 2
                color: Theme.alpha(Theme.void_, 0.85)
                border.width: 1
                border.color: Theme.line
            }
            Row {
                id: row

                x: 4
                y: 4
                spacing: 4
                visible: !bar.wrap

                Repeater {
                    model: bar.wrap ? [] : bar.tabs
                    delegate: tab
                }
            }
            Flow {
                id: flow

                x: 4
                y: 4
                width: parent.width - 8
                spacing: 4
                visible: bar.wrap

                Repeater {
                    model: bar.wrap ? bar.tabs : []
                    delegate: tab
                }
            }
        }

        KeyCap {
            anchors.verticalCenter: parent.verticalCenter
            text: bar.nextKey
            textSize: 10
            sidePadding: 6
            visible: bar.nextKey !== ""
        }
    }

    Component {
        id: tab

        Item {
            id: entry

            required property var modelData
            readonly property bool isChosen: modelData.id === bar.value

            width: words.width + 32
            height: bar.size === "md" ? 40 : 36
            scale: press.pressed ? 0.985 : 1

            PillFace {
                id: face

                chosen: entry.isChosen
                cursor: bar.forceCursorOn === entry.modelData.id || (bar.activeFocus && entry.isChosen)
                hovered: press.containsMouse
                pressed: press.pressed
            }
            Row {
                id: words

                anchors.centerIn: parent
                spacing: 8

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: entry.modelData.icon || ""
                    size: 16
                    colour: face.ink
                    opacity: entry.isChosen || face.cursor ? 1 : 0.7
                    visible: name !== ""
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "title"
                    size: bar.size === "md" ? 15 : 14
                    color: face.ink
                    text: entry.modelData.label
                }
                UiText {
                    anchors.verticalCenter: parent.verticalCenter
                    role: "mono"
                    size: 12
                    opacity: 0.7
                    color: face.ink
                    text: entry.modelData.badge || ""
                    visible: text !== ""
                }
                StatusDot {
                    anchors.verticalCenter: parent.verticalCenter
                    colour: entry.modelData.dot || Theme.slate
                    visible: !!entry.modelData.dot
                }
            }
            MouseArea {
                id: press

                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    bar.forceActiveFocus();
                    if (!entry.isChosen)
                        bar.take(entry.modelData.id);
                }
            }
        }
    }
}
