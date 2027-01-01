pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import LibreCorsa.Native
import "garage"
import "race"
import "ui"

// The in-car menu (the web's MultiPageMfd.tsx and mfd/): closed, a line at the HUD's bottom right; open, its tabs.
// Car has the car's own dials, Pit the next stop, Info its sheets. The D-pad or the four dial keys work it while driving, and the mouse.
// Hard plates as the HUD's: no radius, one corner cut, volt only for the cursor. `model` is MfdModel; the presses come
// to it from SceneControls.
Item {
    id: mfd

    required property QtObject model
    /// ControlBindings, for the prompts
    required property QtObject bindings
    /// HudModel, for the Radar sheet
    property QtObject hud: null

    readonly property bool folded: model.folded
    readonly property bool onCar: model.tab === "car"
    readonly property bool inPit: model.tab === "pit"
    readonly property bool byPad: Navigation.prompts !== "keyboard"
    readonly property var sheetNames: ({ rel: "Relative", stnd: "Standings", tyre: "Tyres", energy: "Energy", radar: "Radar" })
    readonly property color plate: Theme.alpha(Theme.void_, 0.9)
    readonly property color foot: Theme.alpha(Theme.void_, 0.96)

    width: folded ? Math.max(300, pill.implicitWidth + 20) : 316
    height: folded ? pill.implicitHeight + 12 : panel.height + 20

    // A word above or beside a reading (HUD_LBL tracked 0.12em)
    component Lbl: UiText {
        role: "hudLbl"
        tracking: 0.12
        lineHeightFactor: 1.2
        color: Theme.slate
    }
    component Data: UiText {
        role: "data"
        size: 11
        lineHeightFactor: 1.2
    }
    component Tick: Icon {
        size: 12
        colour: Theme.slate
    }

    // One control's prompt: the pad's glyph or the keys
    component Control: Row {
        id: control

        /// "vertical", "horizontal", "page" or "toggle"
        property string does

        readonly property var pads: mfd.bindings.padButtons
        readonly property var standard: ["a", "b", "x", "y", "lb", "rb", "lt", "rt", "view", "menu", "l3", "r3",
                                         "dpad-up", "dpad-down", "dpad-left", "dpad-right"]
        readonly property var parts: {
            if (mfd.byPad) {
                if (does === "vertical" || does === "horizontal") {
                    const pair = (does === "vertical" ? [pads.mfdUp, pads.mfdDown] : [pads.mfdPrev, pads.mfdNext]);
                    if (does === "vertical" && pair[0] === 12 && pair[1] === 13)
                        return [{ glyph: "dpad-vertical" }];
                    if (does === "horizontal" && pair[0] === 14 && pair[1] === 15)
                        return [{ glyph: "dpad-horizontal" }];
                    return pair.filter(b => b >= 0).map(ofButton);
                }
                // Held, the menu's button closes it too
                const button = does === "page" || pads.mfdPage >= 0 ? pads.mfdPage : pads.mfd;
                return button >= 0 ? [ofButton(button)] : [];
            }
            const keys = mfd.bindings.mfdKeys;
            const wanted = ({ vertical: ["mfdDown", "mfdUp"], horizontal: ["mfdPrev", "mfdNext"], page: ["mfdPage"],
                              toggle: ["mfd"] })[does] || [];
            return wanted.filter(a => keys[a] !== undefined).map(a => keys[a]);
        }
        function ofButton(button) {
            return button < standard.length ? { glyph: standard[button] } : { text: String(button) };
        }

        spacing: 2
        visible: parts.length > 0

        Repeater {
            model: control.parts

            Item {
                id: part

                required property var modelData
                readonly property bool drawn: modelData.glyph !== undefined

                implicitWidth: drawn ? glyph.implicitWidth : cap.implicitWidth
                implicitHeight: 22

                PadGlyph {
                    id: glyph

                    visible: part.drawn
                    button: part.modelData.glyph ?? "a"
                    family: Navigation.family
                }
                KeyCap {
                    id: cap

                    visible: !part.drawn
                    radius: 0
                    text: part.modelData.text ?? ""
                    arrow: part.modelData.arrow ?? ""
                }
            }
        }
    }

    // The plate, its top left corner cut at 45°
    Shape {
        id: back

        readonly property real cut: mfd.folded ? 10 : 14

        objectName: "mfdPlate"
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeWidth: -1
            fillColor: mfd.plate
            startX: back.cut
            startY: 0
            PathLine { x: back.width; y: 0 }
            PathLine { x: back.width; y: back.height }
            PathLine { x: 0; y: back.height }
            PathLine { x: 0; y: back.cut }
            PathLine { x: back.cut; y: 0 }
        }
    }

    // ---- Closed ----
    Row {
        id: pill

        visible: mfd.folded
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Slant {
            anchors.verticalCenter: parent.verticalCenter
            width: chip.implicitWidth + 16
            height: 20
            fill: Theme.volt

            UiText {
                id: chip

                anchors.centerIn: parent
                role: "chipText"
                size: 10
                color: Theme.void_
                text: "MFD"
            }
        }
        Lbl {
            anchors.verticalCenter: parent.verticalCenter
            text: mfd.onCar ? "Car" : mfd.inPit ? "Pit" : mfd.sheetNames[mfd.model.sheet] ?? ""
        }
        Item {
            id: line

            // The button's glyph stands at the end of the plate
            implicitWidth: Math.max(words.implicitWidth, 300 - 20 - 16 - chipRoom)
            readonly property real chipRoom: pill.children[0].width + pill.children[1].width + opener.width + 8
            height: 22
            anchors.verticalCenter: parent.verticalCenter

            Row {
                id: words

                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                CompoundGlyph {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: mfd.inPit
                    width: 13
                    height: 13
                    compound: mfd.model.pit.compound ?? ""
                }
                Repeater {
                    model: mfd.model.summary

                    Data {
                        required property string modelData

                        objectName: "mfdSummary"
                        text: modelData
                        color: mfd.inPit && mfd.model.pit.boxing ? Theme.caution
                             : !mfd.onCar && !mfd.inPit && mfd.model.sheet === "rel" ? Theme.slate : Theme.chalk
                    }
                }
            }
        }
        Control {
            id: opener

            anchors.verticalCenter: parent.verticalCenter
            does: "page"
        }
    }
    MouseArea {
        anchors.fill: parent
        enabled: mfd.folded
        cursorShape: Qt.PointingHandCursor
        onClicked: mfd.model.open(true)
    }

    // ---- Open ----
    // The plate keeps its presses from the scene behind
    MouseArea {
        anchors.fill: parent
        enabled: !mfd.folded
    }
    Column {
        id: panel

        visible: !mfd.folded
        x: 10
        y: 10
        width: mfd.width - 20
        spacing: 8

        // The tabs, the menu's button at the end
        Item {
            width: parent.width
            height: 28

            Shared {
                id: strip

                width: parent.width - (next.visible ? next.width + 6 : 0)

                Repeater {
                    model: [{ id: "car", name: "Car", icon: "tractionControl" }].concat(
                        mfd.model.hasPit ? [{ id: "pit", name: "Pit", icon: "pitLane" }] : [],
                        [{ id: "info", name: "Info", icon: "lapTimes" }])

                    Slant {
                        id: tabPart

                        required property var modelData
                        readonly property bool chosen: mfd.model.tab === modelData.id

                        objectName: "mfdTab-" + modelData.id
                        readonly property real wide: named.implicitWidth + 16

                        onWideChanged: strip.measure()
                        width: wide + strip.share
                        height: 28
                        fill: chosen ? Theme.line : Theme.titanium
                        edge: chosen ? Theme.white(0.55) : "transparent"

                        Row {
                            id: named

                            anchors.centerIn: parent
                            spacing: 6

                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: tabPart.modelData.icon
                                size: 14
                                colour: tabPart.chosen || over.containsMouse ? Theme.chalk : Theme.slate
                            }
                            UiText {
                                anchors.verticalCenter: parent.verticalCenter
                                role: "chipText"
                                color: tabPart.chosen || over.containsMouse ? Theme.chalk : Theme.slate
                                text: tabPart.modelData.name
                            }
                        }
                        MouseArea {
                            id: over

                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mfd.model.showTab(tabPart.modelData.id)
                        }
                    }
                }
            }
            Control {
                id: next

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                does: "page"
            }
        }

        // The tab: always as high, so the menu's top edge never moves
        Item {
            width: parent.width
            height: 286

            Loader {
                anchors.fill: parent
                active: !mfd.folded
                sourceComponent: mfd.onCar ? carTab : mfd.inPit ? pitTab : infoTab
            }
        }

        // What the buttons do here
        Row {
            height: 22
            spacing: 10

            component Prompt: Row {
                property alias does: sign.does
                property alias text: word.text

                spacing: 4

                Control {
                    id: sign
                }
                Lbl {
                    id: word

                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Prompt {
                visible: mfd.onCar || mfd.inPit
                does: "vertical"
                text: "Select"
            }
            Prompt {
                does: "horizontal"
                text: mfd.onCar || mfd.inPit ? "Adjust" : "Sheet"
            }
            Prompt {
                visible: mfd.model.racing && !mfd.onCar && !mfd.inPit && mfd.model.sheet === "stnd"
                does: "vertical"
                text: "Scroll"
            }
            Prompt {
                id: closer

                does: "toggle"
                text: mfd.byPad && mfd.bindings.padButtons.mfdPage >= 0 ? "Hold: close" : "Close"

                MouseArea {
                    parent: closer.parent
                    x: closer.x
                    width: closer.width
                    height: 22
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mfd.model.open(false)
                }
            }
        }
    }

    // Parts as wide as their words need (`wide`), what is left over shared among them evenly
    component Shared: Row {
        property real share: 0

        function measure() {
            const own = children.filter(c => c.wide !== undefined);
            share = own.length > 0 ? Math.max(0, (width - spacing * (own.length - 1) - own.reduce((sum, c) => sum + c.wide, 0)) / own.length) : 0;
        }

        spacing: 4
        onWidthChanged: measure()
        onChildrenChanged: measure()
    }

    // A box skewed -12° about its centre, as CSS's -skew-x-12
    component Slant: Item {
        id: slant

        property color fill
        property color edge: "transparent"
        readonly property real lean: height / 2 * Math.tan(12 * Math.PI / 180)

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            // Its edge lies inside it
            ShapePath {
                strokeWidth: slant.edge.a > 0 ? 1 : -1
                strokeColor: slant.edge
                joinStyle: ShapePath.MiterJoin
                fillColor: slant.fill
                startX: slant.lean + (strokeWidth > 0 ? 0.5 : 0)
                startY: strokeWidth > 0 ? 0.5 : 0
                PathLine { x: slant.width + slant.lean - (slant.edge.a > 0 ? 0.5 : 0); y: slant.edge.a > 0 ? 0.5 : 0 }
                PathLine { x: slant.width - slant.lean - (slant.edge.a > 0 ? 0.5 : 0); y: slant.height - (slant.edge.a > 0 ? 0.5 : 0) }
                PathLine { x: -slant.lean + (slant.edge.a > 0 ? 0.5 : 0); y: slant.height - (slant.edge.a > 0 ? 0.5 : 0) }
                PathLine { x: slant.lean + (slant.edge.a > 0 ? 0.5 : 0); y: slant.edge.a > 0 ? 0.5 : 0 }
            }
        }
    }
    // The line at the foot of a tab that says what matters on it
    component Foot: Rectangle {
        width: parent.width
        height: 34
        color: mfd.foot
    }

    // ---- Car: its dials ----
    Component {
        id: carTab

        Item {
            id: car

            readonly property int row: mfd.model.row
            readonly property var dials: mfd.model.dials
            readonly property int firstRare: dials.findIndex(d => d.rare)
            readonly property var words: dials[row]
            /// Where each row is, the "Less often" line before the first rare one
            function placeOf(index) {
                return index * 31 + (firstRare >= 0 && index >= firstRare ? 21 : 0);
            }
            readonly property real total: placeOf(dials.length) - 3
            readonly property real scrolled: Math.max(0, Math.min(Math.max(0, total - window.height), placeOf(row) + 14 - window.height / 2))

            Item {
                id: window

                width: parent.width
                height: 240
                clip: true

                Item {
                    width: parent.width
                    y: -car.scrolled

                    Behavior on y {
                        NumberAnimation {
                            duration: 150
                            easing.type: Easing.OutCubic
                        }
                    }

                    Lbl {
                        visible: car.firstRare >= 0
                        x: 8
                        y: car.placeOf(car.firstRare) - 21 + 18 - height
                        color: Theme.dim
                        text: "Less often"
                    }
                    Repeater {
                        model: car.dials.length

                        Rectangle {
                            id: line

                            required property int index
                            readonly property var dial: car.dials[index] ?? ({})
                            readonly property var value: mfd.model.values[index] ?? ({})
                            readonly property bool chosen: index === car.row

                            objectName: "mfdDial-" + index
                            y: car.placeOf(index)
                            width: window.width
                            height: 28
                            color: chosen ? Theme.alpha(Theme.volt, 0.07) : Theme.white(0.03)
                            border.width: chosen ? 2 : 0
                            border.color: Theme.volt

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: mfd.model.pointAt(line.index)
                            }
                            Column {
                                x: 8
                                width: parent.width - 16
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4

                                Item {
                                    width: parent.width
                                    height: valueText.height

                                    UiText {
                                        anchors.left: parent.left
                                        anchors.right: arrows.left
                                        anchors.rightMargin: 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: 12
                                        weight: 600
                                        lineHeightFactor: 1.2
                                        elide: Text.ElideRight
                                        color: line.dial.rare ? Theme.fog : Theme.chalk
                                        text: line.dial.title ?? ""
                                    }
                                    Row {
                                        id: arrows

                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 6

                                        Stepper {
                                            row: line.index
                                            way: -1
                                            visible: line.chosen
                                        }
                                        Data {
                                            id: valueText

                                            objectName: "mfdValue-" + line.index
                                            size: 13
                                            width: Math.min(132, implicitWidth)
                                            elide: Text.ElideRight
                                            color: line.value.active ? Theme.caution : line.value.off ? Theme.slate : Theme.chalk
                                            text: line.value.text ?? ""

                                            // With Shift: the dials as they are now become this preset
                                            MouseArea {
                                                anchors.fill: parent
                                                enabled: line.dial.preset === true
                                                onClicked: mouse => {
                                                    if (mouse.modifiers & Qt.ShiftModifier)
                                                        mfd.model.savePreset();
                                                    else
                                                        mfd.model.pointAt(line.index);
                                                }
                                            }
                                        }
                                        Stepper {
                                            row: line.index
                                            way: 1
                                            visible: line.chosen
                                        }
                                    }
                                }
                                Row {
                                    id: bar

                                    readonly property int pieces: line.value.pieces ?? 0

                                    visible: line.chosen && pieces > 1
                                    spacing: 2

                                    Repeater {
                                        model: bar.visible ? bar.pieces : 0

                                        Rectangle {
                                            required property int index

                                            width: (line.width - 16 - 2 * (bar.pieces - 1)) / bar.pieces
                                            height: 3
                                            color: !line.value.off && index < line.value.filled ? Theme.volt : Theme.titanium
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Tick {
                    visible: car.scrolled + window.height < car.total
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    name: "expand"
                }
            }

            component Stepper: Tick {
                id: stepper

                property int row
                property int way

                anchors.verticalCenter: parent.verticalCenter
                name: way < 0 ? "previous" : "next"

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mfd.model.step(stepper.row, stepper.way)
                }
            }

            Foot {
                visible: car.words !== undefined
                anchors.bottom: parent.bottom

                Row {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Tick {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "previous"
                    }
                    Data {
                        size: 12
                        color: Theme.fog
                        text: car.words?.low ?? ""
                    }
                }
                Lbl {
                    anchors.centerIn: parent
                    text: car.words?.brief ?? ""
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Data {
                        size: 12
                        color: Theme.fog
                        text: car.words?.high ?? ""
                    }
                    Tick {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "next"
                    }
                }
            }
        }
    }

    // ---- Pit: the next stop ----
    Component {
        id: pitTab

        Item {
            id: pit

            readonly property var stop: mfd.model.pit

            component Change: Tick {
                id: change

                property int row
                property int way

                anchors.verticalCenter: parent.verticalCenter
                name: way < 0 ? "previous" : "next"

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: mfd.model.stepPit(change.row, change.way)
                }
            }

            Column {
                id: rows

                width: parent.width
                spacing: 3

                Repeater {
                    model: ["Plan", "Box this lap", "Next tyres", "Repair"]

                    Rectangle {
                        id: choice

                        required property int index
                        required property string modelData
                        readonly property bool chosen: index === mfd.model.pitRow

                        objectName: "mfdPit-" + index
                        width: rows.width
                        height: 30
                        color: chosen ? Theme.alpha(Theme.volt, 0.07) : Theme.white(0.03)
                        border.width: chosen ? 2 : 0
                        border.color: Theme.volt

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mfd.model.pointAtPit(choice.index)
                        }
                        UiText {
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12
                            weight: 600
                            lineHeightFactor: 1.2
                            text: choice.modelData
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Change {
                                visible: choice.chosen
                                row: choice.index
                                way: -1
                            }
                            Data {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: choice.index === 0 || choice.index === 3
                                objectName: "mfdPitValue-" + choice.index
                                size: 13
                                color: (choice.index === 0 ? pit.stop.picked >= 0 : pit.stop.repairs) ? Theme.chalk : Theme.slate
                                text: (choice.index === 0 ? pit.stop.plan : pit.stop.repair) ?? ""
                            }
                            Slant {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: choice.index === 1
                                width: called.implicitWidth + 16
                                height: 20
                                fill: pit.stop.boxing ? Theme.volt : Theme.titanium

                                UiText {
                                    id: called

                                    anchors.centerIn: parent
                                    role: "chipText"
                                    size: 10
                                    color: pit.stop.boxing ? Theme.void_ : Theme.slate
                                    text: pit.stop.boxing ? "Boxing" : "Stay out"
                                }
                            }
                            Row {
                                visible: choice.index === 2
                                spacing: 4

                                Repeater {
                                    model: ["soft", "medium", "hard", "intermediate", "wet"]

                                    Rectangle {
                                        id: tyre

                                        required property string modelData
                                        objectName: "mfdPitTyre-" + modelData
                                        // (not `next`: an id of this file has that name, and would win)
                                        readonly property bool fitted: modelData === pit.stop.compound

                                        width: 22
                                        height: 22
                                        color: fitted ? Theme.line : "transparent"
                                        border.width: fitted ? 1 : 0
                                        border.color: Theme.white(0.6)
                                        opacity: fitted ? 1 : 0.45

                                        CompoundGlyph {
                                            anchors.centerIn: parent
                                            width: 16
                                            height: 16
                                            compound: tyre.modelData
                                        }
                                    }
                                }
                            }
                            Change {
                                visible: choice.chosen
                                row: choice.index
                                way: 1
                            }
                        }
                    }
                }
            }

            // The plans, the picked one outlined
            Column {
                anchors.top: rows.bottom
                anchors.topMargin: 6
                width: parent.width
                spacing: 2

                Item {
                    width: parent.width
                    height: 18

                    Lbl {
                        x: 4
                        anchors.bottom: parent.bottom
                        color: Theme.dim
                        text: "Plans"
                    }
                    Data {
                        id: stopsMade

                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.bottom: parent.bottom
                        size: 10
                        color: pit.stop.owes ? Theme.caution : Theme.slate
                        text: pit.stop.stops ?? ""
                    }
                    // Two dry compounds are asked for: whether they were used
                    Lbl {
                        visible: (pit.stop.compounds ?? 0) > 0
                        anchors.right: stopsMade.left
                        anchors.rightMargin: 8
                        anchors.bottom: parent.bottom
                        color: pit.stop.compounds === 1 ? Theme.gain : Theme.caution
                        text: "2 DRY"
                    }
                }
                Repeater {
                    model: mfd.model.plans.length

                    Rectangle {
                        id: plan

                        required property int index
                        readonly property var it: mfd.model.plans[index] ?? ({})
                        readonly property bool picked: index === pit.stop.picked
                        readonly property color ink: picked ? Theme.chalk : Theme.fog

                        width: pit.width
                        height: 22
                        color: picked ? Theme.line : Theme.white(0.03)
                        border.width: picked ? 1 : 0
                        border.color: Theme.white(0.5)

                        Row {
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8

                            Data {
                                anchors.verticalCenter: parent.verticalCenter
                                rightPadding: 4
                                color: plan.ink
                                text: plan.it.name ?? ""
                            }
                            CompoundGlyph {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14
                                height: 14
                                compound: plan.it.compound ?? ""
                            }
                            Data {
                                anchors.verticalCenter: parent.verticalCenter
                                color: plan.ink
                                text: plan.it.tyres ?? ""
                            }
                        }
                        Data {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            color: plan.it.repair ? plan.ink : Theme.dim
                            text: plan.it.repair ? "+ repair" : "no repair"
                        }
                    }
                }
                Data {
                    x: 4
                    topPadding: 2
                    size: 10
                    color: Theme.slate
                    text: pit.stop.damage ?? ""
                }
            }

            Foot {
                anchors.bottom: parent.bottom

                CompoundGlyph {
                    id: footTyre

                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    compound: pit.stop.compound ?? ""
                }
                Data {
                    objectName: "mfdPitFoot"
                    anchors.left: footTyre.right
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    text: pit.stop.foot ?? ""
                }
            }
        }
    }

    // ---- Info: its sheets ----
    Component {
        id: infoTab

        Item {
            Item {
                id: picker

                width: parent.width
                height: 26

                Tick {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "previous"
                }
                Shared {
                    id: sheets

                    x: 16
                    width: parent.width - 32
                    height: parent.height

                    Repeater {
                        model: mfd.model.sheets

                        Item {
                            id: page

                            required property string modelData
                            readonly property bool chosen: mfd.model.sheet === modelData

                            objectName: "mfdSheet-" + modelData
                            readonly property real wide: title.implicitWidth

                            onWideChanged: sheets.measure()
                            width: wide + sheets.share
                            height: parent.height

                            UiText {
                                id: title

                                anchors.centerIn: parent
                                role: "chipText"
                                size: 10
                                color: page.chosen ? Theme.chalk : Theme.dim
                                text: mfd.sheetNames[page.modelData]
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: page.chosen ? 2 : 1
                                color: page.chosen ? Theme.volt : Theme.line
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: mfd.model.showSheet(page.modelData)
                            }
                        }
                    }
                }
                Tick {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    name: "next"
                }
            }
            Loader {
                y: 32
                width: parent.width
                height: parent.height - y
                sourceComponent: mfd.model.sheet === "stnd" ? (mfd.model.racing ? standingsSheet : lapsSheet) : mfd.model.sheet === "tyre" ? tyresSheet : mfd.model.sheet === "radar" ? radarSheet : mfd.model.sheet === "energy" ? energySheet : relativeSheet
            }
        }
    }
    component Nothing: UiText {
        anchors.centerIn: parent
        size: 12
        color: Theme.slate
    }
    // A car in the race's two sheets: its place, colour, code and tyre
    component CarRow: Rectangle {
        id: carRow

        property var car: ({})
        property bool quiet: false
        readonly property bool mine: car.player === true
        readonly property color ink: mine ? Theme.void_ : quiet ? Theme.slate : Theme.chalk

        width: parent ? parent.width : 0
        color: mine ? Theme.volt : Theme.white(0.03)
    }
    // The cars about, from above
    Component {
        id: radarSheet

        Item {
            RadarItem {
                objectName: "mfdRadar"
                anchors.centerIn: parent
                width: 248
                height: 248
                detail: mfd.scale * Screen.devicePixelRatio
                range: 10
                model: mfd.hud
            }
        }
    }
    // The cars near on the road, those ahead over the player
    Component {
        id: relativeSheet

        Item {
            id: near

            readonly property var rows: mfd.model.relative.rows ?? []

            Nothing {
                visible: near.rows.length <= 1
                text: "No cars on track"
            }
            Item {
                visible: near.rows.length > 1
                width: parent.width
                height: 14

                Lbl {
                    x: 8
                    anchors.bottom: parent.bottom
                    color: Theme.dim
                    text: "On road"
                }
                Lbl {
                    anchors.right: parent.right
                    anchors.rightMargin: 64
                    anchors.bottom: parent.bottom
                    color: Theme.dim
                    text: "Gap"
                }
                Lbl {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.bottom: parent.bottom
                    color: Theme.dim
                    text: "Per lap"
                }
            }
            Column {
                visible: near.rows.length > 1
                y: 20
                width: parent.width
                spacing: 3

                Repeater {
                    model: near.rows.length

                    CarRow {
                        id: other

                        required property int index

                        objectName: "mfdNear"
                        car: near.rows[index] ?? ({})
                        quiet: car.pit === true || (car.laps ?? "") !== ""
                        height: 24

                        // In a fight: ahead or behind by less than a second
                        Rectangle {
                            visible: (other.car.close ?? 0) !== 0
                            width: 3
                            height: parent.height
                            color: other.car.close > 0 ? Theme.gain : Theme.caution
                        }
                        Data {
                            x: 28 - width
                            anchors.verticalCenter: parent.verticalCenter
                            size: 11
                            color: other.mine ? Theme.void_ : Theme.slate
                            text: other.car.position ?? ""
                        }
                        Rectangle {
                            x: 36
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3
                            height: 14
                            opacity: other.quiet ? 0.5 : 1
                            color: other.mine ? Theme.void_ : other.car.colour ?? "transparent"
                        }
                        Data {
                            x: 47
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12
                            color: other.ink
                            text: other.car.code ?? ""
                        }
                        CompoundGlyph {
                            x: 91
                            anchors.verticalCenter: parent.verticalCenter
                            width: 14
                            height: 14
                            compound: other.car.compound ?? ""
                        }
                        Row {
                            x: 113
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4

                            Repeater {
                                model: [{ text: other.car.laps ?? "", fill: Theme.alpha(Theme.info, 0.15), ink: Theme.info },
                                        { text: other.car.pit ? "Pit" : "", fill: Theme.caution, ink: Theme.void_ }]

                                Rectangle {
                                    id: chip

                                    required property var modelData

                                    visible: modelData.text !== ""
                                    width: said.implicitWidth + 8
                                    height: 14
                                    color: modelData.fill

                                    UiText {
                                        id: said

                                        anchors.centerIn: parent
                                        role: "chipText"
                                        size: 9
                                        lineHeightFactor: 1
                                        color: chip.modelData.ink
                                        text: chip.modelData.text
                                    }
                                }
                            }
                        }
                        Data {
                            anchors.right: parent.right
                            anchors.rightMargin: 64
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12
                            color: other.ink
                            text: other.car.gap ?? ""
                        }
                        Data {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            size: 11
                            color: other.car.good ? Theme.gain : Theme.caution
                            text: other.car.trend ?? ""
                        }
                    }
                }
            }
            Foot {
                visible: near.rows.length > 1
                anchors.bottom: parent.bottom

                Data {
                    objectName: "mfdAhead"
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: mfd.model.relative.catching ? Theme.gain : Theme.fog
                    text: mfd.model.relative.ahead ?? ""
                }
                Data {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: mfd.model.relative.caught ? Theme.caution : Theme.fog
                    text: mfd.model.relative.behind ?? ""
                }
            }
        }
    }
    // The race's order: the leader, and a window round the player that up and down move
    Component {
        id: standingsSheet

        Item {
            id: board

            readonly property var sheet: mfd.model.standings
            readonly property var rows: sheet.rows ?? []

            Item {
                width: parent.width
                height: 14

                Lbl {
                    anchors.right: parent.right
                    anchors.rightMargin: 62
                    anchors.bottom: parent.bottom
                    color: Theme.dim
                    text: "Best"
                }
                Lbl {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.bottom: parent.bottom
                    color: Theme.dim
                    text: "Int"
                }
            }
            Column {
                y: 20
                width: parent.width
                spacing: 2

                Repeater {
                    model: board.rows.length

                    Column {
                        id: entry

                        required property int index
                        readonly property var car: board.rows[index] ?? ({})

                        width: parent.width
                        spacing: 2

                        CarRow {
                            id: driver

                            objectName: "mfdStanding"
                            car: entry.car
                            height: 23

                            Data {
                                x: 28 - width
                                anchors.verticalCenter: parent.verticalCenter
                                color: driver.mine ? Theme.void_ : Theme.slate
                                text: driver.car.position ?? ""
                            }
                            Row {
                                readonly property int gained: driver.car.gained ?? 0
                                readonly property color ink: driver.mine ? Theme.void_ : gained > 0 ? Theme.gain : gained < 0 ? Theme.loss : Theme.dim

                                x: 34
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2

                                Trend {
                                    visible: parent.gained !== 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: 8
                                    up: parent.gained > 0
                                    colour: parent.ink
                                }
                                Data {
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: 10
                                    color: parent.ink
                                    text: parent.gained === 0 ? "–" : Math.abs(parent.gained)
                                }
                            }
                            Rectangle {
                                x: 64
                                anchors.verticalCenter: parent.verticalCenter
                                width: 3
                                height: 12
                                color: driver.mine ? Theme.void_ : driver.car.colour ?? "transparent"
                            }
                            Data {
                                x: 73
                                anchors.verticalCenter: parent.verticalCenter
                                color: driver.ink
                                text: driver.car.code ?? ""
                            }
                            CompoundGlyph {
                                x: 113
                                anchors.verticalCenter: parent.verticalCenter
                                width: 13
                                height: 13
                                compound: driver.car.compound ?? ""
                            }
                            Data {
                                x: 132
                                anchors.verticalCenter: parent.verticalCenter
                                size: 10
                                color: driver.mine ? Theme.void_ : Theme.slate
                                text: driver.car.stops ?? ""
                            }
                            Data {
                                anchors.right: parent.right
                                anchors.rightMargin: 62
                                anchors.verticalCenter: parent.verticalCenter
                                color: driver.mine ? Theme.void_ : driver.car.fastest ? Theme.best : Theme.fog
                                text: driver.car.best ?? ""
                            }
                            Data {
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                color: driver.ink
                                text: driver.car.gap ?? ""
                            }
                        }
                        Rectangle {
                            visible: entry.index === 0 && board.sheet.broken === true
                            x: 8
                            width: parent.width - 16
                            height: 1
                            color: Theme.line
                        }
                    }
                }
            }
            Foot {
                anchors.bottom: parent.bottom

                Row {
                    visible: (board.sheet.fastest ?? "") !== ""
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: fastestWord.implicitWidth + 12
                        height: 16
                        color: Theme.best

                        UiText {
                            id: fastestWord

                            anchors.centerIn: parent
                            role: "chipText"
                            size: 9
                            lineHeightFactor: 1
                            text: "Fastest"
                        }
                    }
                    Data {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 12
                        text: board.sheet.fastest ?? ""
                    }
                }
                Lbl {
                    objectName: "mfdRange"
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: board.sheet.range ?? ""
                }
            }
        }
    }
    // Practice: the driver's own laps, newest first, with the sectors
    Component {
        id: lapsSheet

        Item {
            id: sheet

            readonly property var laps: mfd.model.laps

            Nothing {
                visible: sheet.laps.rows.length === 0
                text: "No laps yet"
            }
            Column {
                width: parent.width
                spacing: 2

                Repeater {
                    model: sheet.laps.rows

                    Rectangle {
                        id: lap

                        required property var modelData

                        objectName: "mfdLap"
                        width: sheet.width
                        height: 23
                        color: Theme.white(0.03)
                        opacity: modelData.valid ? 1 : 0.8

                        component Part: Data {
                            anchors.verticalCenter: parent.verticalCenter
                            font.strikeout: !lap.modelData.valid
                            color: Theme.slate
                        }

                        Part {
                            anchors.right: parent.left
                            anchors.rightMargin: -28
                            text: lap.modelData.lap
                        }
                        Part {
                            x: 36
                            color: !lap.modelData.valid ? Theme.loss : lap.modelData.best ? Theme.best : Theme.chalk
                            text: lap.modelData.time
                        }
                        Repeater {
                            model: 3

                            Part {
                                required property int index

                                anchors.right: parent.right
                                anchors.rightMargin: 8 + (2 - index) * 56
                                color: lap.modelData.bestSectors[index] ? Theme.best : Theme.slate
                                text: lap.modelData.sectors[index]
                            }
                        }
                    }
                }
            }
            Foot {
                visible: sheet.laps.rows.length > 0
                anchors.bottom: parent.bottom

                Data {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    text: sheet.laps.best
                }
                Lbl {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheet.laps.count
                }
            }
        }
    }
    // The four tyres round the car
    Component {
        id: tyresSheet

        Item {
            id: tyres

            readonly property var now: mfd.model.tyres

            Item {
                id: heading

                width: parent.width
                height: 14

                Lbl {
                    x: 4
                    width: legend.x - x - 8
                    anchors.bottom: parent.bottom
                    elide: Text.ElideRight
                    color: Theme.dim
                    text: tyres.now.window ?? ""
                }
                Row {
                    id: legend

                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.bottom: parent.bottom
                    spacing: 8

                    Lbl {
                        color: Theme.cold
                        text: "Cold"
                    }
                    Lbl {
                        color: Theme.ideal
                        text: "In"
                    }
                    Lbl {
                        color: Theme.hot
                        text: "Hot"
                    }
                }
            }
            Repeater {
                model: 4

                Tyre {
                    required property int index

                    x: index % 2 * (width + 52)
                    y: 20 + Math.floor(index / 2) * (height + 4)
                    width: (tyres.width - 52) / 2
                    height: 68
                    mirrored: index % 2 === 1
                    now: (tyres.now.corners ?? [])[index] ?? ({})
                }
            }
            CarFromAbove {
                // (its wheels are the cards round it)
                width: 44
                height: 132
                open: mfd.hud.openCar
                x: (parent.width - width) / 2
                y: 20 + (140 - height) / 2
            }
            Foot {
                anchors.bottom: parent.bottom

                Data {
                    objectName: "mfdHeat"
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: tyres.now.tooHot ? Theme.caution : Theme.gain
                    text: tyres.now.heat ?? ""
                }
                Data {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: Theme.fog
                    text: tyres.now.treadLeft ?? ""
                }
            }
        }
    }
    // The battery in one line, what the lap's rules leave, its mode and use, and the fuel
    Component {
        id: energySheet

        Item {
            id: power

            readonly property var now: mfd.model.energy

            Column {
                width: parent.width
                spacing: 6

                Rectangle {
                    visible: power.now.battery === true
                    width: parent.width
                    height: 36
                    color: Theme.white(0.03)

                    Lbl {
                        id: batteryWord

                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Battery"
                    }
                    Rectangle {
                        anchors.left: batteryWord.right
                        anchors.leftMargin: 10
                        anchors.right: percent.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        height: 6
                        color: Theme.white(0.1)

                        Rectangle {
                            width: parent.width * (power.now.share ?? 0)
                            height: parent.height
                            color: Theme.info
                        }
                    }
                    Data {
                        id: percent

                        objectName: "mfdCharge"
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 52
                        horizontalAlignment: Text.AlignRight
                        size: 20
                        lineHeightFactor: 1
                        color: Theme.info
                        text: (power.now.charge ?? 0) + "%"
                    }
                }
                Row {
                    visible: power.now.battery === true && ((power.now.toGive ?? "") !== "" || (power.now.toCharge ?? "") !== "")
                    width: parent.width
                    spacing: 4

                    Box {
                        visible: (power.now.toGive ?? "") !== ""
                        width: (power.now.toCharge ?? "") !== "" ? (parent.width - 4) / 2 : parent.width
                        title: "Deploy left"
                        value: power.now.toGive ?? ""
                        big: true
                        ink: power.now.noneToGive ? Theme.caution : Theme.info
                    }
                    Box {
                        visible: (power.now.toCharge ?? "") !== ""
                        width: (parent.width - 4) / 2
                        title: "Recharge left"
                        value: power.now.toCharge ?? ""
                        unit: power.now.chargeLimit ?? ""
                        big: true
                        ink: power.now.noneToCharge ? Theme.slate : Theme.gain
                    }
                }
                Row {
                    visible: power.now.battery === true
                    width: parent.width
                    spacing: 4

                    Box {
                        width: (parent.width - 4) / 2
                        title: "Mode"
                        value: power.now.mode ?? ""
                        more: "set on Car tab"
                    }
                    Box {
                        width: (parent.width - 4) / 2
                        title: "Per lap"
                        value: power.now.perLap ?? ""
                        ink: power.now.drains ? Theme.chalk : Theme.gain
                        more: power.now.outlook ?? ""
                        moreInk: power.now.runsFlat ? Theme.caution : Theme.dim
                    }
                }
                Row {
                    visible: power.now.burns === true
                    width: parent.width
                    spacing: 4

                    Box {
                        width: (parent.width - 4) / 2
                        title: "Fuel"
                        value: power.now.fuel ?? ""
                        more: power.now.fuelLaps ?? ""
                    }
                    Box {
                        width: (parent.width - 4) / 2
                        title: "Fuel / lap"
                        value: power.now.fuelPerLap ?? ""
                        more: power.now.target ?? ""
                    }
                }
            }
            Foot {
                anchors.bottom: parent.bottom

                Data {
                    objectName: "mfdEnergyFoot"
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: power.now.tone === "caution" ? Theme.caution : power.now.tone === "good" ? Theme.gain : Theme.fog
                    text: power.now.foot ?? ""
                }
                Data {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12
                    color: Theme.fog
                    text: power.now.advice ?? ""
                }
            }
        }
    }
    component Box: Rectangle {
        id: box

        property string title: ""
        property string value: ""
        property string unit: ""
        property string more: ""
        property bool big: false
        property color ink: Theme.chalk
        property color moreInk: Theme.dim

        height: words.height + 12
        color: Theme.white(0.03)

        Column {
            id: words

            x: 10
            y: 6
            width: parent.width - 20
            spacing: 4

            Lbl { text: box.title }
            Row {
                spacing: 4

                Data {
                    id: number

                    size: box.big ? 15 : 14
                    lineHeightFactor: 1
                    color: box.ink
                    text: box.value
                }
                Data {
                    visible: box.unit !== ""
                    anchors.baseline: number.baseline
                    size: 10
                    lineHeightFactor: 1
                    color: Theme.slate
                    text: box.unit
                }
            }
            Data {
                visible: !box.big
                width: parent.width
                elide: Text.ElideRight
                size: 10
                color: box.moreInk
                text: box.more
            }
        }
    }
    component Side: Data {
        property bool mirrored: false

        anchors.right: mirrored ? parent.right : undefined
        size: 10
        lineHeightFactor: 1
        color: Theme.slate
    }
    component Tyre: Rectangle {
        id: tyre

        property bool mirrored: false
        property var now: ({})

        color: Theme.white(0.03)

        // Its tread from above: each strip as high as the tread left, in its heat
        Rectangle {
            id: tread

            x: tyre.mirrored ? tyre.width - width - 6 : 6
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 60
            color: "transparent"
            border.width: 2.5
            border.color: tyre.now.edge ?? Theme.titanium

            Row {
                x: 5.5
                y: 5.5
                spacing: 2

                Repeater {
                    model: 3

                    Rectangle {
                        required property int index

                        width: (tread.width - 11 - 4) / 3
                        height: tread.height - 11
                        color: Theme.carbon

                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: parent.height * (tyre.now.treadFill ?? 0)
                            color: (tyre.now.bands ?? [])[parent.index] ?? "transparent"
                        }
                    }
                }
            }
            Rectangle {
                visible: (tyre.now.flatSpot ?? -1) >= 0
                x: -0.5
                width: tread.width + 1
                y: 2.5 + (tread.height - 5) * 0.38
                height: 3
                color: Theme.loss
                opacity: tyre.now.flatSpot ?? 0
            }
        }
        Column {
            x: tyre.mirrored ? tread.x - 6 - width : 38
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Side {
                mirrored: tyre.mirrored
                size: 20
                color: tyre.now.temperatureColour ?? Theme.chalk
                text: tyre.now.temperature ?? ""
            }
            Row {
                anchors.right: tyre.mirrored ? parent.right : undefined
                spacing: 4

                Data {
                    size: 10
                    lineHeightFactor: 1
                    color: Theme.fog
                    text: tyre.now.pressure ?? ""
                }
                Data {
                    size: 10
                    lineHeightFactor: 1
                    color: ({ ideal: Theme.ideal, caution: Theme.caution, loss: Theme.loss })[tyre.now.deltaTone] ?? Theme.slate
                    text: tyre.now.pressureDelta ?? ""
                }
            }
            Side {
                mirrored: tyre.mirrored
                text: tyre.now.tread ?? ""
            }
            Side {
                mirrored: tyre.mirrored
                text: tyre.now.brakes ?? ""
            }
            Rectangle {
                visible: (tyre.now.worst ?? "") !== ""
                anchors.right: tyre.mirrored ? parent.right : undefined
                width: worst.implicitWidth + 8
                height: 12
                color: ({ grain: Theme.caution, blister: Theme.loss, flat: Theme.loss })[tyre.now.worst] ?? Theme.slate

                UiText {
                    id: worst

                    anchors.centerIn: parent
                    role: "chipText"
                    size: 8
                    lineHeightFactor: 1
                    color: Theme.void_
                    text: ({ grain: "Grain", blister: "Blister", flat: "Flat", dirt: "Dirt" })[tyre.now.worst] ?? ""
                }
            }
        }
    }
}
