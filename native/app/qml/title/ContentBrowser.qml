pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native
import "../ui"

// A content browser (the web's ContentBrowser): search, filters and sort in one bar, a scrolling wall of picture
// tiles under group headings, and the detail pane with the main action; the count and the prompts under them. Its
// lists are a BrowserModel's (browser_model.hpp); `cars` or `venues` says how a card and the detail are drawn.
//
// Keys and pad: the arrows walk the wall, up into the bar, right off its edge into the detail pane; Enter or A on a
// card shows it in the pane and goes to its main action; Esc or B in the pane goes back to the card (goBack), then
// the screen's own Back. F or X stars, / or Y searches.
FocusScope {
    id: browser

    required property QtObject model
    property string label
    property string searchPlaceholder
    /// How tall it may be: the wall and the pane take what the bar and the footer leave, as the web's
    /// max(380, min(760, 100vh - 300)) within it
    property real room: 760
    readonly property real bodyHeight: Math.max(300, Math.min(760, room - bar.height - foot.height - 32))
    /// The title screen's class and quality looks
    property var classNames: ({})
    property var classColours: ({})
    property var qualityBadges: ({})

    readonly property bool cars: model.kind === "cars"
    readonly property bool pad: Navigation.mode === "pad"
    readonly property real detailWidth: width >= 1180 ? 340 : 300
    /// Above the cards, in the wall's own coordinates: where the arrows go up into the bar
    readonly property var detail: model.detail

    /// The selected card's tile, if it is drawn
    function tileOf(id) {
        return wall.tiles[id] || null;
    }
    /// The detail pane's main button, or its first part when that is off
    function focusDetail() {
        if (primary.visible && primary.enabled)
            primary.forceActiveFocus();
        else
            starButton.forceActiveFocus();
    }
    /// Shows the card in the pane; the keys and a pad are taken to its main action
    function choose(id) {
        model.select(id);
        if (Navigation.mode !== "pointer")
            focusDetail();
    }
    function focusGrid() {
        const tile = tileOf(model.selectedId) || wall.firstTile();
        if (tile)
            tile.forceActiveFocus();
        return tile !== null;
    }
    function focusSearch() {
        search.takeFocus();
    }
    /// F or X: the focused card, or the one in the pane
    function star() {
        const focused = wall.focusedId();
        const id = focused !== "" ? focused : model.selectedId;
        if (id !== "")
            model.toggleFavorite(id);
    }
    /// Esc or B: from the pane back to its card
    /// @returns whether it went somewhere
    function goBack() {
        if (pane.activeFocus) {
            focusGrid();
            return true;
        }
        return false;
    }
    /// The arrows: right off the wall's edge into the pane, left out of the pane back to the card
    function move(dir) {
        if (dir === "left" && (primary.activeFocus || (starButton.activeFocus && !primary.visible)))
            return focusGrid();
        if (wall.focusedId() !== "" && dir === "right" && wall.lastInRow())
            return focusDetail(), true;
        return false;
    }
    /// The screen opened: no search or picks, the card in use in the pane (where the cursor goes into it)
    Component.onCompleted: model.reset()

    implicitHeight: bar.height + 16 + bodyHeight + 16 + foot.height

    Keys.onPressed: e => {
        if (e.isAutoRepeat || (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
            return;
        if (e.key === Qt.Key_F && !search.cursor) {
            browser.star();
            e.accepted = true;
        } else if (e.key === Qt.Key_Slash && !search.cursor) {
            browser.focusSearch();
            e.accepted = true;
        }
    }

    // Search, filters and sort
    Flow {
        id: bar

        width: parent.width
        spacing: 12
        Nav.zone: "browser-filters"

        TextField {
            id: search

            objectName: "browserSearch"
            width: Math.max(220, browser.width - filterRow.width - 12)
            label: "Search"
            icon: "search"
            placeholder: browser.searchPlaceholder
            onTextChanged: {
                browser.model.query = text;
                wall.contentY = 0;
            }
            Keys.onReturnPressed: browser.focusGrid()
            Keys.onEnterPressed: browser.focusGrid()
            Keys.onEscapePressed: e => {
                // The first Esc clears the search; the next one leaves the field
                if (text !== "") {
                    text = "";
                    e.accepted = true;
                } else {
                    e.accepted = false;
                }
            }

            Connections {
                target: browser.model
                function onChanged() {
                    if (search.text !== browser.model.query)
                        search.text = browser.model.query;
                }
            }
        }
        Row {
            id: filterRow

            spacing: 12

            Repeater {
                model: browser.model.filterGroups

                delegate: Column {
                    id: field

                    required property var modelData
                    readonly property var choice: browser.model.filterChoices[modelData.id] || ({})

                    spacing: 6

                    UiText {
                        role: "fieldLabel"
                        text: field.modelData.label
                    }
                    Select {
                        objectName: "filter:" + field.modelData.id
                        width: 190
                        options: field.choice.options || []
                        value: field.choice.value || ""
                        onChosen: id => browser.model.pick(field.modelData.id, id)
                    }
                }
            }
            Column {
                spacing: 6
                visible: browser.model.sorts.length > 1

                UiText {
                    role: "fieldLabel"
                    text: "Sort"
                }
                Select {
                    objectName: "browserSort"
                    width: 170
                    options: browser.model.sorts
                    value: browser.model.sortId
                    onChosen: id => browser.model.sortId = id
                }
            }
        }
    }

    // The wall
    Flickable {
        id: wall

        /// Each drawn tile by its card's id
        property var tiles: ({})
        readonly property int columns: Math.max(2, Math.floor((width + 12) / 252))
        readonly property real tileWidth: (width - 12 * (columns - 1)) / columns

        function firstTile() {
            const g = browser.model.groups;
            return g.length && g[0].runs.length && g[0].runs[0].ids.length ? tiles[g[0].runs[0].ids[0]] || null : null;
        }
        function focusedId() {
            for (const id in tiles)
                if (tiles[id] && tiles[id].activeFocus)
                    return id;
            return "";
        }
        /// The focused tile has nothing right of it in its row
        function lastInRow() {
            const id = focusedId();
            const tile = tiles[id];
            if (!tile)
                return false;
            const at = tile.mapToItem(wall.contentItem, 0, 0);
            for (const other in tiles) {
                const t = tiles[other];
                if (!t || t === tile)
                    continue;
                const p = t.mapToItem(wall.contentItem, 0, 0);
                if (Math.abs(p.y - at.y) < 4 && p.x > at.x + 2)
                    return false;
            }
            return true;
        }

        objectName: "browserWall"
        y: bar.height + 16
        width: browser.width - browser.detailWidth - 16
        height: browser.bodyHeight
        contentHeight: wallColumn.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Nav.zone: "browser-grid"
        Controls.ScrollBar.vertical: Controls.ScrollBar {
            policy: wall.contentHeight > wall.height ? Controls.ScrollBar.AsNeeded : Controls.ScrollBar.AlwaysOff
        }

        Column {
            id: wallColumn

            width: wall.width
            spacing: 20

            Repeater {
                model: browser.model.groups

                delegate: Column {
                    id: group

                    required property var modelData

                    width: wallColumn.width
                    spacing: 10

                    Row {
                        visible: group.modelData.label !== ""
                        spacing: 10

                        UiText {
                            role: "h3"
                            text: group.modelData.label
                        }
                        UiText {
                            anchors.baseline: parent.children[0].baseline
                            role: "mono"
                            size: 12
                            color: Theme.slate
                            text: String(group.modelData.count)
                        }
                    }
                    Repeater {
                        model: group.modelData.runs

                        delegate: Column {
                            id: run

                            required property var modelData

                            width: group.width
                            spacing: 8

                            UiText {
                                visible: run.modelData.key !== ""
                                role: "mono"
                                size: 12
                                color: Theme.fog
                                text: run.modelData.key
                            }
                            Grid {
                                columns: wall.columns
                                columnSpacing: 12
                                rowSpacing: 12

                                Repeater {
                                    model: run.modelData.ids

                                    delegate: CardTile {}
                                }
                            }
                        }
                    }
                }
            }
        }

        // Nothing to show
        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 420)
            spacing: 14
            visible: browser.model.groups.length === 0

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: browser.model.filtered ? "search" : "browse"
                size: 28
                colour: Theme.slate
            }
            UiText {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                role: "body"
                text: browser.model.emptyText
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: browser.model.filtered
                size: "sm"
                text: "Clear search and filters"
                onClicked: {
                    browser.model.clearAll();
                    search.text = "";
                }
            }
        }
    }

    // Detail
    FocusScope {
        id: pane

        objectName: "browserDetail"
        x: browser.width - width
        y: wall.y
        width: browser.detailWidth
        height: browser.bodyHeight
        Nav.zone: "browser-detail"

        Rectangle {
            anchors.fill: parent
            radius: Theme.cardRadius
            color: Theme.alpha(Theme.carbon, 0.8)
            border.width: 1
            border.color: Theme.white(0.07)
        }

        Flickable {
            id: paneScroll

            x: 18
            y: 18
            width: parent.width - 36
            height: actions.y - 18 - 12
            contentHeight: paneColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            visible: browser.detail.id !== undefined

            Column {
                id: paneColumn

                width: paneScroll.width
                spacing: 16

                // The picture: the car, or the layout's outline
                Well {
                    width: parent.width
                    height: Math.round(width * 9 / 16)

                    Image {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: browser.cars && status === Image.Ready
                        source: browser.cars ? (browser.detail.picture || "") : ""
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        mipmap: true
                    }
                    TrackOutline {
                        anchors.fill: parent
                        anchors.margins: 12
                        visible: !browser.cars && browser.detail.outline !== undefined && browser.detail.outline !== null
                        map: browser.detail.outline || ({})
                    }
                    Icon {
                        anchors.centerIn: parent
                        visible: browser.cars ? !browser.detail.picture : !browser.detail.outline
                        name: browser.cars ? "car" : "trackCircuit"
                        size: 32
                        colour: Theme.slate
                    }
                }

                Column {
                    width: parent.width
                    spacing: 6

                    UiText {
                        objectName: "detailTitle"
                        width: parent.width
                        role: "h3"
                        wrapMode: Text.WrapAnywhere
                        text: browser.detail.title || ""
                    }
                    UiText {
                        width: parent.width
                        role: "body"
                        wrapMode: Text.Wrap
                        visible: text !== ""
                        text: browser.cars ? (browser.detail.facts || "") : (browser.detail.place || "")
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        wrapMode: Text.Wrap
                        visible: !browser.cars
                        text: browser.detail.facts || ""
                    }
                    Flow {
                        width: parent.width
                        topPadding: 4
                        spacing: 6

                        Badge {
                            visible: browser.cars
                            text: browser.classNames[browser.detail.classId] || "Road"
                            colour: browser.classColours[browser.detail.classId] || "amber"
                            size: "sm"
                        }
                        QualityBadge {
                            quality: browser.detail.quality || ""
                        }
                        Repeater {
                            model: browser.cars ? [] : (browser.detail.types || [])

                            delegate: Badge {
                                required property var modelData

                                text: modelData.label
                                icon: modelData.id === "hillclimb" ? "trackHillClimb" : "trackCircuit"
                                size: "sm"
                            }
                        }
                    }
                }

                // A venue's layouts
                Column {
                    width: parent.width
                    spacing: 8
                    visible: !browser.cars && (browser.detail.layoutOptions || []).length > 1

                    UiText {
                        role: "fieldLabel"
                        text: "Layout"
                    }
                    // The web's LayoutChoice: a segmented row for two, a list for more
                    Segmented {
                        objectName: "layoutChoice"
                        width: parent.width
                        visible: (browser.detail.layoutOptions || []).length <= 2
                        fill: true
                        size: "sm"
                        options: visible ? browser.detail.layoutOptions : []
                        value: browser.detail.layoutId || ""
                        onChosen: id => browser.model.setLayout(browser.detail.id, id)
                    }
                    Select {
                        objectName: "layoutList"
                        width: parent.width
                        visible: (browser.detail.layoutOptions || []).length > 2
                        options: visible ? browser.detail.layoutOptions : []
                        value: browser.detail.layoutId || ""
                        onChosen: id => browser.model.setLayout(browser.detail.id, id)
                    }
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.Wrap
                    visible: browser.detail.pointToPoint === true
                    text: "Point-to-point timed run. Solo only."
                }

                // A car's liveries, as its package lists them
                Column {
                    width: parent.width
                    spacing: 8
                    visible: browser.cars

                    Repeater {
                        model: browser.cars ? (browser.detail.skins || []) : []

                        delegate: Row {
                            id: skin

                            required property var modelData

                            spacing: 8

                            Swatch {
                                anchors.verticalCenter: parent.verticalCenter
                                colours: skin.modelData.swatch
                            }
                            UiText {
                                anchors.verticalCenter: parent.verticalCenter
                                role: "hint"
                                color: Theme.fog
                                text: skin.modelData.name
                            }
                        }
                    }
                    UiText {
                        width: parent.width
                        role: "hint"
                        wrapMode: Text.Wrap
                        text: (browser.detail.skins || []).length > 0
                              ? "Driven in its first livery: choosing another comes later in this version."
                              : "Driven in its factory livery."
                    }
                }

                // Who made it
                UiText {
                    objectName: "detailCredit"
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.Wrap
                    visible: text !== ""
                    color: creditMouse.containsMouse ? Theme.chalk : Theme.slate
                    font.underline: (browser.detail.creditUrl || "") !== ""
                    text: browser.detail.credit || ""

                    MouseArea {
                        id: creditMouse

                        anchors.fill: parent
                        enabled: (browser.detail.creditUrl || "") !== ""
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Qt.openUrlExternally(browser.detail.creditUrl)
                    }
                }
            }
        }

        UiText {
            x: 18
            y: 18
            width: parent.width - 36
            role: "body"
            wrapMode: Text.Wrap
            visible: browser.detail.id === undefined
            text: browser.model.noDetailText
        }

        // The main action and the star
        Item {
            id: actions

            readonly property var act: browser.detail.action || ({})

            y: parent.height - height
            width: parent.width
            height: actionColumn.height + 24
            visible: browser.detail.id !== undefined

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Column {
                id: actionColumn

                x: 12
                y: 12
                width: parent.width - 24 - starButton.width - 8
                spacing: 8

                Row {
                    width: parent.width
                    spacing: 8
                    visible: (actions.act.note || "") !== ""

                    Icon {
                        y: 2
                        name: "locked"
                        size: 12
                        colour: Theme.slate
                    }
                    UiText {
                        width: parent.width - 20
                        role: "hint"
                        wrapMode: Text.Wrap
                        text: actions.act.note || ""
                    }
                }
                // The one in use: a status with a check, not a button
                Rectangle {
                    objectName: "detailCurrent"
                    width: parent.width
                    height: 52
                    radius: Theme.rowRadius
                    color: Theme.titanium
                    visible: actions.act.current === true

                    Row {
                        anchors.centerIn: parent
                        spacing: 10

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "check"
                            size: 18
                            colour: Theme.chalk
                        }
                        UiText {
                            anchors.verticalCenter: parent.verticalCenter
                            role: "title"
                            size: 16
                            color: Theme.fog
                            text: actions.act.label || ""
                        }
                    }
                }
                Button {
                    id: primary

                    objectName: "detailAction"
                    width: parent.width
                    visible: actions.act.current !== true
                    enabled: actions.act.disabled !== true
                    variant: "primary"
                    size: "lg"
                    text: actions.act.label || ""
                    prompt: enabled && !browser.pad ? "Enter" : ""
                    padPrompt: enabled ? "a" : ""
                    onClicked: browser.model.run(browser.detail.id)
                }
            }
            IconButton {
                id: starButton

                objectName: "detailStar"
                x: parent.width - 12 - width
                y: actionColumn.y + actionColumn.height - height - (primary.visible ? (primary.height - height) / 2 : 6)
                variant: "secondary"
                icon: browser.detail.favorite ? "favouriteOn" : "favourite"
                label: browser.detail.favorite ? "Remove from favourites" : "Add to favourites"
                onClicked: browser.model.toggleFavorite(browser.detail.id)
            }
        }
    }

    // The count, and the prompts
    Item {
        id: foot

        y: wall.y + wall.height + 16
        width: parent.width
        height: Math.max(count.height, prompts.height)

        UiText {
            id: count

            objectName: "browserCount"
            anchors.verticalCenter: parent.verticalCenter
            role: "hint"
            text: browser.model.shownOf
        }
        PromptBar {
            id: prompts

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - count.width - 24)
            rule: false
            prompts: [{ action: "select", label: "Details" },
                      { action: "select", key: "F", pad: "x", label: "Favourite" },
                      { action: "select", key: "/", pad: "y", label: "Search" }]
        }
    }

    // A card on the wall
    component CardTile: MediaTile {
        id: tile

        required property string modelData
        readonly property var card: browser.model.cards[modelData] || ({})

        objectName: "card:" + modelData
        width: wall.tileWidth
        title: card.title || ""
        meta: card.meta || ""
        titleLines: 2
        chosen: modelData === browser.model.selectedId
        Nav.entry: chosen
        onSelected: browser.choose(tile.modelData)
        onDoubleClicked: browser.model.run(tile.modelData)
        // The arrows and a pad show what they land on; the mouse only by clicking
        onActiveFocusChanged: {
            if (activeFocus && Navigation.mode !== "pointer" && !chosen)
                browser.model.select(tile.modelData);
        }
        Component.onCompleted: {
            const next = Object.assign({}, wall.tiles);
            next[modelData] = tile;
            wall.tiles = next;
        }
        Component.onDestruction: {
            if (wall.tiles[modelData] === tile) {
                const next = Object.assign({}, wall.tiles);
                delete next[modelData];
                wall.tiles = next;
            }
        }

        media: [
            Image {
                // The web's p-2.5 pt-9: the car under the badges
                x: 10
                y: 36
                width: tile.width - 2 * tile.edge - 20
                height: tile.frameHeight - 46
                visible: browser.cars && status === Image.Ready
                source: browser.cars ? (tile.card.picture || "") : ""
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                mipmap: true
            },
            TrackOutline {
                x: 16
                y: 36
                width: tile.width - 2 * tile.edge - 32
                height: tile.frameHeight - 52
                visible: !browser.cars && tile.card.outline !== undefined && tile.card.outline !== null
                map: tile.card.outline || ({})
            },
            Icon {
                x: (tile.width - 2 * tile.edge - width) / 2
                y: (tile.frameHeight - height) / 2 + 12
                visible: browser.cars ? !tile.card.picture : !tile.card.outline
                name: browser.cars ? "car" : "trackCircuit"
                size: 28
                colour: Theme.slate
            }
        ]
        overlay: Badge {
            visible: tile.card.inUse === true
            text: "In use"
            variant: "solid"
            icon: "check"
            size: "sm"
        }
        action: IconButton {
            // A pointer's shortcut: the keys and a pad star with F and X
            size: "sm"
            variant: "secondary"
            activeFocusOnTab: false
            focusPolicy: Qt.NoFocus
            Nav.skip: true
            icon: tile.card.favorite ? "favouriteOn" : "favourite"
            label: tile.card.favorite ? "Remove from favourites" : "Add to favourites"
            onClicked: browser.model.toggleFavorite(tile.modelData)
        }

        Badge {
            visible: browser.cars
            text: browser.classNames[tile.card.classId] || "Road"
            colour: browser.classColours[tile.card.classId] || "amber"
            size: "sm"
        }
        QualityBadge {
            quality: tile.card.quality || ""
        }
        Badge {
            visible: tile.card.hillclimb === true
            text: "Hill climb"
            icon: "trackHillClimb"
            size: "sm"
        }
        Badge {
            visible: (tile.card.layouts || "") !== ""
            text: tile.card.layouts || ""
            size: "sm"
        }
    }

    component QualityBadge: Badge {
        property string quality
        readonly property var look: browser.qualityBadges[quality]

        visible: look !== undefined
        text: look ? look[0] : ""
        tone: look ? look[1] : "neutral"
        size: "sm"
        dot: "still"
    }
}
