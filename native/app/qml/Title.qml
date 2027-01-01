pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import LibreCorsa.Native
import "ui"
import "title"
import "conditions"
import "race"
import "online"
import "hud/layouts.js" as Layouts

// The title screen over the live scene (the web's TitleMenu): the logo and the input in use at the top; bottom left the
// rail with what the port has (Drive, the circuit and the car, Settings, Credits and Quit); bottom right what Drive
// starts, "up next"; the prompts and links out along the bottom. The car stands on the grid behind, turning slowly,
// framed right of the rail (SceneControls::frameTitle). Start on a pad drives too.
//
// An entry of the rail opens its panel: the rail turns slim on the left, the panel's sheet beside it (below 1024 px
// the panel takes the width). The cursor stays on the entry; B or Esc goes back to it from the panel, then closes it,
// and LB / RB (Q / E) step to the panel before or after.
FocusScope {
    id: title

    required property QtObject scene

    /// Settings, from the rail: the whole Settings screen over this one, as the web's title menu opens it
    signal telemetryAsked
    signal careerAsked
    signal settingsAsked
    /// Settings, on the player's name
    signal profileAsked
    /// titleContent (title_content.hpp): circuit and car
    property var content: ({})
    /// No settings were kept yet: Drive says it is the quick setup, as the web's first visit does
    property bool firstRun: false

    /// The open panel: race, circuit, garage, conditions or credits; none on the title screen itself
    property string panel: ""

    readonly property var circuit: content.circuit || ({})
    readonly property var car: content.car || ({})
    readonly property bool wide: width >= 1024
    readonly property real padX: width >= 640 ? 40 : 20
    readonly property real padTop: Math.min(40, Math.max(24, height * 0.036))
    readonly property real padBottom: 20
    readonly property real gap: Math.min(32, Math.max(20, height * 0.03))
    readonly property real railWidth: Math.min(width >= 1280 ? 500 : 460, width - 2 * padX)
    readonly property string speedUnit: scene ? scene.speedUnit : "kmh"

    readonly property var weatherNames: ({ clear: "Clear", overcast: "Overcast", light_rain: "Light rain", heavy_rain: "Heavy rain", drying: "Drying", dynamic: "Dynamic" })
    readonly property var timeNames: ({ dawn: "Dawn", morning: "Morning", noon: "Noon", midday: "Midday", afternoon: "Afternoon", golden_hour: "Golden hour", dusk: "Dusk", night: "Night" })
    readonly property var classNames: ({ f1: "Open-wheel", gt3: "GT", hypercar: "Hypercar", proto: "Proto", stock: "Stock Car", classic: "Classic", road: "Road", fs: "Formula Student" })
    readonly property var classColours: ({ f1: "pink", gt3: "cyan", hypercar: "azure", proto: "purple", stock: "crimson", classic: "lemon", road: "amber", fs: "green" })
    readonly property var qualityBadges: ({ original: ["Original", "info"], sim: ["Sim grade", "good"], sketchfab: ["Scan", "warn"], mod: ["Mod", "neutral"] })

    /// The panels in the rail's order (LB / RB step through them), their headings and widest sheets (the web's)
    readonly property var panels: ["race", "multiplayer", "circuit", "garage", "conditions", "credits", "mods"]
    readonly property var panelTitles: ({ race: "Race", multiplayer: "Multiplayer", circuit: "Circuit", garage: "Garage", conditions: "Conditions", credits: "Credits", mods: "Mods", car: "Car" })
    readonly property var panelWidths: ({ race: 1000, multiplayer: title.scene.room.status.inLobby ? 1160 : 640, circuit: 1480, garage: 1000, conditions: 1000, credits: 1160, mods: 1000, car: 1480 })
    /// The car browser came back to the garage: the cursor goes to Change car
    property bool backToChangeCar: false
    /// The circuit browser was opened from the room's page, and goes back there
    property bool backToRoom: false
    readonly property real slimWidth: 240

    function railEntry(id, slim) {
        // The car browser is the garage's
        return ({ race: slim ? slimRace : raceRow, multiplayer: slim ? slimMultiplayer : multiplayerRow, circuit: slim ? slimCircuit : circuitRow, garage: slim ? slimGarage : garageRow,
                  car: slim ? slimGarage : garageRow,
                  conditions: slim ? slimConditions : conditionsRow, credits: slim ? slimCredits : creditsRow,
                  mods: slim ? slimMods : modsRow })[id];
    }
    /// The cursor on a panel's entry in the rail shown (in the panel where the rail is hidden)
    function focusEntry(id) {
        if (panel !== "" && !wide) {
            if (!nav.focusZone("panel"))
                panelArea.forceActiveFocus();
            return;
        }
        const entry = railEntry(id, panel !== "");
        if (entry)
            entry.forceActiveFocus();
    }
    function openPanel(id) {
        backToRoom = false;
        panel = id;
        focusEntry(id);
    }
    function closePanel() {
        const from = panel;
        panel = "";
        focusEntry(from);
    }
    /// From the car browser back to the garage, the cursor on Change car
    function toGarage() {
        backToChangeCar = true;
        panel = "garage";
    }
    /// B / Esc: out of the panel to its rail entry, then closed (the car browser to the garage)
    function back() {
        if (panel === "")
            return;
        if (panel === "car") {
            toGarage();
            return;
        }
        if (wide && nav.focusInZone("panel"))
            focusEntry(panel);
        else
            closePanel();
    }
    /// LB / RB: the panel before or after, the cursor on its entry (with none open RB starts at the first, LB the last)
    function cycle(step) {
        const i = panels.indexOf(panel === "car" ? "garage" : panel);
        const from = i >= 0 ? i : step > 0 ? -1 : 0;
        UiSounds.cue("tab", title);
        openPanel(panels[(from + step + panels.length) % panels.length]);
    }

    /// "1.80 km", or in miles
    function lengthText(metres) {
        const km = metres / 1000;
        return speedUnit === "mph" ? (km / 1.609344).toFixed(2) + "\u00a0mi" : km.toFixed(2) + "\u00a0km";
    }

    /// Where the car is framed: right of the rail, from 24 px past it (the web's clear area)
    function frame() {
        if (!scene || !visible)
            return;
        if (!wide) {
            scene.frameTitle(0, 1);
            return;
        }
        const from = Math.min(width - 120, padX + railWidth + 24);
        scene.frameTitle((from + (width - from) / 2) / width - 0.5, (width - from) / width);
    }

    onWidthChanged: frame()
    onVisibleChanged: {
        frame();
        panel = "";
        if (visible)
            drive.forceActiveFocus();
        else
            // A hidden item keeps the focus in Qt Quick: let it go, or its keys (Esc, Enter) never reach the game
            focus = false;
    }
    Component.onCompleted: {
        frame();
        if (visible)
            drive.forceActiveFocus();
    }

    // The scene's left side darkened under the menu: void 97 % → 80 % at 35 % → clear at 70 % (all dimmed when narrow)
    Rectangle {
        anchors.fill: parent
        visible: title.wide
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.void_, 0.97) }
            GradientStop { position: 0.35; color: Theme.alpha(Theme.void_, 0.80) }
            GradientStop { position: 0.70; color: "transparent" }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: !title.wide
        color: Theme.alpha(Theme.void_, 0.8)
    }

    FocusNav {
        id: nav

        root: title
        enabled: title.visible && title.activeFocus
        autoFocus: false
        onStart: {
            if (title.panel === "") {
                UiSounds.cue("start", drive);
                title.scene.drive();
            } else if (title.panel === "race") {
                UiSounds.cue("start", drive);
                title.scene.startRace();
            }
        }
        // A browser steps back inside itself first, takes the arrows at its edges, and has F / X and / / Y
        onBack: {
            const browser = panelLoader.item;
            if (!(browser && browser.goBack && browser.goBack()))
                title.back();
        }
        moveHandler: dir => {
            const browser = panelLoader.item;
            return !!(browser && browser.move && browser.move(dir));
        }
        onAlt: {
            const browser = panelLoader.item;
            if (browser && browser.focusSearch)
                browser.focusSearch();
        }
        onSecondary: {
            const browser = panelLoader.item;
            if (browser && browser.star)
                browser.star();
        }
        onPreviousTab: title.cycle(-1)
        onNextTab: title.cycle(1)
    }

    // The logo, and the input in use
    Item {
        id: header

        x: title.padX
        y: title.padTop
        width: title.width - 2 * title.padX
        height: logo.height

        Logo {
            id: logo

            size: "md"
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: Navigation.mode === "pad" ? "controller" : "keyboard"
                size: 16
                colour: Theme.fog
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                role: "rowLabel"
                size: 13
                lineHeightFactor: 1.5
                color: Theme.fog
                text: Navigation.mode === "pad" ? "Controller" : "Keyboard"
            }
        }
    }

    // What the menu has, bottom left
    Column {
        id: rail

        x: title.padX
        y: footer.y - title.gap - height
        width: title.railWidth
        spacing: 20
        visible: title.panel === ""
        Nav.zone: "rail"

        HeroAction {
            id: drive

            objectName: "driveAction"
            width: parent.width
            label: "Drive"
            detail: title.scene.driveWaits ? "Loading…" : title.firstRun ? "Quick setup" : ""
            focus: true
            Nav.entry: true
            sound: "start"
            onClicked: title.scene.drive()
        }
        Row {
            width: parent.width
            spacing: 4

            RailRow {
                id: raceRow

                objectName: "railRace"
                width: (parent.width - parent.spacing) / 2
                // As high as its neighbour, or Down stops at that one first
                height: Math.max(implicitHeight, careerRow.implicitHeight)
                size: "md"
                alignTop: true
                icon: "race"
                label: "Race AI"
                detail: {
                    const s = title.scene.settingValues;
                    const length = s["race.length"] === "time" ? s["race.minutes"] + " min" : s["race.laps"] === 1 ? "1 lap" : s["race.laps"] + " laps";
                    return s["race.opponents"] + " AI · " + length;
                }
                onClicked: title.openPanel("race")
            }
            RailRow {
                id: careerRow

                objectName: "railCareer"
                width: raceRow.width
                height: raceRow.height
                size: "md"
                alignTop: true
                icon: "challenge"
                label: "Career"
                detail: title.scene.careers.status
                onClicked: title.careerAsked()
            }
        }
        Row {
            width: parent.width
            spacing: 4

            RailRow {
                id: multiplayerRow

                objectName: "railMultiplayer"
                width: raceRow.width
                height: Math.max(implicitHeight, telemetryRow.implicitHeight)
                size: "md"
                alignTop: true
                icon: "multiplayer"
                label: "Multiplayer"
                detail: title.scene.room.status.inLobby ? "Room " + title.scene.room.status.code : "Private rooms"
                badge: title.scene.room.players.length > 1 ? title.scene.room.players.length + " in lobby" : ""
                onClicked: title.openPanel("multiplayer")
            }
            RailRow {
                id: telemetryRow

                objectName: "railTelemetry"
                width: raceRow.width
                height: multiplayerRow.height
                size: "md"
                alignTop: true
                icon: "lapTimes"
                label: "Lap telemetry"
                detail: title.scene.personalBest.time !== undefined ? "Best " + title.scene.personalBest.time : ""
                onClicked: title.telemetryAsked()
            }
        }

        Column {
            width: parent.width
            spacing: 12

            Grid {
                id: grid

                width: parent.width
                columns: 2
                columnSpacing: 4
                rowSpacing: 4

                readonly property real cell: (width - columnSpacing) / 2

                RailRow {
                    id: circuitRow

                    objectName: "railCircuit"
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "circuit"
                    label: "Circuit"
                    detail: (title.circuit.name || "") + " · " + title.lengthText(title.circuit.lengthM || 0)
                    onClicked: title.openPanel("circuit")
                }
                RailRow {
                    id: garageRow

                    objectName: "railGarage"
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "garage"
                    label: "Garage"
                    detail: (title.car.title || "") + (title.car.tyres ? " · " + title.car.tyres : "")
                    onClicked: title.openPanel("garage")
                }
                RailRow {
                    id: conditionsRow

                    objectName: "railConditions"
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "conditions"
                    label: "Conditions"
                    detail: [title.weatherNames[title.scene.weather], title.timeNames[title.scene.timeOfDay]].filter(Boolean).join(" · ")
                    onClicked: title.openPanel("conditions")
                }
                RailRow {
                    id: settingsRow

                    objectName: "railSettings"
                    width: grid.cell
                    size: "md"
                    alignTop: true
                    icon: "settings"
                    label: "Settings"
                    onClicked: title.settingsAsked()
                }
            }

            // The links under the grid, below a hairline
            Item {
                width: parent.width
                height: links.height

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Flow {
                    id: links

                    width: parent.width
                    spacing: 2
                    topPadding: 11

                    RailRow {
                        id: creditsRow

                        objectName: "railCredits"
                        size: "sm"
                        icon: "credits"
                        label: "Credits"
                        onClicked: title.openPanel("credits")
                    }
                    RailRow {
                        id: modsRow

                        objectName: "railMods"
                        size: "sm"
                        icon: "mods"
                        label: "Mods"
                        // How many packages are switched on, when there are any
                        badge: title.scene.mods.on > 0 ? title.scene.mods.on + " on" : ""
                        onClicked: title.openPanel("mods")
                    }
                    RailRow {
                        size: "sm"
                        icon: "leave"
                        label: "Quit"
                        onClicked: title.scene.quit()
                    }
                }
            }
        }
    }

    // Up next: what Drive starts
    Sheet {
        id: upNext

        x: title.width - title.padX - width
        y: footer.y - title.gap - height
        width: Math.min(380, title.width - 2 * title.padX)
        visible: title.wide && title.height >= 560 && title.panel === ""

        Column {
            width: parent.width
            spacing: 16

            Row {
                width: parent.width
                spacing: 16

                TrackOutline {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 104
                    height: 84
                    map: title.circuit.outline || ({})
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 104 - 16
                    spacing: 4

                    UiText {
                        width: parent.width
                        role: "h3"
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        text: title.circuit.name || ""
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        text: [title.circuit.layout, title.circuit.city].filter(Boolean).join(" · ")
                    }
                    Row {
                        UiText {
                            role: "hint"
                            font.family: Theme.mono
                            color: Theme.fog
                            text: title.lengthText(title.circuit.lengthM || 0)
                        }
                        UiText {
                            role: "hint"
                            text: " · "
                        }
                        UiText {
                            role: "hint"
                            font.family: Theme.mono
                            color: Theme.fog
                            text: String(title.circuit.turns || 0)
                        }
                        UiText {
                            role: "hint"
                            text: (title.circuit.turns === 1 ? " turn" : " turns")
                        }
                    }
                    Item {
                        width: 1
                        height: 4
                        visible: quality.visible
                    }
                    Badge {
                        id: quality

                        readonly property var look: title.qualityBadges[title.circuit.quality || ""]

                        visible: look !== undefined
                        text: look ? look[0] : ""
                        tone: look ? look[1] : "neutral"
                        size: "sm"
                        dot: "still"
                    }
                }
            }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }

            // Each cell at its laid-out height (a UiText's implicit height adds its top padding to its lines)
            GridLayout {
                width: parent.width
                columns: 2
                columnSpacing: 16
                rowSpacing: 10

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Car"
                }
                // The class tag, then the name right-aligned on up to two lines, both centred on the row
                Item {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    height: Math.max(carTitle.height, classTag.height)

                    UiText {
                        id: carTitle

                        x: parent.width - width
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - classTag.width - 8)
                        role: "rowLabel"
                        size: 14
                        lineHeightFactor: 1.5
                        horizontalAlignment: Text.AlignRight
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        text: title.car.title || ""
                    }
                    Badge {
                        id: classTag

                        x: carTitle.x - 8 - width
                        anchors.verticalCenter: parent.verticalCenter
                        text: title.classNames[title.car.classId] || "Road"
                        colour: title.classColours[title.car.classId] || "amber"
                        size: "sm"
                    }
                }

                UiText {
                    Layout.preferredHeight: height
                    visible: livery.visible
                    role: "hint"
                    text: "Livery"
                }
                Row {
                    Layout.preferredHeight: height
                    id: livery

                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    layoutDirection: Qt.RightToLeft
                    visible: (title.car.livery || "") !== ""
                    spacing: 8

                    UiText {
                        anchors.verticalCenter: parent.verticalCenter
                        role: "rowLabel"
                        size: 14
                        lineHeightFactor: 1.5
                        text: title.car.livery || ""
                    }
                    Swatch {
                        anchors.verticalCenter: parent.verticalCenter
                        colours: title.car.swatch || []
                    }
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Assists"
                }
                UiText {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    role: "rowLabel"
                    size: 14
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    text: "TC + ABS"
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "HUD"
                }
                UiText {
                    Layout.preferredHeight: height
                    Layout.fillWidth: true
                    role: "rowLabel"
                    size: 14
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    text: Layouts.layouts.find(l => l.id === Layouts.shown(title.scene.settingValues["hud.preset"])).label
                }

                UiText {
                    Layout.preferredHeight: height
                    role: "hint"
                    text: "Personal best"
                }
                UiText {
                    Layout.preferredHeight: height
                    readonly property var best: title.scene ? title.scene.personalBest : ({})
                    readonly property bool none: best.time === undefined

                    objectName: "titleBest"

                    Layout.fillWidth: true
                    role: none ? "rowLabel" : "data"
                    size: 14
                    weight: 600
                    lineHeightFactor: 1.5
                    horizontalAlignment: Text.AlignRight
                    color: none || best.older ? Theme.fog : Theme.chalk
                    text: none ? "No time yet" : (best.older ? "Old physics  " : "") + best.time
                }
            }
        }
    }

    // Beside an open panel: Drive and the panels' entries, labels only
    Column {
        id: slimRail

        x: title.padX
        y: header.y + header.height + title.gap
        width: title.slimWidth
        spacing: 2
        visible: title.panel !== "" && title.wide
        Nav.zone: "rail"

        HeroAction {
            objectName: "slimDrive"
            width: parent.width
            size: "slim"
            label: "Drive"
            sound: "start"
            onClicked: title.scene.drive()
        }
        SlimRow {
            id: slimRace

            objectName: "slimRace"
            panelId: "race"
            icon: "race"
        }
        SlimRow {
            id: slimMultiplayer

            objectName: "slimMultiplayer"
            panelId: "multiplayer"
            icon: "multiplayer"
        }
        SlimRow {
            id: slimCircuit

            objectName: "slimCircuit"
            panelId: "circuit"
            icon: "circuit"
        }
        SlimRow {
            id: slimGarage

            objectName: "slimGarage"
            panelId: "garage"
            icon: "garage"
        }
        SlimRow {
            id: slimConditions

            objectName: "slimConditions"
            panelId: "conditions"
            icon: "conditions"
        }
        RailRow {
            objectName: "slimSettings"
            width: slimRail.width
            size: "md"
            tone: "slate"
            icon: "settings"
            label: "Settings"
            onClicked: title.settingsAsked()
        }
        Item {
            width: 1
            height: 12
        }
        SlimRow {
            id: slimCredits

            objectName: "slimCredits"
            panelId: "credits"
            icon: "credits"
        }
        SlimRow {
            id: slimMods

            objectName: "slimMods"
            panelId: "mods"
            icon: "mods"
        }
    }

    // The open panel on its sheet
    FocusScope {
        id: panelArea

        readonly property real startY: title.wide ? slimRail.y : header.y + header.height + title.gap

        objectName: "panelArea"
        x: title.wide ? title.padX + title.slimWidth + 28 : title.padX
        y: startY
        width: Math.min(title.panelWidths[title.panel] || 1160, title.width - x - title.padX)
        height: panelFrame.height
        visible: title.panel !== ""
        Nav.zone: "panel"

        PanelFrame {
            id: panelFrame

            objectName: "panelFrame"
            width: parent.width
            height: implicitHeight
            room: footer.y - title.gap - panelArea.startY
            title: title.panelTitles[title.panel] || ""
            footer: title.panel === "race" && panelLoader.item ? panelLoader.item.footer : null
            onFooterItemChanged: if (footerItem && panelLoader.item && title.panel === "race")
                panelLoader.item.bar = footerItem
            onClose: title.closePanel()

            Loader {
                id: panelLoader

                width: parent.width
                sourceComponent: ({ race: racePanel, multiplayer: multiplayerPanel, circuit: circuitPanel, garage: garagePanel, conditions: conditionsPanel, credits: creditsPanel, mods: modsPanel,
                                    car: carPanel })[title.panel] || null
            }
        }
    }

    Component {
        id: racePanel

        RacePanel {
            width: parent ? parent.width : 0
            scene: title.scene
            circuit: title.circuit
            car: title.car
            conditions: [title.weatherNames[title.scene.weather], title.timeNames[title.scene.timeOfDay]].filter(Boolean).join(" · ")
            onOpened: panel => title.openPanel(panel)
        }
    }
    Component {
        id: multiplayerPanel

        RoomPage {
            width: parent ? parent.width : 0
            scene: title.scene
            picksCircuit: true
            onCircuitAsked: {
                title.openPanel("circuit");
                title.backToRoom = true;
            }
            onProfileAsked: title.profileAsked()
        }
    }
    Component {
        id: circuitPanel

        ContentBrowser {
            objectName: "circuitBrowser"
            id: circuits

            model: title.scene.circuitBrowser

            // Chosen for the room: back to it
            Connections {
                target: title.scene.circuitBrowser
                function onRan() {
                    if (title.backToRoom)
                        title.openPanel("multiplayer");
                }
            }
            label: "Circuits"
            searchPlaceholder: "Circuits, countries, layouts"
            room: panelFrame.bodyRoom
            qualityBadges: title.qualityBadges
        }
    }
    Component {
        id: carPanel

        ContentBrowser {
            objectName: "carBrowser"
            model: title.scene.carBrowser
            label: "Cars"
            searchPlaceholder: "Cars, classes, years"
            room: panelFrame.bodyRoom
            classNames: title.classNames
            classColours: title.classColours
            qualityBadges: title.qualityBadges

            // Chosen: back to the garage, as the web's
            Connections {
                target: title.scene.carBrowser
                function onRan() {
                    title.toGarage();
                }
            }
        }
    }
    Component {
        id: garagePanel

        GaragePanel {
            scene: title.scene
            car: title.car
            qualityBadges: title.qualityBadges
            onOpenSettings: title.settingsAsked()
            className: title.classNames[title.car.classId] || "Road"
            classColour: title.classColours[title.car.classId] || "amber"
            onChangeCar: title.openPanel("car")
            Component.onCompleted: {
                if (title.backToChangeCar) {
                    title.backToChangeCar = false;
                    focusChangeCar();
                }
            }
        }
    }
    Component {
        id: conditionsPanel

        ConditionsSheet {
            width: parent ? parent.width : 0
            scene: title.scene
        }
    }
    Component {
        id: creditsPanel

        CreditsPanel {
            shipped: title.scene.mods.shippedCredits
        }
    }
    Component {
        id: modsPanel

        ModsPanel {
            width: parent ? parent.width : 0
            mods: title.scene.mods
            onRestart: title.scene.restartProgram()
        }
    }

    // The prompts on the left, the links out on the right
    Item {
        id: footer

        x: title.padX
        y: title.height - title.padBottom - height
        width: title.width - 2 * title.padX
        height: 13 + line

        readonly property real line: Math.max(prompts.height, outLinks.height, player.visible ? player.height : 0)

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }
        PromptBar {
            id: prompts

            y: 13 + (footer.line - height) / 2
            width: parent.width - outLinks.width - 24 - (player.visible ? player.width + 24 : 0)
            rule: false
            prompts: {
                const list = [{ action: "move", label: "Move" }, { action: "select", label: "Select" }];
                if (title.panel !== "")
                    list.push({ action: "back", label: "Back" }, { action: "tabs", label: "Switch" });
                else if (Navigation.mode === "pad")
                    list.push({ action: "start", label: "Drive" });
                return list;
            }
        }
        // What plays, the next piece and off (the web's TitleMusic); a piece just switched off stays as a way back
        Row {
            id: player

            readonly property QtObject music: title.scene.music

            objectName: "titleMusic"
            anchors.right: parent.right
            y: 13 + (footer.line - height) / 2
            spacing: 4
            visible: music.available && (music.off ? music.tracks.length > 0 : music.title !== "")

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "music"
                size: 16
                colour: Theme.slate
            }
            UiText {
                objectName: "titleMusicName"
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 4
                width: Math.min(implicitWidth, 240)
                size: 13
                weight: player.music.off ? 400 : 600
                lineHeightFactor: 1.375
                elide: Text.ElideRight
                color: player.music.off ? Theme.slate : Theme.fog
                text: player.music.off ? "Music off" : player.music.title
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                leftPadding: 4
                rightPadding: 4
                visible: !player.music.off && text !== ""
                size: 13
                lineHeightFactor: 1.375
                color: Theme.slate
                text: player.music.composer
            }
            IconButton {
                objectName: "titleNextTrack"
                visible: !player.music.off
                size: "sm"
                icon: "skip"
                label: "Next track"
                onClicked: player.music.next()
            }
            IconButton {
                objectName: "titleMusicSwitch"
                size: "sm"
                icon: player.music.off ? "mute" : "volume"
                label: player.music.off ? "Turn music on" : "Turn music off"
                onClicked: title.scene.setSettings({ "audio.musicMuted": !player.music.off })
            }
        }
        Row {
            id: outLinks

            anchors.right: player.visible ? player.left : parent.right
            anchors.rightMargin: player.visible ? 24 : 0
            y: 13 + (footer.line - height) / 2
            spacing: 20

            Repeater {
                model: [["LibreCorsa", "https://librecorsa.org"],
                        ["GitHub", "https://github.com/escarneiro/librecorsa-desktop"]]

                delegate: UiText {
                    id: link

                    required property var modelData

                    role: "rowLabel"
                    size: 13
                    lineHeightFactor: 1.5
                    color: linkMouse.containsMouse ? Theme.chalk : Theme.slate
                    font.underline: true
                    text: modelData[0]

                    MouseArea {
                        id: linkMouse

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            UiSounds.cue("confirm", link);
                            Qt.openUrlExternally(link.modelData[1]);
                        }
                    }
                }
            }
        }
    }

    // A panel's entry in the slim rail: the label alone, slate until chosen
    component SlimRow: RailRow {
        property string panelId

        width: slimRail.width
        size: "md"
        tone: "slate"
        label: title.panelTitles[panelId]
        chosen: title.panel === panelId || (panelId === "garage" && title.panel === "car")
        onClicked: title.openPanel(panelId)
    }
}
