pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native
import "../hud/layouts.js" as Layouts
import "../ui"
import "rows.js" as Defs

// The one Settings screen, from the title menu and from pause (the web's SettingsScreen.tsx): categories on the left,
// the category's tabs and cards of rows on the right, Simple / Advanced in the header. Its rows are the web's own
// (rows.js, from tools/export-settings-rows.ts), with the settings this version has: each change is saved and takes
// effect at once, while driving too. B / Esc steps back one level (row, tab strip, categories, close), Q / E and
// LB / RB switch tabs, Y switches Simple and Advanced, Delete / X resets the row the cursor is on.
FocusScope {
    id: screen

    required property QtObject scene
    /// The force feedback's direction test (ForceTest)
    required property QtObject force

    signal closed

    readonly property var rows: Defs.rows
    readonly property var special: Defs.special
    readonly property var texts: Defs.texts
    readonly property var values: scene.settingValues
    readonly property var defaults: scene.settingDefaults
    readonly property string detail: values["ui.detail"] === "advanced" ? "advanced" : "simple"
    /// What each key and button does (ControlBindings)
    readonly property QtObject bindings: scene.bindings
    readonly property bool ffbOn: values["wheel.ffbEnabled"] === true

    /// Opens on a category (and tab), with the cursor on the categories
    /// The seat's panel is wanted, over the scene: this screen closes for it
    signal seatPanelAsked
    /// To move the HUD's groups, on the drive's own HUD
    signal layoutEditorAsked
    /// The driven car's own, from the driver's eye
    readonly property int carFieldOfView: Math.round(scene.carFieldOfView)

    function open(categoryId, tabId) {
        // Open already, the focus is on something of its own
        if (!visible)
            opener = Window.activeFocusItem;
        ghostFiles = scene.ghostFiles();
        // The one that drives; where that is the keys, the one in the hand
        const drives = bindings.devices.find(d => d.drives);
        device = values["desktop.activeDevice"] === "keyboard" ? "keyboard" : drives && drives.kind === "wheel" ? "wheel"
               : Navigation.pad || (drives && values["desktop.activeDevice"] === "controller") ? "controller" : "keyboard";
        screen.categoryId = categoryId || "driving";
        if (tabId)
            setTab(tabId);
        visible = true;
        forceActiveFocus();
        // At once when the list is there (it is, once the screen was made); else as soon as it is
        if (!nav.focusZone("settings-nav"))
            Qt.callLater(() => nav.focusZone("settings-nav"));
    }
    function close() {
        bindings.cancel();
        visible = false;
        if (opener)
            opener.forceActiveFocus();
        opener = null;
        screen.closed();
    }
    /// Ghosts to choose from, as the screen opens
    property var ghostFiles: []
    /// Where the focus was: it goes back there on closing
    property Item opener: null

    // The rows the web's setup steps make for themselves, made here from their data
    function presetRow(device) {
        const group = device === "keyboard" ? "keyboardTuning" : "padTuning";
        return {
            id: device + "-preset", kind: "select", special: "preset", group: group, advanced: true,
            label: texts.steeringPreset.label,
            options: special.steeringPresets.map(p => ({ id: p.id, label: p.label, detail: p.detail }))
                .concat([{ id: "custom", label: texts.steeringPreset.options.custom, disabled: true }]),
            def: "balanced"
        };
    }
    readonly property var ownRows: ({
        "keyboard-preset": presetRow("keyboard"),
        "controller-preset": presetRow("controller"),
        rotation: { id: "rotation", kind: "rotation", key: "wheel.rotationDeg", label: texts.wheel.rotation, hint: texts.wheel.rotationHint, def: 1080 },
        customRotation: { id: "customRotation", kind: "slider", key: "wheel.rotationDeg", label: texts.wheel.customRotation,
                          hint: texts.wheel.customRotationHint, min: special.rotationMin, max: special.rotationMax, step: 1, def: 1080,
                          formatText: v => `${Math.round(v)}°` },
        // The desktop version's own (the web leaves it to the browser)
        windowMode: { id: "windowMode", kind: "segmented", key: "desktop.windowMode", label: "Window mode",
                      hint: "F11 or Alt+Enter switches it anywhere, while driving too", def: "windowed",
                      options: [{ id: "windowed", label: "Windowed" }, { id: "fullscreen", label: "Fullscreen" }] },
        // The desktop version's own, while physics V4 is being ported (milestone 14)
        physics: { id: "physics", kind: "segmented", key: "desktop.physics", label: "Physics",
                   hint: "V4 is upstream's newer physics, still being ported; from the next drive. Laps on it aren't kept yet",
                   def: "v3", options: [{ id: "v3", label: "V3" }, { id: "v4", label: "V4 (trial)" }] },
        // The web's three, which there say only what its pages speak of; here the choice drives
        activeDevice: { id: "activeDevice", kind: "tiles", key: "desktop.activeDevice", label: "Drive with", def: "auto", columns: 2, options: [
            { id: "auto", label: "Automatic", icon: "controls", detail: "The wheel when one is plugged in, else the controller" },
            { id: "keyboard", label: "Keyboard", icon: "keyboard", detail: "Keys only; a controller still works the menus" },
            { id: "controller", label: "Controller", icon: "controller", detail: "Even with a wheel plugged in, which then gets no force" },
            { id: "wheel", label: "Wheel", icon: "wheel", detail: "The controller takes over only while no wheel is plugged in" }] },
        driverName: { id: "driverName", kind: "text", key: "profile.name", label: "Driver name", longest: 16,
                      hint: "What the others see in a room, up to 16 characters", def: "Driver" },
        roomServer: { id: "roomServer", kind: "text", key: "desktop.roomServer", label: "Room server", longest: 256, wide: true,
                      hint: "Where rooms are opened and found; everyone in a room needs the same one", def: "wss://librecorsa.org/api" },
        // What the content server offers (C.6): listed in the browsers and fetched for the career
        contentDownloads: { id: "contentDownloads", kind: "toggle", key: "desktop.downloads", label: "Downloads",
                            hint: "Cars and circuits from the content server, in the browsers and the career", def: true },
        contentServer: { id: "contentServer", kind: "text", key: "desktop.contentServer", label: "Content server", longest: 256, wide: true,
                         hint: "Where cars and circuits are downloaded from; only what LibreCorsa Desktop's key signed is taken",
                         def: "https://librecorsa-content.edercarneiru1.workers.dev" },
        // The web's Profile pane: its port row (the pane's own, not among the exported rows), typed as a whole number
        telemetryPort: { id: "telemetryPort", kind: "text", key: "wheel.telemetryPort", label: "UDP port", port: true,
                         advanced: true, def: 20790 },
        // The web's profile card
        driverCode: { id: "driverCode", kind: "text", key: "profile.code", label: texts.profile.code,
                      hint: "Three letters, in the order, the results and on the circuit map", def: "DRV" },
        driverColour: { id: "driverColour", kind: "colour", key: "profile.color", label: texts.profile.colour, def: "#E10600",
                        options: ["#E10600", "#00D2BE", "#FF8700", "#0600EF", "#006F62", "#2B4562", "#B6BABD", "#CCFF00"].map((c, i) => ({
                            id: c, label: texts.profile.colours[["red", "teal", "orange", "blue", "racingGreen", "navy", "silver", "lime"][i]] })) },
        // Kept as the opposite
        musicOn: { id: "musicOn", kind: "toggle", key: "audio.musicMuted", special: "musicOn", label: texts.audio.music, def: true },
        nextTrack: { id: "nextTrack", kind: "action", label: "Now playing", action: "Skip track" },
        // As a list, for the pause; as pictures under Display
        hudLayout: { id: "hudLayout", kind: "select", key: "hud.preset", special: "hudLayout", label: "HUD layout", def: "blade",
                     options: Layouts.layouts },
        editLayout: { id: "editLayout", kind: "action", label: "Edit layout", action: "Edit",
                      hint: "Move, resize and hide the HUD's groups, for each layout" },
        // The web takes one from its lap times' page
        ghostLap: { id: "ghostLap", kind: "select", special: "ghostLap", label: "Ghost's lap", def: "",
                    hint: "Your best, or a ghost file of this circuit in Downloads, Documents or on the desktop",
                    options: [{ id: "", label: "Your best lap" }].concat(ghostFiles) },
        autopilot: { id: "autopilot", kind: "toggle", special: "autopilot", label: "Autopilot", def: false },
        adjustSeat: { id: "adjustSeat", kind: "action", label: texts.display.camera.adjustSeat, action: texts.display.camera.adjust },
        // With their keys, as in the web's page; in the pause they are its two buttons
        freeCamera: { id: "freeCamera", kind: "action", label: texts.display.camera.freeCamera },
        tvCamera: { id: "tvCamera", kind: "action", label: texts.display.camera.tvCamera },
        resetSeats: { id: "resetSeats", kind: "action", label: texts.display.camera.resetSeats, danger: true,
                      action: texts.display.camera.resetSeatsButton },
        // A car's own strength, from the force's meter in the HUD (the web lists every such car)
        carForce: { id: "carForce", kind: "action", label: texts.carForce.label, action: texts.carForce.useGlobal },
        carForces: { id: "carForces", kind: "action", label: texts.carForce.clearAllLabel, action: texts.carForce.clearAll },
        testDirection: { id: "testDirection", kind: "test", label: texts.forces.testDirection, hint: texts.forces.testDirectionHint }
    })
    /// What holds the seat's panel open in a text of the web's
    function seatKeysIn(text) {
        const button = texts.padButtonNames[Navigation.family][bindings.padButtons.camera] || texts.padButtonLabels[bindings.padButtons.camera];
        return text.replace("{key}", bindings.keys.camera[0] || "the camera key").replace("{button}", button || "the camera button");
    }
    /// What a row's button says
    function actionOf(row) {
        if (row.id === "freeCamera")
            return scene.seat === "free" ? "Exit free cam" : "Fly";
        if (row.id === "tvCamera")
            return scene.seat === "tv_side" ? "Exit TV" : "Watch";
        return row.action || "";
    }
    /// A row's button
    function act(row) {
        if (row.id === "adjustSeat")
            seatPanelAsked();
        else if (row.id === "editLayout")
            layoutEditorAsked();
        else if (row.id === "freeCamera" || row.id === "tvCamera") {
            // To be seen at once
            const free = row.id === "freeCamera";
            close();
            if (free)
                scene.toggleFreeCamera();
            else
                scene.toggleTvCamera();
            scene.paused = false;
        } else if (row.id === "nextTrack")
            scene.music.next();
        else if (row.id === "resetSeats")
            resetSeats.open();
        else if (row.id === "carForce")
            scene.clearCarForce();
        else if (row.id === "carForces")
            scene.clearCarForces();
    }
    /// A row of the force that the chosen car has its own value for: its name there, or ""
    function carForceKey(row) {
        const key = row.id === "ffbGain" ? "gain" : row.id === "ffbMinForce" ? "minForce" : "";
        return key !== "" && scene.carForce[key] !== undefined ? key : "";
    }
    function percent(share) {
        return Math.round(share * 100) + "%";
    }
    readonly property var emptyRow: ({ id: "", kind: "", label: "", options: [], min: 0, max: 1, step: 1, labels: [] })
    function rowOf(id) {
        return ownRows[id] || rows[id];
    }

    // What the screen shows, as the web's panes lay the rows out (with the rows this version has)
    /// What a driver changes in a drive's pause, each card a step from its whole page (the web's QuickSettings.tsx)
    readonly property var quick: ({
        id: "quick", label: "Quick settings", icon: "settings", tabs: [{ id: "main", label: "Quick settings", cards: [
            { title: texts.screen.tabs.display.camera, link: ["display", "camera"], rows: ["camera", "freeCamera", "tvCamera", "cockpitFovDeg"] },
            { title: "View", link: ["hud", "layout"], rows: ["virtualMirror", "racingLine", "hudLayout", "autopilot"] },
            quickInput,
            { title: texts.screen.categories.audio, link: ["audio", "main"],
              rows: ["volume", "muted"].concat(scene.music.available ? ["raceMusicOn", "raceMusic", "nextTrack"] : [], ["spotter"]) },
            { title: texts.screen.tabs.display.graphics, link: ["display", "graphics"], rows: ["quality", "windowMode"] }
        ] }]
    })
    /// Of what the car is driven with, as the screen opens: a change in between would take the cursor's row away
    property string device: "keyboard"
    readonly property var quickInput: device === "controller"
        ? { title: texts.screen.tabs.controls.controller, link: ["controls", "controller"], rows: ["padSensitivity"] }
        : device === "wheel" ? { title: texts.screen.tabs.controls.wheel, link: ["ffb", "main"], rows: ["ffbGain"] }
        : { title: texts.screen.tabs.controls.keyboard, link: ["controls", "keyboard"], rows: ["steerSensitivity"] }
    readonly property var categories: (scene.live ? [quick] : []).concat([
        { id: "driving", label: texts.screen.categories.driving, icon: "assists", tabs: [
            { id: "assists", label: texts.screen.tabs.driving.assists, cards: [
                { title: texts.driving.drivingAids, rows: ["assistLevel", "racingLine"],
                  // Opens under the racing line
                  more: { label: texts.driving.lineOptions, less: texts.driving.lineOptionsHide,
                          rows: ["racingLineShows", "racingLineFollowsGrip", "racingLineLength", "racingLineOpacity", "racingLineColour",
                              "racingLineShape", "racingLineWarning", "trackEdges", "trackEdgeColour"] },
                  after: ["ghost", "ghostLap", "pitGuide", "autoGearbox", "autoClutch", "autoOvertake", "gamepadAssist"] },
                { title: texts.driving.pedalHelp, rows: ["exitAssist", "brakeAssist"] },
                { title: texts.driving.onTrack, rows: ["realism", "practiceDamage", "physics"] }
            ] },
            { id: "steering", label: texts.screen.tabs.driving.steering, advancedOnly: texts.screen.steeringInAdvanced, cards: [
                { title: texts.driving.keyboardSteering, rows: ["keyboard-preset", "keyboard-selfSteerStrength", "keyboard-dampingStrength",
                    "keyboard-speedSensitivity", "keyboard-slipLimitMargin", "keyboard-maxSelfSteerAngleDeg", "pedalAssistStrength"] },
                { title: texts.driving.controllerSteering, rows: ["controller-preset", "controller-selfSteerStrength", "controller-dampingStrength",
                    "controller-speedSensitivity", "controller-slipLimitMargin", "controller-maxSelfSteerAngleDeg"] }
            ] }
        ] },
        { id: "controls", label: texts.screen.categories.controls, icon: "controls", tabs: [
            { id: "device", label: "Device", cards: [
                { title: "Active device", description: () => "Only this one steers and works the pedals, whatever else is plugged in. The keys always do too.",
                  rows: ["activeDevice"] },
                { title: "Connected devices", bindings: "devices", rows: [],
                  description: () => bindings.devices.length === 0 ? "Nothing yet. Plug in a controller or a wheel, or press a button to wake it." : "" }
            ] },
            { id: "keyboard", label: texts.screen.tabs.controls.keyboard, cards: [
                { title: texts.keyBindings.title, description: () => texts.keyBindings.description, bindings: "keys", rows: [] },
                { title: texts.keyboard.feel, rows: ["throttleRiseS", "brakeRiseS", "steerRiseS", "steerReturnS", "steerSensitivity", "halfThrottle", "halfBrake"] },
                { title: texts.fixedKeys.title, bindings: "fixed", advanced: true, rows: [] }
            ] },
            { id: "controller", label: texts.screen.tabs.controls.controller, cards: [
                { title: texts.steeringFeel.title, description: () => setAside("controller"), rows: ["padSensitivity", "steerStick"] },
                { title: texts.inputCheck.title, description: () => bindings.livePad.name === undefined ? texts.inputCheck.noController : "",
                  bindings: "check", rows: [] },
                { title: texts.padButtons.title, description: padDescription, bindings: "pad", rows: [] },
                { title: texts.freeLook.title, rows: ["freeLook", "freeLookRange", "freeLookInvertY"] },
                { title: texts.fineTuning.title, rows: ["steeringRate", "deadzone", "outerDeadzone", "linearity", "throttleGamma", "brakeGamma",
                    "stickPedalDeadzone"], extra: "curves" }
            ] },
            { id: "wheel", label: texts.screen.tabs.controls.wheel, cards: [
                { title: texts.wheel.title, description: wheelDescription, bindings: "rim", bindingsLast: true,
                  rows: ["wheelType"], after: ["rotation", "customRotation"] },
                { title: texts.pedals.title, bindings: "pedals", rows: ["wheelBrakeGamma"] },
                { title: texts.wheel.steeringFilters, rows: ["steerDeadzone", "steerSmoothingS"] },
                { title: texts.wheelButtons.title, description: () => texts.wheelButtons.description, bindings: "wheel", rows: [] }
            ] }
        ] },
        { id: "ffb", label: texts.screen.categories.ffb, icon: "forceFeedback", tabs: [
            { id: "main", label: texts.screen.tabs.ffb.main, cards: [
                { title: texts.forces.title, description: () => setAside("wheel"), rows: ["ffbEnabled", "ffbGain", "carForce", "carForces", "ffbInvert", "testDirection"] },
                // Off, the effects have nothing to say: they come back with the switch
                { title: texts.forces.effects, description: () => texts.forces.effectsDescription, shown: () => screen.ffbOn,
                  rows: ["ffbDamping", "ffbKerb", "ffbAbs", "ffbSlip", "ffbShift"] },
                { title: texts.forces.fineTuning, shown: () => screen.ffbOn,
                  rows: ["ffbCurve", "ffbMinForce", "ffbFilterS", "ffbDownforceComp", "ffbCollisionGuard"] }
            ] }
        ] },
        { id: "display", label: texts.screen.categories.display, icon: "display", tabs: [
            { id: "graphics", label: texts.screen.tabs.display.graphics, cards: [{ title: texts.display.graphics.title, rows: ["quality", "sharpLow", "renderScale", "sharpen", "fpsCap", "driverBody", "carMirrors", "roadDetailBlur", "maxVisibleCars"] }] },
            { id: "camera", label: texts.screen.tabs.display.camera, cards: [
                { title: texts.display.camera.title, rows: ["camera", "cockpitFovDeg", "headMovement", "helmetCam", "helmetCamStrength", "adjustSeat", "resetSeats", "freeCamera", "tvCamera"] },
                { title: texts.display.camera.speedTitle, description: () => texts.display.camera.speedDescription,
                  rows: ["speedFov", "speedVignette", "radialBlur", "cameraShake", "cameraFeelOutside"] }
            ] },
            { id: "interface", label: texts.screen.tabs.display.interface, cards: [
                { title: "Window", rows: ["windowMode"] },
                { title: texts.display.interface.units, rows: ["speedUnit", "temperatureUnit", "pressureUnit"] }
            ] }
        ] },
        // As upstream has it since 2026-12: a category of its own
        { id: "hud", label: texts.screen.tabs.display.hud, icon: "hud", tabs: [
            { id: "layout", label: "Layout", cards: [
                { title: "Size and position", rows: ["hudScale", "editLayout"] },
                { title: "Layout", bindings: "layouts", rows: [] }
            ] },
            { id: "instruments", label: "Instruments", cards: [
                { title: texts.display.hud.title, rows: ["virtualMirror", "radar", "showPlayerNames", "mapMode", "mfdAutoCollapse", "showFps"] },
                { title: "Timing and data", rows: ["deltaBar", "lapSummary", "towerGaps", "splitGaps", "inputTrace", "engineeringTelemetry"] },
                { title: texts.display.hud.gtLikeTitle, description: () => texts.display.hud.gtLikeDescription, shown: () => values["hud.preset"] === "touring",
                  rows: ["gtLike.order", "gtLike.timer", "gtLike.chimes", "gtLike.map", "gtLike.lapList", "gtLike.cluster", "gtLike.revCounter", "gtLike.pedals", "gtLike.tyres", "gtLike.tyrePressure", "gtLike.damage", "gtLike.aids", "gtLike.blindSpot", "gtLike.mfdRadar", "gtLike.overtake", "gtLike.countdown", "gtLike.countdownBeeps", "gtLike.pitPanel", "gtLike.session", "gtLike.brakeCue"] },
                { title: texts.display.gtSim.title, shown: () => values["hud.preset"] === "gt-sim",
                  rows: ["gtSim.timing", "gtSim.session", "gtSim.banner", "gtSim.relative", "gtSim.list", "gtSim.radar", "gtSim.radarSize", "gtSim.cluster", "gtSim.tyres", "gtSim.damage", "gtSim.pit"] },
                { title: texts.display.tinyPedal.title, description: () => texts.display.tinyPedal.description, shown: () => values["hud.preset"] === "tinypedal",
                  rows: ["tinyPedal.session", "tinyPedal.list", "tinyPedal.timing", "tinyPedal.deltabest", "tinyPedal.flag", "tinyPedal.gear", "tinyPedal.rpmLed", "tinyPedal.trailing", "tinyPedal.pedal", "tinyPedal.steeringWheel", "tinyPedal.onboard", "tinyPedal.fuel", "tinyPedal.tyreTemp", "tinyPedal.tyreWear", "tinyPedal.brakeTemp", "tinyPedal.trackMap", "tinyPedal.weather", "tinyPedal.radar", "tinyPedal.radarSize", "tinyPedal.damage"] },
                { title: texts.display.tinyPedal.extraTitle, description: () => texts.display.tinyPedal.extraDescription, shown: () => values["hud.preset"] === "tinypedal",
                  rows: ["tinyPedal.frictionCircle", "tinyPedal.tyrePressure", "tinyPedal.brakePressure", "tinyPedal.steeringMeter", "tinyPedal.wheelTelemetry", "tinyPedal.suspension", "tinyPedal.pitEstimate", "tinyPedal.navigation"] }
            ] },
            { id: "messages", label: "Race messages", cards: [
                { title: "Race messages", rows: ["noticeSize", "raceMessages", "raceEventCards"] },
                { title: "Race presentation", rows: ["preRaceShow", "gtLike.startCamera", "fullPodium"] }
            ] }
        ] },
        { id: "audio", label: texts.screen.categories.audio, icon: "audio", tabs: [
            { id: "main", label: texts.screen.tabs.audio.main, cards: [
                { title: texts.audio.sound, rows: ["volume", "kerbs", "spotterVolume", "muted"] },
                { title: texts.audio.interfaceSound, shown: () => UiSounds.available, rows: ["uiSound", "uiSoundSet", "uiSoundVolume"] },
                { title: texts.audio.music, shown: () => scene.music.available, extra: "music",
                  rows: ["musicOn", "menuMusic", "raceMusicOn", "raceMusic", "replayMusic"] },
                { title: texts.audio.cockpitCues, rows: ["shiftBeep", "spotter", "spotterVoice", "spotterRadio"] }
            ] }
        ] },
        { id: "profile", label: texts.screen.tabs.profile.driver, icon: "profile", tabs: [
            { id: "driver", label: texts.screen.tabs.profile.driver, cards: [{ title: texts.profile.title, rows: ["driverName", "driverCode", "driverColour"] },
                { title: "Online", shown: () => scene.room.possible, rows: ["roomServer"] },
                { title: "Downloads", rows: ["contentDownloads", "contentServer"] },
                { title: "Telemetry", rows: ["telemetryOut", "telemetryPort"] },
                { title: "Your stats", description: () => "Combined totals across all sessions. Visible only to you.", bindings: "totals", rows: [] }] }
        ] }
    ])

    property string categoryId: "driving"
    property var tabByCategory: ({})
    readonly property var category: categories.find(c => c.id === categoryId) || categories[0]
    readonly property var tab: category.tabs.find(t => t.id === tabByCategory[category.id]) || category.tabs[0]
    readonly property bool hasTabs: category.tabs.length > 1
    readonly property bool advancedOnly: detail === "simple" && tab.advancedOnly !== undefined
    /// Set by the custom rotation's choice: the slider shows while it is on, or while the rotation is none of the presets
    property bool customRotation: false

    /// Another page, with the cursor in it
    function goTo(category, tab) {
        categoryId = category;
        setTab(tab);
        Qt.callLater(() => nav.focusZone("settings-pane"));
    }
    function setTab(id) {
        const next = Object.assign({}, tabByCategory);
        next[category.id] = id;
        tabByCategory = next;
    }
    /// Q / E (LB / RB): from a row, the new tab starts on its first row; from the strip, the strip follows the choice
    function switchTab(dir) {
        if (!hasTabs)
            return;
        const inPane = nav.focusInZone("settings-pane");
        const tabs = category.tabs;
        const i = tabs.findIndex(t => t.id === tab.id);
        UiSounds.cue("tab", screen);
        setTab(tabs[(i + dir + tabs.length) % tabs.length].id);
        if (inPane)
            Qt.callLater(() => nav.focusZone("settings-pane"));
    }
    function setDetail(next) {
        if (next === detail)
            return;
        const hadAdvanced = pageHasAdvanced();
        scene.setSettings({ "ui.detail": next });
        // Nothing on this page changes with the switch: say so, or it looks broken
        if (!hadAdvanced)
            toasts.show(texts.screen.noAdvancedHere, "info");
        // A row that Simple hid took the cursor with it: back onto the pane's first row
        // (Qt Quick leaves the focus on an item that hides: one that is no longer shown counts as lost)
        Qt.callLater(() => {
            const at = screen.Window.activeFocusItem;
            if (screen.visible && (!screen.activeFocus || !at || !at.visible))
                nav.focusZone("settings-pane");
        });
    }
    function pageHasAdvanced() {
        if (tab.advancedOnly !== undefined)
            return true;
        for (const c of tab.cards)
            if (c.advanced)
                return true;
            else if (!c.shown || c.shown())
                for (const id of allRows(c))
                    if (rowOf(id).advanced)
                        return true;
        return false;
    }

    // The cards of keys and buttons, which aren't made of rows
    function padDescription() {
        const right = values["padTuning.steerStick"] === "right";
        const t = texts.padButtons;
        return bindings.pedalSet === "stick" ? (right ? t.descriptionStickRight : t.descriptionStick)
             : bindings.pedalSet === "triggers" ? (right ? t.descriptionTriggersRight : t.descriptionTriggers)
             : right ? t.descriptionCustomRight : t.descriptionCustom;
    }
    /// A device's page while the player chose another
    function setAside(kind) {
        const chosen = values["desktop.activeDevice"];
        const name = ({ keyboard: "Keyboard", controller: "Controller", wheel: "Wheel" })[chosen];
        const wheelDrives = bindings.devices.some(d => d.kind === "wheel" && d.drives);
        return kind === "wheel" ? (chosen === "controller" || chosen === "keyboard" ? `Not in use: ${name} is the active device (Controls, Device).` : "")
             : chosen === "keyboard" ? "Not in use: Keyboard is the active device (Controls, Device)."
             : wheelDrives ? "Not in use: the wheel drives. Choose Controller under Controls, Device, to drive with this instead." : "";
    }
    /// What a wheel still needs, once
    function wheelDescription() {
        if (setAside("wheel") !== "")
            return setAside("wheel");
        const axes = bindings.wheelAxes;
        return !bindings.axesPlugged ? texts.wheel.noWheel
             : axes.throttle.axis === undefined || axes.brake.axis === undefined ? texts.wheel.pedalsNotCalibrated : "";
    }
    readonly property var pedalAxes: ["throttle", "brake", "clutch", "handbrake"]
    function ownBindings(which) {
        switch (which) {
        case "keys":
            return bindings.keysChanged;
        case "pad":
            return bindings.padChanged;
        case "wheel":
            return bindings.wheelChanged;
        case "rim":
            return bindings.wheelAxes.steer.own === true;
        case "layouts":
            return values["hud.preset"] !== defaults["hud.preset"];
        case "pedals":
            return pedalAxes.some(part => bindings.wheelAxes[part].own === true);
        }
        return false;
    }
    function resetBindings(which) {
        if (which === "layouts")
            scene.setSettings({ "hud.preset": defaults["hud.preset"] });
        else if (which === "keys")
            bindings.resetKeys();
        else if (which === "pad")
            bindings.resetPad();
        else if (which === "wheel")
            bindings.resetWheel();
        else if (which === "rim")
            bindings.clearWheelAxis("steer");
        else if (which === "pedals")
            bindings.resetPedals();
    }

    function allRows(card) {
        return card.rows.concat(card.more ? card.more.rows : [], card.after || []);
    }

    // Each row's value, the web's way of reading it, and its writes
    function same(a, b) {
        return typeof a === "number" && typeof b === "number" ? Math.abs(a - b) < 1e-6 : a === b;
    }
    function matchingPreset(group, from) {
        for (const p of special.steeringPresets)
            if (special.assistSliders.every(s => Math.abs(from[group + "." + s.key] - p.tuning[s.key]) < s.step / 2))
                return p;
        return null;
    }
    function valueOf(row, from) {
        if (!from && carForceKey(row) !== "")
            return scene.carForce[carForceKey(row)];
        from = from || values;
        switch (row.special) {
        case "assistLevel": {
            const p = from.assistPreset;
            return p === "assisted" ? "beginner" : p === "pro" ? "sim" : "intermediate";
        }
        case "preset": {
            const p = matchingPreset(row.group, from);
            return p ? p.id : "custom";
        }
        case "padSensitivity":
            return from.padSensitivity;
        case "ffbCurve":
            return Math.round(-50 * Math.log2(from["wheel.ffbCurve"])) + 0;
        case "renderScale":
            return (Math.round(from["graphics.renderScale"] * 20) / 20).toFixed(2);
        case "fpsCap":
            return String(from["graphics.fpsCap"]);
        case "fieldOfView":
            return from.cockpitFovDeg || carFieldOfView;
        case "hudLayout":
            return Layouts.shown(from["hud.preset"]);
        case "musicOn":
            return !from["audio.musicMuted"];
        case "autopilot":
            return from === values && scene.autopilot;
        case "ghostLap":
            return from === values ? scene.ghostChoice : "";
        case "camera":
            return row.options.some(o => o.id === from.camera) ? from.camera : "chase";
        }
        return from[row.key];
    }
    function write(row, v) {
        if (carForceKey(row) !== "") {
            scene.setCarForce(carForceKey(row), v);
            return;
        }
        if (row.special === "autopilot") {
            scene.autopilot = v;
            return;
        }
        if (row.special === "ghostLap") {
            scene.raceGhost(v);
            return;
        }
        const out = {};
        switch (row.special) {
        case "assistLevel":
            Object.assign(out, special.assistLevels[v]);
            break;
        case "preset": {
            const p = special.steeringPresets.find(p => p.id === v);
            if (!p)
                return;
            for (const s of special.assistSliders)
                out[row.group + "." + s.key] = p.tuning[s.key];
            break;
        }
        case "musicOn":
            out["audio.musicMuted"] = !v;
            break;
        case "padSensitivity": {
            const feel = special.padSensitivity[v];
            out.padSensitivity = v;
            out["padTuning.steeringRate"] = feel.steeringRate;
            out["padTuning.deadzone"] = feel.deadzone;
            break;
        }
        case "ffbCurve":
            out["wheel.ffbCurve"] = Math.pow(2, -v / 50);
            break;
        case "renderScale":
            out["graphics.renderScale"] = Number(v);
            break;
        case "fpsCap":
            out["graphics.fpsCap"] = Number(v);
            break;
        case "fieldOfView":
            // The car's own value is "the car's own" (0): each car then keeps its own on a car change
            out.cockpitFovDeg = Math.round(v) === carFieldOfView ? 0 : Math.round(v);
            break;
        default:
            out[row.special === "camera" ? "camera" : row.key] = v;
        }
        scene.setSettings(out);
    }
    function defaultOf(row) {
        // The stick's speed and dead zone default to the chosen steering feel's (the web's `feel(env)`)
        if (row.key === "padTuning.steeringRate" || row.key === "padTuning.deadzone") {
            const feel = special.padSensitivity[values.padSensitivity] || special.padSensitivity["default"];
            return row.key === "padTuning.steeringRate" ? feel.steeringRate : feel.deadzone;
        }
        if (row.special === "fieldOfView")
            return carFieldOfView;
        return row.key && !row.special ? defaults[row.key] : row.def;
    }
    function isChanged(row) {
        return row.kind !== "test" && row.kind !== "action" && !same(valueOf(row), defaultOf(row));
    }
    function reset(row) {
        if (row.id === "rotation" || row.id === "customRotation")
            customRotation = false;
        write(row, defaultOf(row));
    }
    /// Why a row can't be used now: "" greys it quietly, as the web's Forces card does with force feedback off
    function offOf(row) {
        if (row.off)
            return row.off;
        if ((row.id === "ffbGain" || row.id === "ffbInvert") && !ffbOn)
            return "";
        if (row.id === "carForce" && scene.carForce.gain === undefined)
            return texts.carForce.noneHint;
        if ((row.id === "uiSoundSet" || row.id === "uiSoundVolume") && !values["audio.uiSound"])
            return texts.audio.interfaceSoundOff;
        if ((row.id === "spotterVolume" || row.id === "spotterVoice" || row.id === "spotterRadio") && !values["audio.spotter"])
            return texts.audio.spotterOff;
        if (row.id === "telemetryPort" && !values["wheel.telemetryOut"])
            return "Requires UDP telemetry";
        if (row.id === "raceMusic" && !values["audio.raceMusicOn"])
            return texts.audio.raceMusicOff;
        if (row.id === "nextTrack" && scene.music.title === "")
            return "";
        if (row.id === "sharpLow" && values["graphics.quality"] !== "low")
            return texts.sharpLowOff;
        if ((row.id === "helmetCam" || row.id === "helmetCamStrength") && values["hud.headMovement"] !== "natural")
            return texts.helmetCam.offLocked;
        if (row.id === "helmetCamStrength" && !values["hud.helmetCam"])
            return texts.helmetCam.off;
        if (row.id === "adjustSeat" && !scene.live)
            return seatKeysIn(texts.display.camera.adjustSeatOff);
        if ((row.id === "freeCamera" || row.id === "tvCamera") && !scene.live)
            return "Start a drive first";
        if (row.id === "editLayout" && !scene.live)
            return "Start a drive first: it is edited there, from the pause";
        if (row.id === "resetSeats" && !scene.seatsMoved)
            return texts.display.camera.resetSeatsOff;
        if (row.id === "freeLook" || row.id === "freeLookRange" || row.id === "freeLookInvertY") {
            const taken = bindings.rightStickTaken;
            if (taken !== "")
                return taken === "steering" ? texts.freeLook.offSteerStick : texts.freeLook.offStickPedals;
            return row.id !== "freeLook" && !values["padTuning.freeLook"] ? texts.freeLook.off : null;
        }
        if (row.kind === "test")
            return !ffbOn ? "" : screen.force.available ? null : texts.forces.needsWheel;
        return null;
    }
    /// A row that has nothing to say now
    function isHidden(row) {
        // Where only this car has its own, the row above clears it
        if (row.id === "carForces")
            return scene.carForces <= (scene.carForce.gain === undefined ? 0 : 1);
        // Of a part of the HUD's layout that is off
        const part = ({ "gtLike.revCounter": "hud.gtLike.cluster", "gtLike.tyrePressure": "hud.gtLike.tyres", "gtLike.countdownBeeps": "hud.gtLike.countdown",
                        "gtSim.list": "hud.gtSim.show.relative", "gtSim.radarSize": "hud.gtSim.show.radar",
                        "tinyPedal.radarSize": "hud.tinyPedal.show.radar" })[row.id];
        if (part !== undefined)
            return !values[part];
        return row.id === "trackEdgeColour" && !values["racingLineStyle.edges"];
    }
    function hintOf(row) {
        if (row.special === "preset") {
            const p = matchingPreset(row.group, values);
            return p ? p.detail : texts.steeringPreset.custom;
        }
        if (row.special === "fieldOfView" && values.cockpitFovDeg)
            return texts.cockpitFovDeg.hintCarDefault.replace("{degrees}", carFieldOfView);
        // Not in the row itself: another key would make every row anew, and the cursor would lose its place
        if (row.id === "adjustSeat")
            return seatKeysIn(texts.display.camera.adjustSeatHint);
        if (carForceKey(row) !== "")
            return texts.carForce[carForceKey(row) + "Hint"].replace("{car}", "this car")
                .replace("{global}", percent(values["wheel." + row.id]));
        if (row.id === "carForce")
            return texts.carForce.hintEditing.replace("{strength}", percent(scene.carForce.gain))
                .replace("{minForce}", percent(scene.carForce.minForce));
        if (row.id === "realism")
            return texts.realism[values.realism] ?? "";
        if (row.id === "practiceDamage")
            return texts.practiceDamage[values.practiceDamage] ?? "";
        if (row.id === "autopilot")
            return bindings.keys.autopilot?.[0] ? "Key " + bindings.keys.autopilot[0] : "";
        if (row.id === "freeCamera" || row.id === "tvCamera") {
            const key = bindings.keys[row.id]?.[0];
            const named = key ? "Key " + key : "No key";
            return row.id === "freeCamera" ? `${named} · ${texts.display.camera.freeCameraHint}` : named;
        }
        if (row.id === "raceMusic")
            return bindings.keys.nextTrack[0] ? "Skip track: " + bindings.keys.nextTrack[0] : "";
        if (row.id === "nextTrack")
            return scene.music.title === "" ? "Nothing" : scene.music.composer === "" ? scene.music.title : `${scene.music.title}, ${scene.music.composer}`;
        if (row.id === "muted")
            return bindings.keys.mute[0] ? "Key " + bindings.keys.mute[0] : "";
        // The web's CLAIMED_TELEMETRY_PORTS
        if (row.id === "telemetryPort" && values["wheel.telemetryPort"] === 20777)
            return "Port 20777 conflicts with the F1 games' telemetry (default 20790)";
        return row.hint || "";
    }
    /// What "Auto" stands for among the cars drawn (the web's `autoMaxVisibleCars`)
    function autoCars() {
        return values["graphics.quality"] === "high" ? texts.maxVisibleCars.autoAll : texts.maxVisibleCars.autoCount.replace("{count}", 12);
    }
    function textOfValue(row, v) {
        if (row.special === "fieldOfView")
            return values.cockpitFovDeg ? `${v}°` : texts.cockpitFovDeg.valueCar.replace("{value}", v);
        if (row.formatText)
            return row.formatText(v);
        if (row.labels) {
            const i = Math.round((v - row.min) / row.step);
            if (i >= 0 && i < row.labels.length)
                return row.labels[i];
        }
        return String(v);
    }
    function defaultText(row) {
        const d = defaultOf(row);
        switch (row.kind) {
        case "toggle":
            return d ? "On" : texts.values.off;
        case "slider":
            return textOfValue(row, d);
        case "rotation":
            return `${d}°`;
        case "text":
            return String(d);
        default: {
            const o = (row.options || []).find(o => o.id === d);
            return o ? o.label : String(d);
        }
        }
    }
    function shownRows(ids, all) {
        const out = [];
        for (const id of ids) {
            const row = rowOf(id);
            if (!row || (row.advanced && detail === "simple" && !all))
                continue;
            if (id === "customRotation") {
                const r = values["wheel.rotationDeg"];
                if (!customRotation && special.wheelRotations.includes(Math.round(r)) && Math.round(r) === r)
                    continue;
            }
            out.push(row);
        }
        return out;
    }

    // Kept in view: the scroll follows the cursor
    function keepInView(item) {
        if (!item || !flick.contentItem || !isInside(item, flick.contentItem))
            return;
        const box = item.mapToItem(flick.contentItem, 0, 0, item.width, item.height);
        const margin = 24;
        if (box.y - margin < flick.contentY)
            flick.contentY = Math.max(0, box.y - margin);
        else if (box.y + box.height + margin > flick.contentY + flick.height)
            flick.contentY = Math.min(flick.contentHeight - flick.height, box.y + box.height + margin - flick.height);
    }
    function isInside(item, outer) {
        for (let p = item; p; p = p.parent)
            if (p === outer)
                return true;
        return false;
    }
    Connections {
        target: screen.Window.window
        function onActiveFocusItemChanged() {
            if (screen.visible)
                screen.keepInView(screen.Window.activeFocusItem);
        }
    }

    visible: false
    anchors.fill: parent
    z: 900

    // What is behind, dimmed and blurred (the web's bg-lc-void/90 and backdrop blur)
    GlassArea {
        anchors.fill: parent
        visible: screen.visible
    }
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(Theme.void_.r, Theme.void_.g, Theme.void_.b, 0.9)
        MouseArea {
            anchors.fill: parent
            onWheel: w => w.accepted = false
        }
    }

    FocusNav {
        id: nav

        root: screen
        enabled: screen.visible && screen.activeFocus
        autoFocus: false
        rowReset: true
        onBack: {
            if (nav.focusInZone("settings-pane")) {
                if (!(screen.hasTabs ? nav.focusZone("settings-tabs") : nav.focusZone("settings-nav")))
                    nav.focusZone("settings-nav");
            } else if (nav.focusInZone("settings-tabs")) {
                nav.focusZone("settings-nav");
            } else if (nav.focusInZone("settings-nav")) {
                screen.close();
            } else if (!nav.focusZone("settings-nav")) {
                screen.close();
            }
        }
        onPreviousTab: screen.switchTab(-1)
        onNextTab: screen.switchTab(1)
        onAlt: screen.setDetail(screen.detail === "simple" ? "advanced" : "simple")
        // Right from the categories goes into the pane; up from the pane's top row goes to the tab strip, down from the
        // strip into the pane (the nearest-box search would drift sideways between them)
        moveHandler: dir => {
            if (dir === "right" && nav.focusInZone("settings-nav"))
                return nav.focusZone("settings-pane");
            if (dir === "down" && nav.focusInZone("settings-tabs"))
                return nav.focusZone("settings-pane");
            if (dir === "up" && nav.focusInZone("settings-pane") && !nav.partsAbove("settings-pane"))
                return screen.hasTabs ? nav.focusZone("settings-tabs") : true;
            return false;
        }
    }

    Flickable {
        id: flick

        anchors.fill: parent
        anchors.topMargin: 24
        anchors.bottomMargin: 16
        contentWidth: width
        contentHeight: page.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Controls.ScrollBar.vertical: Controls.ScrollBar {}

        Column {
            id: page

            x: Math.max(40, (flick.width - width) / 2)
            width: Math.min(1240, flick.width - 80)
            spacing: 20

            // Header: the title, Simple / Advanced (Y), Close
            Item {
                width: parent.width
                height: Math.max(heading.height, headerControls.height) + 17

                UiText {
                    id: heading

                    anchors.verticalCenter: headerControls.verticalCenter
                    role: "h1"
                    text: screen.texts.screen.title
                }
                Row {
                    id: headerControls

                    anchors.right: parent.right
                    spacing: 12

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 10

                        Item {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Navigation.pad ? yGlyph.width : yKey.width
                            height: Navigation.pad ? yGlyph.height : yKey.height

                            KeyCap {
                                id: yKey

                                visible: !Navigation.pad
                                text: "Y"
                            }
                            PadGlyph {
                                id: yGlyph

                                visible: Navigation.pad
                                button: "y"
                                family: Navigation.family
                            }
                        }
                        Segmented {
                            objectName: "settingsDetail"
                            size: "sm"
                            value: screen.detail
                            options: [{ id: "simple", label: screen.texts.screen.simple }, { id: "advanced", label: screen.texts.screen.advanced }]
                            onChosen: id => screen.setDetail(id)
                        }
                    }
                    Button {
                        objectName: "settingsClose"
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "ghost"
                        size: "sm"
                        icon: "close"
                        text: screen.texts.screen.close
                        prompt: Navigation.pad ? "" : "Esc"
                        padPrompt: "b"
                        Nav.skip: true
                        onClicked: screen.close()
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }

            Row {
                width: parent.width
                spacing: 24

                NavList {
                    id: categoryList

                    objectName: "settingsCategories"
                    width: Math.max(220, Math.min(260, page.width * 0.22))
                    Nav.zone: "settings-nav"
                    paneZone: "settings-pane"
                    value: screen.category.id
                    items: screen.categories.map(c => ({ id: c.id, label: c.label, icon: c.icon }))
                    onChosen: id => screen.categoryId = id
                }

                Column {
                    width: parent.width - categoryList.width - parent.spacing
                    spacing: 14

                    Tabs {
                        objectName: "settingsTabs"
                        visible: screen.hasTabs
                        Nav.zone: "settings-tabs"
                        tabs: screen.category.tabs.map(t => ({ id: t.id, label: t.label }))
                        value: screen.tab.id
                        previousKey: "Q"
                        nextKey: "E"
                        onChosen: id => screen.setTab(id)
                    }

                    Column {
                        objectName: "settingsPane"
                        width: parent.width
                        spacing: 12
                        Nav.zone: "settings-pane"

                        // Simple on a tab that is all Advanced: one line and the switch
                        AdvancedLine {
                            visible: screen.advancedOnly
                            what: screen.tab.advancedOnly || ""
                        }

                        Repeater {
                            // In Simple a card of Advanced rows alone is left out (the web's SettingsCard)
                            model: screen.advancedOnly ? [] : screen.tab.cards.filter(c => (!c.shown || c.shown())
                                && (screen.detail === "advanced" || (c.bindings && !c.advanced) || c.link || !screen.allRows(c).every(id => screen.rowOf(id).advanced)))

                            Card {
                                id: card

                                required property var modelData
                                readonly property var shown: {
                                    screen.values;
                                    screen.detail;
                                    screen.customRotation;
                                    return screen.shownRows(modelData.rows, modelData.link !== undefined);
                                }
                                readonly property var changedRows: {
                                    screen.values;
                                    return screen.allRows(modelData).map(screen.rowOf).filter(r => r && screen.isChanged(r));
                                }

                                width: parent.width
                                title: modelData.title
                                description: modelData.description ? modelData.description() : ""
                                action: Button {
                                    readonly property var link: card.modelData.link

                                    objectName: link ? "quickLink-" + link.join("-") : ""
                                    variant: "ghost"
                                    size: "sm"
                                    icon: link ? "settings" : "reset"
                                    text: link ? "All settings" : screen.texts.field.reset
                                    visible: !!link || card.changedRows.length > 0 || screen.ownBindings(card.modelData.bindings)
                                    Nav.skip: !link
                                    onClicked: {
                                        if (link) {
                                            screen.goTo(link[0], link[1]);
                                            return;
                                        }
                                        resetCard.rows = card.changedRows;
                                        resetCard.bindings = card.modelData.bindings || "";
                                        resetCard.title = screen.texts.field.resetTitle.replace("{card}", card.modelData.title);
                                        resetCard.open();
                                    }
                                }

                                Loader {
                                    width: parent.width
                                    active: !!card.modelData.bindings && !card.modelData.bindingsLast
                                    visible: active
                                    sourceComponent: screen.partKinds[card.modelData.bindings] || null
                                }
                                Repeater {
                                    model: card.shown

                                    AnyRow {
                                        required property var modelData

                                        row: modelData
                                    }
                                }
                                Loader {
                                    width: parent.width
                                    active: !!card.modelData.extra || !!card.modelData.bindingsLast
                                    visible: active
                                    sourceComponent: screen.partKinds[card.modelData.extra || card.modelData.bindings] || null
                                }
                                Disclosure {
                                    objectName: "moreRows"
                                    width: parent.width
                                    visible: !!card.modelData.more
                                    moreLabel: card.modelData.more ? card.modelData.more.label : ""
                                    lessLabel: card.modelData.more ? card.modelData.more.less : ""

                                    Repeater {
                                        model: card.modelData.more ? card.modelData.more.rows.map(screen.rowOf) : []

                                        AnyRow {
                                            required property var modelData

                                            row: modelData
                                            visible: {
                                                screen.values;
                                                return !screen.isHidden(modelData);
                                            }
                                        }
                                    }
                                }
                                Repeater {
                                    model: screen.shownRows(card.modelData.after || [])

                                    AnyRow {
                                        required property var modelData

                                        row: modelData
                                    }
                                }
                            }
                        }

                        AdvancedLine {
                            visible: screen.detail === "simple" && !screen.advancedOnly && screen.pageHasAdvanced()
                            more: true
                            what: screen.texts.screen.moreInAdvanced
                        }
                    }
                }
            }

            PromptBar {
                width: parent.width
                prompts: {
                    const t = screen.texts.screen.prompts;
                    const out = [{ action: "move", label: t.move }, { action: "adjust", label: t.change }];
                    if (screen.hasTabs)
                        out.push({ action: "tabs", label: t.tabs });
                    out.push({ action: "select", label: screen.detail === "simple" ? t.showAdvanced : t.showSimple, key: "Y", pad: "y" });
                    out.push({ action: "back", label: t.back });
                    return out;
                }
            }
        }
    }

    // "More settings in Advanced", or a tab that is all Advanced, with the switch
    component AdvancedLine: Row {
        property string what
        property bool more: false

        spacing: 12
        UiText {
            anchors.verticalCenter: parent.verticalCenter
            role: "hint"
            text: parent.what
        }
        Button {
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "secondary"
            text: screen.texts.field.showAdvanced
            onClicked: screen.setDetail("advanced")
        }
    }

    Component {
        id: keysKind

        KeyBindings {
            onSaid: text => toasts.show(text, "info")
            objectName: "keyBindings"
            bindings: screen.bindings
        }
    }
    Component {
        id: padKind

        PadBindings {
            onSaid: text => toasts.show(text, "info")
            objectName: "padBindings"
            bindings: screen.bindings
            steersRight: screen.values["padTuning.steerStick"] === "right"
        }
    }
    Component {
        id: wheelKind

        WheelBindings {
            onSaid: text => toasts.show(text, "info")
            objectName: "wheelBindings"
            bindings: screen.bindings
        }
    }
    /// A card's part that isn't made of rows
    readonly property var partKinds: ({ keys: keysKind, pad: padKind, wheel: wheelKind, fixed: fixedKind, rim: rimKind, pedals: pedalsKind,
                                        check: checkKind, devices: devicesKind, curves: curvesKind, layouts: layoutsKind, totals: totalsKind, music: musicKind })
    // What the wheel and the gamepad say is followed only for someone to see
    Binding {
        target: screen.bindings
        property: "watched"
        value: screen.visible && screen.categoryId === "controls"
    }

    Component {
        id: rimKind

        WheelAxes {
            objectName: "wheelRim"
            bindings: screen.bindings
        }
    }
    Component {
        id: pedalsKind

        WheelAxes {
            objectName: "wheelPedals"
            bindings: screen.bindings
            pedals: true
        }
    }
    Component {
        id: devicesKind

        PluggedDevices {
            objectName: "pluggedDevices"
            bindings: screen.bindings
        }
    }
    Component {
        id: checkKind

        PadCheck {
            objectName: "padCheck"
            bindings: screen.bindings
        }
    }
    Component {
        id: totalsKind

        DriverTotals {
            objectName: "driverTotals"
            figures: screen.scene.driverTotals
        }
    }
    Component {
        id: musicKind

        MusicShelf {
            objectName: "musicShelf"
            music: screen.scene.music
            texts: screen.texts.audio
            advanced: screen.detail === "advanced"
        }
    }
    Component {
        id: curvesKind

        PadCurves {
            objectName: "padCurves"
            bindings: screen.bindings
            values: screen.values
            family: screen.bindings.family || Navigation.family
        }
    }
    Component {
        id: layoutsKind

        HudLayoutPicker {
            objectName: "hudLayoutPicker"
            value: Layouts.shown(screen.values["hud.preset"])
            onChosen: id => screen.scene.setSettings({ "hud.preset": id })
        }
    }
    Component {
        id: fixedKind

        FixedKeys {}
    }

    // One row of the data, as its kind's row
    component AnyRow: Loader {
        id: any

        property var row

        // A row bleeds 8 px into its card's padding, so its label lines up with the card's title
        x: -8
        width: parent ? parent.width + 16 : 0
        sourceComponent: ({ toggle: toggleKind, slider: sliderKind, segmented: segmentedKind, select: selectKind, tiles: tilesKind,
                            rotation: rotationKind, test: testKind, action: actionKind, text: textKind, colour: colourKind })[row.kind]
        onLoaded: item.row = Qt.binding(() => any.row)
    }

    component RowBase: SettingRow {
        id: base

        /// Empty until the loader hands it over
        property var row: screen.emptyRow
        readonly property var off: {
            screen.values;
            return screen.offOf(row);
        }

        x: 0
        width: parent ? parent.width : implicitWidth
        objectName: "row-" + row.id
        label: row.label
        hint: {
            screen.values;
            return screen.hintOf(row);
        }
        disabled: off !== null
        reason: off || ""
        changed: {
            screen.values;
            return screen.isChanged(row);
        }
        resettable: row.kind !== "test" && row.kind !== "action"
        resetLabel: screen.texts.field.resetRow.replace("{setting}", row.label.toLowerCase())
        onReset: screen.reset(row)
    }
    Component {
        id: toggleKind

        RowBase {
            id: r

            Toggle {
                checked: screen.valueOf(r.row) === true
                onToggled: c => screen.write(r.row, c)
            }
        }
    }
    Component {
        id: sliderKind

        RowBase {
            id: r

            Slider {
                value: Number(screen.valueOf(r.row))
                from: r.row.min
                to: r.row.max
                step: r.row.step
                format: v => screen.textOfValue(r.row, v)
                defaultValue: screen.defaultOf(r.row)
                onMoved: v => screen.write(r.row, v)
            }
        }
    }
    Component {
        id: segmentedKind

        RowBase {
            id: r

            Segmented {
                value: String(screen.valueOf(r.row))
                options: r.row.options
                onChosen: id => screen.write(r.row, id)
            }
        }
    }
    Component {
        id: selectKind

        RowBase {
            id: r

            Select {
                value: String(screen.valueOf(r.row))
                // Only the views this car has
                options: r.row.id === "maxVisibleCars" ? r.row.options.map(o => o.id === "auto" ? { id: "auto", label: screen.autoCars() } : o)
                    : r.row.special === "camera"
                    ? r.row.options.map(o => Object.assign({}, o, { disabled: !screen.scene.views.includes(o.id) })) : r.row.options
                onChosen: id => screen.write(r.row, id)
            }
        }
    }
    Component {
        id: rotationKind

        RowBase {
            id: r

            readonly property int degrees: Math.round(Number(screen.values["wheel.rotationDeg"]))
            readonly property bool preset: screen.special.wheelRotations.includes(degrees) && degrees === screen.values["wheel.rotationDeg"]

            Segmented {
                size: "sm"
                value: screen.customRotation || !r.preset ? "custom" : String(r.degrees)
                options: screen.special.wheelRotations.map(d => ({ id: String(d), label: `${d}°` }))
                    .concat([{ id: "custom", label: screen.texts.wheel.rotationCustom }])
                onChosen: id => {
                    if (id === "custom") {
                        screen.customRotation = true;
                        return;
                    }
                    screen.customRotation = false;
                    screen.write(r.row, Number(id));
                }
            }
        }
    }
    Component {
        id: testKind

        RowBase {
            id: r

            Button {
                size: "sm"
                variant: "secondary"
                text: screen.force.running ? screen.force.status || screen.texts.forces.test : screen.texts.forces.test
                enabled: r.off === null && !screen.force.running
                onClicked: screen.force.start(screen.values["wheel.ffbInvert"] === true)
            }
        }
    }
    Component {
        id: actionKind

        RowBase {
            id: r

            Button {
                size: "sm"
                variant: r.row.danger ? "danger" : "secondary"
                text: screen.actionOf(r.row)
                reason: r.off || ""
                onClicked: screen.act(r.row)
            }
        }
    }
    Component {
        id: textKind

        RowBase {
            id: r

            readonly property string saved: String(screen.valueOf(row))
            onSavedChanged: written.text = saved

            TextField {
                id: written

                /// Letters without their accents, which the settings would leave out; other rows' as they are
                function keep() {
                    // As the web's port field: only a whole number in the range is taken
                    if (r.row.port) {
                        const n = Number(text.trim());
                        if (text.trim() !== "" && Number.isInteger(n) && n >= 1024 && n <= 65535 && String(n) !== r.saved)
                            screen.write(r.row, n);
                        text = r.saved;
                        return;
                    }
                    if (r.row.longest !== undefined) {
                        if (text !== r.saved)
                            screen.write(r.row, text.trim());
                        text = r.saved;
                        return;
                    }
                    const plain = text.normalize("NFD").toUpperCase().replace(/[^A-Z]/g, "");
                    if (plain !== r.saved)
                        screen.write(r.row, plain);
                    text = r.saved;
                }

                objectName: "written-" + r.row.id
                enabled: r.off === null
                width: r.row.wide ? 280 : r.row.longest !== undefined ? 200 : 120
                maximumLength: r.row.port ? 5 : r.row.longest ?? 8
                onAccepted: keep()
                onCursorChanged: if (!cursor)
                    keep()
            }
        }
    }
    Component {
        id: colourKind

        RowBase {
            id: r

            Row {
                spacing: 8

                Repeater {
                    model: r.row.options

                    FocusScope {
                        id: swatch

                        required property var modelData
                        readonly property bool chosen: String(screen.valueOf(r.row)) === modelData.id
                        readonly property bool ownRing: true

                        objectName: "swatch-" + modelData.id
                        width: 36
                        height: 36
                        activeFocusOnTab: true
                        Nav.entry: chosen
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: chosen
                        Keys.onReturnPressed: screen.write(r.row, modelData.id)
                        Keys.onEnterPressed: screen.write(r.row, modelData.id)
                        Keys.onSpacePressed: screen.write(r.row, modelData.id)

                        Rectangle {
                            anchors.fill: parent
                            radius: 18
                            color: swatch.chosen ? Theme.alpha(Theme.volt, 0.1) : "transparent"
                            border.width: swatch.chosen || (swatch.activeFocus && Navigation.focusShown) ? 1.5 : 0
                            border.color: swatch.chosen || swatch.activeFocus ? Theme.volt : "transparent"
                        }
                        Ring {
                            partRadius: 18
                            thickness: Theme.haloWidth
                            colour: Theme.halo
                            visible: swatch.activeFocus && Navigation.focusShown
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 24
                            height: 24
                            radius: 12
                            color: swatch.modelData.id
                            border.width: 1
                            border.color: Theme.white(0.15)
                        }
                        TapHandler {
                            onTapped: {
                                swatch.forceActiveFocus();
                                screen.write(r.row, swatch.modelData.id);
                            }
                        }
                    }
                }
            }
        }
    }
    // Tiles: the label and hint above, the tiles across the row below them (the web's stacked tiles)
    Component {
        id: tilesKind

        FocusScope {
            id: tiles

            property var row: screen.emptyRow
            readonly property var off: {
                screen.values;
                return screen.offOf(row);
            }
            readonly property int columns: row.columns || Math.min(3, row.options.length)
            readonly property real tileWidth: (width - 16 - (columns - 1) * 8) / columns

            objectName: "row-" + row.id
            Nav.row: true
            x: 0
            width: parent ? parent.width : implicitWidth
            implicitHeight: tileColumn.height + 16

            Column {
                id: tileColumn

                x: 8
                y: 8
                width: parent.width - 16
                spacing: 10

                Row {
                    spacing: 8

                    UiText {
                        role: "body"
                        text: tiles.row.label
                        color: tiles.off !== null ? Theme.slate : Theme.chalk
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 6
                        height: 6
                        radius: 3
                        color: Theme.cyan
                        visible: {
                            screen.values;
                            return screen.isChanged(tiles.row);
                        }
                    }
                }
                UiText {
                    role: "hint"
                    width: parent.width
                    color: Theme.fog
                    visible: !!tiles.off
                    text: tiles.off || ""
                }
                Flow {
                    width: parent.width
                    spacing: 8

                    Repeater {
                        model: tiles.row.options

                        OptionTile {
                            required property var modelData
                            required property int index

                            objectName: "tile-" + modelData.id
                            width: tiles.tileWidth
                            Nav.entry: {
                                screen.values;
                                return screen.valueOf(tiles.row) === modelData.id;
                            }
                            checked: {
                                screen.values;
                                return screen.valueOf(tiles.row) === modelData.id;
                            }
                            title: modelData.label
                            description: modelData.detail || ""
                            icon: modelData.icon || ""
                            badge: tiles.row.id === "activeDevice" && screen.bindings.devices.some(d => d.kind === modelData.id) ? "Connected" : ""
                            disabled: tiles.off !== null
                            onSelected: screen.write(tiles.row, modelData.id)
                        }
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: resetCard

        property var rows: []
        property string bindings

        text: screen.texts.field.resetBodyDefault
        confirmLabel: screen.texts.field.resetConfirm
        icon: "reset"
        onConfirmed: {
            for (const r of rows)
                screen.reset(r);
            screen.resetBindings(bindings);
        }
    }
    ConfirmDialog {
        id: resetSeats

        title: screen.texts.display.camera.resetSeatsTitle
        text: screen.texts.display.camera.resetSeatsBody
        confirmLabel: screen.texts.display.camera.resetSeatsConfirm
        icon: "reset"
        onConfirmed: screen.scene.resetSeats()
    }
    ToastRegion {
        id: toasts

        anchors.fill: parent
        z: 10
    }
}
