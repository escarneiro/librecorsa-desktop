import QtQuick
import LibreCorsa.Native
import "../ui"

// The composed example (the web kit's SettingsDemo): a settings screen built only from the parts above, categories on
// the left, tabs, cards of rows. Simple hides the advanced rows behind a More row in each card. Its own navigation is
// live while the focus is inside it: back goes to the categories, Q / E (LB / RB) switch tabs.
KitGroup {
    id: group

    title: "A settings screen"
    caption: "Built only from the parts above: categories on the left, tabs, cards of rows. Simple hides the advanced rows behind a More row in each card. Click into it, then use the arrow keys, Enter, Q / E and Esc, or a controller."

    readonly property var pct: v => `${v}%`
    readonly property var deg: v => `${v}°`

    readonly property var categories: [
        {
            id: "display", label: "Display", icon: "lucide/monitor",
            tabs: [
                {
                    id: "graphics", label: "Graphics",
                    cards: [
                        {
                            title: "Quality",
                            rows: [
                                { kind: "segmented", id: "quality", label: "Graphics quality", hint: "Low drops shadows and bloom, for laptops and phones", def: "high",
                                  options: [{ id: "low", label: "Low" }, { id: "medium", label: "Medium" }, { id: "high", label: "High" }] },
                                { kind: "slider", id: "renderScale", label: "Render resolution", hint: "Lower is faster", def: 100, min: 50, max: 150, step: 5, format: pct },
                                { kind: "segmented", id: "shadows", label: "Shadow detail", advanced: true, def: "medium",
                                  options: [{ id: "off", label: "Off" }, { id: "low", label: "Low" }, { id: "medium", label: "Medium" }, { id: "high", label: "High" }] },
                                { kind: "select", id: "aa", label: "Anti-aliasing", hint: "Smooths jagged edges on kerbs and fences", advanced: true, def: "smaa",
                                  options: [{ id: "off", label: "Off" }, { id: "fxaa", label: "FXAA", detail: "Fastest, a little soft" },
                                            { id: "smaa", label: "SMAA", detail: "Sharp, light on the GPU" }, { id: "msaa", label: "MSAA 4x", detail: "Sharpest, heavy" }] }
                            ]
                        },
                        {
                            title: "Performance",
                            rows: [
                                { kind: "select", id: "fpsCap", label: "Frame rate limit", def: "display",
                                  options: [{ id: "display", label: "Match the display" }, { id: "60", label: "60 fps" }, { id: "90", label: "90 fps" },
                                            { id: "120", label: "120 fps" }, { id: "144", label: "144 fps" }, { id: "none", label: "No limit", detail: "Runs the GPU flat out" }] },
                                { kind: "stepper", id: "detailCars", label: "Cars drawn in full detail", hint: "Cars further back use a lighter model", def: 8, min: 2, max: 24 },
                                { kind: "toggle", id: "showFps", label: "Show frame rate", hint: "In the top-right corner, over the HUD", def: false }
                            ]
                        },
                        {
                            title: "View",
                            rows: [
                                { kind: "slider", id: "fov", label: "Field of view", hint: "For every car; each car keeps its own offset", def: 75, min: 40, max: 110, step: 1, format: deg },
                                { kind: "toggle", id: "driverBody", label: "Driver body", hint: "Arms on the wheel and a body in the seat, in cars that have them", def: true },
                                { kind: "segmented", id: "headMove", label: "Cockpit head movement", advanced: true, def: "natural",
                                  options: [{ id: "natural", label: "Natural" }, { id: "locked", label: "Locked" }] }
                            ]
                        }
                    ]
                },
                {
                    id: "hud", label: "HUD",
                    cards: [
                        {
                            title: "Layout",
                            rows: [
                                { kind: "select", id: "hudStyle", label: "HUD style", def: "blade",
                                  options: [{ id: "blade", label: "Blade", detail: "One low instrument, the rest out of the way" }, { id: "phone", label: "Phone", detail: "Clear of the touch pads" }] },
                                { kind: "slider", id: "hudScale", label: "HUD size", hint: "Each corner group scales about its own corner", def: 100, min: 75, max: 150, step: 5, format: pct },
                                { kind: "segmented", id: "units", label: "Units", def: "metric", options: [{ id: "metric", label: "km/h" }, { id: "imperial", label: "mph" }] }
                            ]
                        },
                        {
                            title: "Widgets",
                            rows: [
                                { kind: "toggle", id: "radar", label: "Proximity radar", hint: "Fades in when a car is alongside or within 25 m", def: true },
                                { kind: "toggle", id: "deltaBar", label: "Delta bar", hint: "Live gap ribbon at the top, green while you gain on your best", def: true },
                                { kind: "toggle", id: "inputTrace", label: "Input trace", hint: "Rolling throttle, brake and steering trace", def: false },
                                { kind: "toggle", id: "lapSummary", label: "Lap summary card", hint: "Sectors, corner speeds and theoretical best after each lap", def: true },
                                { kind: "toggle", id: "splitGaps", label: "Race split gaps", hint: "Time to the cars ahead and behind at the same point", def: true, advanced: true }
                            ]
                        },
                        {
                            title: "Timing",
                            rows: [
                                { kind: "segmented", id: "towerGaps", label: "Timing tower", def: "interval", options: [{ id: "interval", label: "Interval" }, { id: "leader", label: "To leader" }] },
                                { kind: "segmented", id: "mapMode", label: "Circuit map", def: "full", options: [{ id: "full", label: "Full lap" }, { id: "local", label: "Zoomed" }] },
                                { kind: "toggle", id: "mfdFold", label: "Auto-fold the MFD", hint: "Folds to its status pill 3.5 s after the last D-pad press", def: true, advanced: true }
                            ]
                        }
                    ]
                },
                {
                    id: "camera", label: "Camera",
                    cards: [
                        {
                            title: "Camera",
                            rows: [
                                { kind: "select", id: "startCam", label: "Starting camera", def: "cockpit",
                                  options: [{ id: "cockpit", label: "Cockpit" }, { id: "bonnet", label: "Bonnet" }, { id: "chase", label: "Chase" },
                                            { id: "far", label: "Chase far" }, { id: "tv", label: "TV cameras" }] },
                                { kind: "slider", id: "chaseDist", label: "Chase distance", def: 6, min: 3, max: 10, step: 0.5, format: v => `${v.toFixed(1)} m` },
                                { kind: "toggle", id: "shake", label: "Camera shake", hint: "Kerbs and bumps move the view", def: true }
                            ]
                        }
                    ]
                }
            ]
        },
        {
            id: "controls", label: "Controls", icon: "lucide/gamepad-2",
            tabs: [
                {
                    id: "wheel", label: "Wheel",
                    cards: [
                        {
                            title: "Force feedback",
                            rows: [
                                { kind: "slider", id: "ffb", label: "Force feedback strength", hint: "100% is the car's own weight at the rim", def: 100, min: 0, max: 150, step: 5, format: pct },
                                { kind: "slider", id: "minForce", label: "Minimum force", hint: "Lifts small forces over the wheel's dead spot", def: 5, min: 0, max: 20, step: 1, format: pct, advanced: true },
                                { kind: "slider", id: "damping", label: "Damping", def: 30, min: 0, max: 100, step: 5, format: pct, advanced: true },
                                { kind: "toggle", id: "kerbVib", label: "Kerb vibration", def: true },
                                { kind: "toggle", id: "slipVib", label: "Slip vibration", hint: "A buzz as the front tyres run out of grip", def: false }
                            ]
                        },
                        {
                            title: "Steering",
                            rows: [
                                { kind: "slider", id: "rotation", label: "Steering rotation", hint: "Match the setting in your wheel's own software", def: 540, min: 180, max: 1080, step: 10, format: deg },
                                { kind: "stepper", id: "smoothing", label: "Steering smoothing", hint: "Frames averaged; more is smoother and later", def: 2, min: 0, max: 8, advanced: true }
                            ]
                        }
                    ]
                },
                {
                    id: "controller", label: "Controller",
                    cards: [
                        {
                            title: "Sticks",
                            rows: [
                                { kind: "slider", id: "innerDz", label: "Inner dead zone", def: 8, min: 0, max: 30, step: 1, format: pct },
                                { kind: "slider", id: "outerDz", label: "Outer dead zone", def: 4, min: 0, max: 30, step: 1, format: pct, advanced: true },
                                { kind: "slider", id: "linearity", label: "Stick linearity", hint: "Above 1 is gentler near the centre", def: 1.4, min: 0.5, max: 3, step: 0.1, format: v => v.toFixed(1), advanced: true }
                            ]
                        },
                        {
                            title: "Rumble",
                            rows: [
                                { kind: "toggle", id: "rumble", label: "Gamepad rumble", def: true },
                                { kind: "toggle", id: "trigRumble", label: "Impulse-trigger rumble", hint: "Xbox controllers", def: true, needs: { id: "rumble", reason: "Turn on Gamepad rumble first" } }
                            ]
                        }
                    ]
                },
                {
                    id: "keyboard", label: "Keyboard",
                    cards: [
                        {
                            title: "Keyboard feel",
                            rows: [
                                { kind: "slider", id: "steerSpeed", label: "Steering speed", hint: "How fast the wheel turns while a key is held", def: 50, min: 10, max: 100, step: 5, format: pct },
                                { kind: "slider", id: "steerReturn", label: "Steering return", hint: "How fast it centres when you let go", def: 60, min: 10, max: 100, step: 5, format: pct }
                            ]
                        },
                        {
                            title: "Key bindings",
                            rows: [{ kind: "resetBindings", id: "resetBindings", label: "Reset key bindings", hint: "Puts every key back to the original layout" }]
                        }
                    ]
                }
            ]
        },
        {
            id: "audio", label: "Audio", icon: "lucide/volume-2",
            tabs: [
                {
                    id: "mix", label: "Mix",
                    cards: [
                        {
                            title: "Volume",
                            rows: [
                                { kind: "slider", id: "master", label: "Master volume", def: 80, min: 0, max: 100, step: 5, format: pct },
                                { kind: "slider", id: "engine", label: "Engine sound", def: 70, min: 0, max: 100, step: 5, format: pct },
                                { kind: "slider", id: "tyres", label: "Tyre sound", def: 60, min: 0, max: 100, step: 5, format: pct, advanced: true },
                                { kind: "toggle", id: "muteBg", label: "Mute in the background", hint: "When the game's tab or window is not in front", def: true }
                            ]
                        }
                    ]
                }
            ]
        },
        {
            id: "access", label: "Accessibility", icon: "lucide/accessibility",
            tabs: [
                {
                    id: "vision", label: "Vision",
                    cards: [
                        {
                            title: "Colour and motion",
                            rows: [
                                { kind: "select", id: "palette", label: "Colour-blind palette", hint: "Swaps gain and loss, and hot and cold, never the volt cursor", def: "off",
                                  options: [{ id: "off", label: "Off" }, { id: "deut", label: "Deuteranopia" }, { id: "prot", label: "Protanopia" }, { id: "trit", label: "Tritanopia" }] },
                                { kind: "segmented", id: "motion", label: "Reduce motion", def: "system",
                                  options: [{ id: "system", label: "System" }, { id: "on", label: "On" }, { id: "off", label: "Off" }] }
                            ]
                        }
                    ]
                }
            ]
        }
    ]

    function rowsOf(c) {
        // QML's JavaScript has no flatMap
        const rows = [];
        for (const t of c.tabs)
            for (const k of t.cards)
                rows.push(...k.rows);
        return rows;
    }
    function isChanged(r) {
        return r.def !== undefined && values[r.id] !== r.def;
    }
    function changedIn(c) {
        return rowsOf(c).filter(isChanged).length;
    }
    function defaultText(r) {
        switch (r.kind) {
        case "toggle":
            return r.def ? "on" : "off";
        case "slider":
            return r.format(r.def);
        case "stepper":
            return r.format ? r.format(r.def) : String(r.def);
        case "segmented":
        case "select": {
            const o = r.options.find(o => o.id === r.def);
            return o ? o.label : r.def;
        }
        default:
            return "";
        }
    }
    function set(id, v) {
        const next = Object.assign({}, values);
        next[id] = v;
        values = next;
    }

    /// A first look with a few settings already moved, as a player's would be
    property var values: {
        const all = {};
        for (const c of categories)
            for (const r of rowsOf(c))
                if (r.def !== undefined)
                    all[r.id] = r.def;
        return Object.assign(all, { renderScale: 85, ffb: 120, inputTrace: true, rumble: false });
    }
    property string detail: "simple"
    property string categoryId: categories[0].id
    property var tabByCategory: ({})

    readonly property var category: categories.find(c => c.id === categoryId) || categories[0]
    readonly property string tabId: tabByCategory[category.id] || category.tabs[0].id
    readonly property var tab: category.tabs.find(t => t.id === tabId) || category.tabs[0]
    readonly property int changedTotal: {
        values;
        return categories.reduce((n, c) => n + changedIn(c), 0);
    }

    function setTab(id) {
        const next = Object.assign({}, tabByCategory);
        next[category.id] = id;
        tabByCategory = next;
    }
    /// Q / E (LB / RB): the next tab. A cursor on a row of the old tab moves to the new tab's first row
    function switchTab(dir) {
        const tabs = category.tabs;
        if (tabs.length < 2)
            return;
        const inCards = nav.focusInZone("settings-cards");
        const i = tabs.findIndex(t => t.id === tabId);
        setTab(tabs[(i + dir + tabs.length) % tabs.length].id);
        if (inCards)
            Qt.callLater(() => nav.focusZone("settings-cards"));
    }

    // One row per kind; `row` is its entry in the data, `first` the screen's entry
    component RowBase: SettingRow {
        property var row
        property bool first
        // Its loader bleeds into the card's padding in its place
        x: 0
        width: parent ? parent.width : implicitWidth
        readonly property bool blocked: row.needs ? group.values[row.needs.id] === false : false

        label: row.label
        hint: row.hint || ""
        disabled: blocked
        reason: blocked ? row.needs.reason : ""
        changed: group.isChanged(row)
        resettable: row.def !== undefined
        resetLabel: `Reset ${row.label.toLowerCase()} to ${group.defaultText(row)}`
        onReset: group.set(row.id, row.def)
    }
    component ToggleRow: RowBase {
        id: toggleRow

        Toggle {
            Nav.entry: toggleRow.first
            checked: group.values[toggleRow.row.id] === true
            onToggled: c => group.set(toggleRow.row.id, c)
        }
    }
    component SliderRow: RowBase {
        id: sliderRow

        Slider {
            Nav.entry: sliderRow.first
            value: Number(group.values[sliderRow.row.id])
            from: sliderRow.row.min
            to: sliderRow.row.max
            step: sliderRow.row.step
            format: sliderRow.row.format
            defaultValue: sliderRow.row.def
            onMoved: v => group.set(sliderRow.row.id, v)
        }
    }
    component SegmentedRow: RowBase {
        id: segmentedRow

        Segmented {
            Nav.entry: segmentedRow.first
            value: String(group.values[segmentedRow.row.id])
            options: segmentedRow.row.options
            onChosen: id => group.set(segmentedRow.row.id, id)
        }
    }
    component SelectRow: RowBase {
        id: selectRow

        Select {
            Nav.entry: selectRow.first
            value: String(group.values[selectRow.row.id])
            options: selectRow.row.options
            onChosen: id => group.set(selectRow.row.id, id)
        }
    }
    component StepperRow: RowBase {
        id: stepperRow

        Stepper {
            Nav.entry: stepperRow.first
            value: Number(group.values[stepperRow.row.id])
            from: stepperRow.row.min
            to: stepperRow.row.max
            format: stepperRow.row.format
            onMoved: v => group.set(stepperRow.row.id, v)
        }
    }
    component BindingsRow: SettingRow {
        id: bindingsRow

        property var row
        property bool first

        x: 0
        width: parent ? parent.width : implicitWidth
        label: row.label
        hint: row.hint || ""

        Button {
            Nav.entry: bindingsRow.first
            variant: "danger"
            size: "sm"
            icon: "lucide/key-round"
            text: "Reset"
            onClicked: confirm.open()
        }
    }
    // A row of the data, as its kind's row
    component AnyRow: Loader {
        id: any

        property var row
        property bool first

        // A row bleeds 8 px into its card's padding, so its label lines up with the card's title
        x: -8
        width: parent ? parent.width + 16 : 0
        sourceComponent: ({ toggle: toggleKind, slider: sliderKind, segmented: segmentedKind, select: selectKind, stepper: stepperKind,
                            resetBindings: bindingsKind })[row.kind]
        onLoaded: {
            item.row = Qt.binding(() => any.row);
            item.first = Qt.binding(() => any.first);
        }
    }
    Component {
        id: toggleKind

        ToggleRow {}
    }
    Component {
        id: sliderKind

        SliderRow {}
    }
    Component {
        id: segmentedKind

        SegmentedRow {}
    }
    Component {
        id: selectKind

        SelectRow {}
    }
    Component {
        id: stepperKind

        StepperRow {}
    }
    Component {
        id: bindingsKind

        BindingsRow {}
    }

    KitScene {
        width: parent.width
        padding: 33

        FocusScope {
            id: screen

            width: parent.width
            height: sheet.height

            FocusNav {
                id: nav

                root: screen
                enabled: screen.activeFocus
                autoFocus: false
                onBack: {
                    if (!focusInZone("settings-nav"))
                        focusZone("settings-nav");
                }
                onPreviousTab: group.switchTab(-1)
                onNextTab: group.switchTab(1)
                // Between the tab strip and the cards the nearest-box search would drift sideways (the strip sits
                // left, the controls right): up from the top row goes to the strip, down from the strip to the pane
                moveHandler: dir => {
                    if (group.category.tabs.length < 2)
                        return false;
                    if (dir === "down" && nav.focusInZone("settings-tabs"))
                        return nav.focusZone("settings-cards");
                    if (dir !== "up" || !nav.focusInZone("settings-cards") || nav.partsAbove("settings-cards"))
                        return false;
                    return nav.focusZone("settings-tabs");
                }
            }

            Sheet {
                id: sheet

                width: parent.width
                padding: 24

                Column {
                    width: parent.width
                    spacing: 20

                    Item {
                        width: parent.width
                        height: Math.max(heading.height, shown.height)

                        Column {
                            id: heading

                            anchors.bottom: parent.bottom
                            spacing: 6

                            UiText {
                                role: "h2"
                                text: "Settings"
                            }
                            UiText {
                                role: "hint"
                                text: group.changedTotal === 0 ? "Everything is at the default"
                                    : `${group.changedTotal} ${group.changedTotal === 1 ? "setting" : "settings"} changed from the default`
                            }
                        }
                        Segmented {
                            id: shown

                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            size: "sm"
                            value: group.detail
                            options: [{ id: "simple", label: "Simple" }, { id: "advanced", label: "Advanced" }]
                            onChosen: id => group.detail = id
                        }
                    }

                    Row {
                        width: parent.width
                        spacing: 20

                        NavList {
                            width: 240
                            Nav.zone: "settings-nav"
                            paneZone: "settings-cards"
                            value: group.category.id
                            items: group.categories.map(c => ({ id: c.id, label: c.label, icon: c.icon, count: group.changedIn(c) }))
                            onChosen: id => group.categoryId = id
                        }

                        Column {
                            width: parent.width - 240 - 20
                            spacing: 16

                            Item {
                                width: Math.min(parent.width, 576)
                                height: tabs.height
                                visible: group.category.tabs.length > 1

                                Tabs {
                                    id: tabs

                                    Nav.zone: "settings-tabs"
                                    tabs: group.category.tabs.map(t => ({ id: t.id, label: t.label }))
                                    value: group.tab.id
                                    previousKey: "Q"
                                    nextKey: "E"
                                    onChosen: id => group.setTab(id)
                                }
                            }

                            Column {
                                width: parent.width
                                spacing: 12
                                Nav.zone: "settings-cards"

                                Repeater {
                                    model: group.tab.cards

                                    Card {
                                        id: card

                                        required property var modelData
                                        required property int index
                                        readonly property var changedRows: {
                                            group.values;
                                            return modelData.rows.filter(group.isChanged);
                                        }
                                        readonly property var advancedRows: modelData.rows.filter(r => r.advanced)

                                        width: parent.width
                                        title: modelData.title
                                        action: Button {
                                            variant: "ghost"
                                            size: "sm"
                                            icon: "lucide/rotate-ccw"
                                            text: "Reset"
                                            visible: card.changedRows.length > 0
                                            onClicked: {
                                                const next = Object.assign({}, group.values);
                                                for (const r of card.changedRows)
                                                    next[r.id] = r.def;
                                                group.values = next;
                                            }
                                        }

                                        Repeater {
                                            model: card.modelData.rows.filter(r => !r.advanced || group.detail === "advanced")

                                            AnyRow {
                                                required property var modelData

                                                row: modelData
                                                first: card.index === 0 && modelData.id === card.modelData.rows[0].id
                                            }
                                        }
                                        Disclosure {
                                            width: parent.width
                                            moreLabel: "More settings"
                                            lessLabel: "Fewer settings"
                                            count: card.advancedRows.length
                                            visible: group.detail === "simple" && card.advancedRows.length > 0

                                            Repeater {
                                                model: card.advancedRows

                                                AnyRow {
                                                    required property var modelData

                                                    row: modelData
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // The keys, on a hairline
                    Column {
                        width: parent.width
                        spacing: 16

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                        Flow {
                            width: parent.width
                            spacing: 22

                            Repeater {
                                model: [
                                    { keys: [{ arrow: "up" }, { arrow: "down" }], label: "Move" },
                                    { keys: [{ arrow: "left" }, { arrow: "right" }], label: "Change" },
                                    { keys: [{ text: "Q" }, { text: "E" }], label: "Switch tab" },
                                    { keys: [{ text: "Enter" }], label: "Select" },
                                    { keys: [{ text: "Esc" }], label: "Back" }
                                ]

                                Row {
                                    id: prompt

                                    required property var modelData

                                    spacing: 8

                                    Row {
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 4

                                        Repeater {
                                            model: prompt.modelData.keys

                                            KeyCap {
                                                required property var modelData

                                                text: modelData.text || ""
                                                arrow: modelData.arrow || ""
                                                textSize: 10
                                                sidePadding: 6
                                            }
                                        }
                                    }
                                    UiText {
                                        anchors.verticalCenter: parent.verticalCenter
                                        size: 13
                                        weight: 600
                                        color: Theme.fog
                                        text: prompt.modelData.label
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: confirm

        title: "Reset key bindings?"
        text: "Every key goes back to the original layout. The bindings you set for your controller and wheel stay."
        confirmLabel: "Reset bindings"
        icon: "lucide/key-round"
        onConfirmed: toasts.show("Key bindings are back to the original layout", "good")
    }
    ToastRegion {
        id: toasts

        // Over the whole window, as the web's fixed region
        parent: group.Window.contentItem
        anchors.fill: parent
        z: 1000
    }
}
