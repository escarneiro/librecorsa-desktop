pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import LibreCorsa.Native
import "ui"

// Settings > Display > HUD > Edit layout (the web's HudEditor.tsx): the HUD of the drive with a frame round each group.
// A click picks a frame: the bar then names it, with its size, Hide and Reset, and only it shows a handle. Dragged a frame
// moves; its handle, or the wheel over it, resizes it. With the keys or a pad, Enter or A takes the frame under the cursor
// up: the arrows then move it and Q / E or LB / RB resize it, until Enter or Esc puts it down. It works on a copy
// (HudEditorModel): Done keeps it, Cancel drops it.
FocusScope {
    id: page

    /// HudEditorModel
    required property QtObject editor
    readonly property var boxes: editor.boxes
    readonly property var names: ({
        "top-left": "Top left", "top-center": "Top centre", "top-right": "Top right", "center-right": "Start checklist",
        "center-left": "Tyres", "center": "Radar", "bottom-left": "Bottom left", "bottom-center": "Bottom centre",
        "bottom-right": "Bottom right"
    })
    /// The frame that the bar tells of, if it is still on the screen
    property string picked
    readonly property string pick: boxes[picked] !== undefined ? picked : ""
    /// Taken up by the keys
    property bool carried: false
    readonly property bool carrying: carried && pick !== ""
    /// Held by the pointer: {id, pulls, x, y, part, box, moved}
    property var held: null
    readonly property string live: held && held.moved ? held.id : carrying ? pick : ""

    signal closed

    function open() {
        picked = "";
        carried = false;
        held = null;
        bar.dragged = false;
        editor.begin();
        editor.measure(page);
        visible = true;
        forceActiveFocus();
        doneButton.forceActiveFocus();
        bar.settle();
    }
    function close(keep) {
        if (!visible)
            return;
        editor.end(keep);
        visible = false;
        focus = false;
        closed();
    }
    function partOf(id) {
        return editor.parts[id] ?? { x: 0, y: 0, scale: 1, hidden: false };
    }
    function step(dir) {
        const by = 8;
        editor.drag(pick, partOf(pick), boxes[pick], dir === "left" ? -by : dir === "right" ? by : 0,
                    dir === "up" ? -by : dir === "down" ? by : 0, width, height);
    }
    function toggleHidden(id) {
        if (id !== "")
            editor.hide(id, !partOf(id).hidden);
    }
    /// The frame that the keys mean: the one taken up, or under the cursor
    readonly property string keyed: carrying ? pick : (frames.under ?? "")

    visible: false

    FocusNav {
        id: nav

        root: page
        enabled: page.visible
        autoFocus: false
        onBack: {
            if (page.carrying)
                page.carried = false;
            else
                page.close(true);
        }
        onStart: page.close(true)
        onPreviousTab: if (page.keyed !== "") page.editor.resize(page.keyed, -0.05)
        onNextTab: if (page.keyed !== "") page.editor.resize(page.keyed, 0.05)
        onAlt: page.toggleHidden(page.keyed)
        onSecondary: if (page.keyed !== "") page.editor.reset(page.keyed)
        moveHandler: dir => {
            if (!page.carrying)
                return false;
            page.step(dir);
            return true;
        }
    }
    Keys.onDeletePressed: if (page.keyed !== "") page.editor.reset(page.keyed)

    // The panels move under a drag, and fold, grow and go
    FrameAnimation {
        running: page.visible
        onTriggered: page.editor.measure(page)
    }
    onBoxesChanged: Qt.callLater(bar.settle)
    onPickChanged: Qt.callLater(bar.settle)
    onLiveChanged: Qt.callLater(bar.settle)
    onWidthChanged: Qt.callLater(bar.settle)
    onHeightChanged: Qt.callLater(bar.settle)

    // A press on no frame lets the picked one go, and the drive gets none
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onPressed: {
            page.picked = "";
            page.carried = false;
        }
        onWheel: wheel => wheel.accepted = true
    }

    Item {
        id: frames

        /// The one with the cursor
        property var under: undefined

        anchors.fill: parent

        Repeater {
            model: ["top-left", "top-center", "top-right", "center-right", "center-left", "center", "bottom-left", "bottom-center", "bottom-right"]

            Rectangle {
                id: frame

                required property string modelData
                readonly property var box: page.boxes[modelData] ?? Qt.rect(0, 0, 0, 0)
                readonly property bool lives: page.live === modelData
                readonly property bool isPick: page.pick === modelData
                readonly property bool away: page.editor.parts[modelData]?.hidden ?? false
                readonly property bool changed: page.editor.parts[modelData] !== undefined
                readonly property bool lit: lives || isPick || activeFocus || over.containsMouse
                readonly property var pull: page.editor.handleOf(modelData)

                objectName: "hudFrame-" + modelData
                visible: page.boxes[modelData] !== undefined
                x: box.x - 4
                y: box.y - 4
                width: box.width + 8
                height: box.height + 8
                radius: Theme.rowRadius
                color: lives ? Theme.alpha(Theme.volt, 0.15) : lit ? Theme.alpha(Theme.volt, 0.1)
                       : away ? Theme.alpha(Theme.void_, 0.4) : changed ? Theme.alpha(Theme.cyan, 0.1) : Theme.alpha(Theme.void_, 0.1)
                border.width: away && !lit ? 0 : 2
                border.color: lit ? Theme.volt : changed ? Theme.alpha(Theme.cyan, 0.8) : Theme.alpha(Theme.chalk, 0.4)
                activeFocusOnTab: true
                Nav.hover: false
                Accessible.role: Accessible.Button
                Accessible.name: page.names[modelData]

                onActiveFocusChanged: {
                    if (activeFocus)
                        frames.under = modelData;
                    else if (frames.under === modelData)
                        frames.under = undefined;
                }
                Keys.onReturnPressed: takeUp()
                Keys.onEnterPressed: takeUp()
                Keys.onSpacePressed: takeUp()
                function takeUp() {
                    page.carried = !(page.carrying && isPick);
                    page.picked = modelData;
                }

                // Hidden: a dashed line in the warning's colour
                Shape {
                    anchors.fill: parent
                    visible: frame.away && !frame.lit
                    ShapePath {
                        strokeColor: Theme.alpha(Theme.caution, 0.75)
                        strokeWidth: 2
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [3, 2]
                        fillColor: "transparent"
                        PathRectangle { x: 1; y: 1; width: frame.width - 2; height: frame.height - 2; radius: frame.radius }
                    }
                }
                MouseArea {
                    id: over

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.SizeAllCursor
                    onPressed: mouse => page.press(frame.modelData, false, mapToItem(page, mouse.x, mouse.y))
                    onPositionChanged: mouse => page.move(mapToItem(page, mouse.x, mouse.y))
                    onReleased: page.held = null
                    onCanceled: page.held = null
                    onWheel: wheel => {
                        // A notch is 120 here, and about 100 in the web
                        const by = Math.max(-0.1, Math.min(0.1, wheel.angleDelta.y / 1200));
                        if (by !== 0)
                            page.editor.resize(frame.modelData, by);
                    }
                }
                // While it moves or grows the bar steps aside: its size shows here instead
                Rectangle {
                    visible: frame.lives
                    y: frame.box.y < 40 ? parent.height + 4 : -height - 4
                    width: liveRow.width + 16
                    height: 24
                    radius: Theme.nubRadius
                    color: Theme.alpha(Theme.void_, 0.9)

                    Row {
                        id: liveRow

                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        UiText { role: "fieldLabel"; color: Theme.chalk; size: 12; text: page.names[frame.modelData] }
                        UiText {
                            objectName: "hudFrameSize"
                            role: "data"
                            size: 12
                            color: Theme.fog
                            text: Math.round(page.partOf(frame.modelData).scale * 100) + "%"
                        }
                    }
                }
                // The handle, on the corner away from the group's own
                Rectangle {
                    objectName: "hudHandle-" + frame.modelData
                    visible: frame.isPick
                    x: frame.pull.x > 0 ? parent.width + 4 : -width - 4
                    y: frame.pull.y > 0 ? parent.height - height + 2 : -2
                    width: 20
                    height: 20
                    radius: Theme.nubRadius
                    color: Theme.volt
                    border.width: 1
                    border.color: Theme.void_

                    Shape {
                        anchors.centerIn: parent
                        width: 12
                        height: 12
                        transform: Scale {
                            origin.x: 6
                            origin.y: 6
                            xScale: frame.pull.x
                            yScale: frame.pull.y
                        }
                        ShapePath {
                            strokeColor: Theme.void_
                            strokeWidth: 1.9
                            capStyle: ShapePath.RoundCap
                            fillColor: "transparent"
                            PathMultiline { paths: [[Qt.point(2.4, 9.6), Qt.point(9.6, 2.4)], [Qt.point(6, 9.6), Qt.point(9.6, 6)]] }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: frame.pull.x === frame.pull.y ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                        onPressed: mouse => page.press(frame.modelData, true, mapToItem(page, mouse.x, mouse.y))
                        onPositionChanged: mouse => page.move(mapToItem(page, mouse.x, mouse.y))
                        onReleased: page.held = null
                        onCanceled: page.held = null
                    }
                }
            }
        }
    }
    function press(id, pulls, at) {
        carried = false;
        picked = id;
        // The handle works from the first pixel; a press on a frame waits to tell a click from a drag
        held = { id: id, pulls: pulls, x: at.x, y: at.y, part: partOf(id), box: boxes[id], moved: pulls };
    }
    function move(at) {
        if (!held)
            return;
        const dx = at.x - held.x;
        const dy = at.y - held.y;
        if (!held.moved) {
            if (Math.hypot(dx, dy) < 6)
                return;
            held = Object.assign({}, held, { moved: true });
        }
        if (held.pulls)
            editor.pull(held.id, held.part, held.box, dx, dy);
        else
            editor.drag(held.id, held.part, held.box, dx, dy, width, height);
    }

    // It keeps off every frame, steps aside while one moves, and goes where it is dragged to
    Item {
        id: bar

        objectName: "hudEditorBar"
        property bool dragged: false
        readonly property bool hidden: page.live !== ""
        readonly property var told: page.pick !== "" ? page.partOf(page.pick) : null

        function settle() {
            if (!page.visible || dragged || hidden || width <= 0)
                return;
            const at = page.editor.barPlace(page.pick, width, height, page.width, page.height);
            x = at.x;
            y = at.y;
        }

        width: Math.min(560, page.width - 32)
        height: barColumn.height + 32
        onHeightChanged: Qt.callLater(settle)
        opacity: hidden ? 0 : 1
        Behavior on opacity {
            NumberAnimation { duration: 150 }
        }

        BoxShadow {
            anchors.fill: parent
            radius: Theme.tileRadius
            offsetY: 8
            blur: 24
            colour: Qt.rgba(0, 0, 0, 0.5)
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.tileRadius
            color: Theme.alpha(Theme.void_, 0.9)
            border.width: 1
            border.color: Theme.line
        }
        MouseArea {
            property point from

            anchors.fill: parent
            enabled: !bar.hidden
            cursorShape: Qt.SizeAllCursor
            onPressed: mouse => from = Qt.point(mouse.x, mouse.y)
            onPositionChanged: mouse => {
                bar.dragged = true;
                bar.x = Math.round(Math.max(0, Math.min(page.width - bar.width, bar.x + mouse.x - from.x)));
                bar.y = Math.round(Math.max(0, Math.min(page.height - bar.height, bar.y + mouse.y - from.y)));
            }
        }
        Column {
            id: barColumn

            x: 16
            y: 16
            width: parent.width - 32
            spacing: 12
            enabled: !bar.hidden

            Column {
                width: parent.width
                spacing: 4

                Item {
                    width: parent.width
                    height: 36

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "move"; size: 14; colour: Theme.fog }
                        UiText {
                            objectName: "hudEditorTitle"
                            anchors.verticalCenter: parent.verticalCenter
                            role: "title"
                            size: 15
                            color: Theme.chalk
                            text: bar.told ? page.names[page.pick] : "Edit HUD layout"
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: bar.told !== null
                            role: "data"
                            size: 13
                            color: Theme.fog
                            text: bar.told ? Math.round(bar.told.scale * 100) + "%" : ""
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: bar.told?.hidden ?? false
                            role: "title"
                            size: 13
                            color: Theme.caution
                            text: "Hidden"
                        }
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        visible: bar.told !== null

                        IconButton {
                            objectName: "hudEditorHide"
                            size: "sm"
                            variant: "secondary"
                            icon: bar.told?.hidden ? "show" : "hide"
                            label: (bar.told?.hidden ? "Show " : "Hide ") + (page.names[page.pick] ?? "")
                            onClicked: page.toggleHidden(page.pick)
                        }
                        Button {
                            objectName: "hudEditorReset"
                            size: "sm"
                            variant: "ghost"
                            enabled: page.editor.parts[page.pick] !== undefined
                            text: "Reset"
                            onClicked: page.editor.reset(page.pick)
                        }
                    }
                }
                UiText {
                    objectName: "hudEditorHint"
                    width: parent.width
                    role: "hint"
                    color: Theme.fog
                    wrapMode: Text.WordWrap
                    text: {
                        const pad = Navigation.mode === "pad";
                        if (Navigation.mode === "pointer")
                            return "Drag panels to move them. Drag a corner or scroll over a panel to resize.";
                        const names = Navigation.family === "playstation" ? ["✕", "L1 and R1", "△", "□"] : ["A", "LB and RB", "Y", "X"];
                        return pad ? `${names[0]} on a panel takes it up: the D-pad then moves it. ${names[1]} resize it, ${names[2]} hides it, ${names[3]} resets it.`
                                   : "Enter on a panel takes it up: the arrows then move it. Q and E resize it, Y hides it, Delete resets it.";
                    }
                }
            }
            Item {
                width: parent.width
                height: doneButton.height

                Button {
                    objectName: "hudEditorResetAll"
                    size: "md"
                    variant: "ghost"
                    enabled: Object.keys(page.editor.parts).length > 0
                    text: "Reset layout"
                    onClicked: page.editor.resetAll()
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8

                    Button {
                        objectName: "hudEditorCancel"
                        size: "md"
                        variant: "secondary"
                        text: "Cancel"
                        onClicked: page.close(false)
                    }
                    Button {
                        id: doneButton

                        objectName: "hudEditorDone"
                        size: "md"
                        variant: "primary"
                        text: "Done"
                        onClicked: page.close(true)
                    }
                }
            }
        }
    }
}
