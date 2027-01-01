pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import LibreCorsa.Native
import "../garage/texts.js" as Garage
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
        model.pickCard(id);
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
            model.stepBack();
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
    /// Where the wall opens: scrolled as it was left, or -1 for the card in the pane
    property real opensAt: -1
    /// The wall is still being laid out for the first time
    property bool opening: true
    function placeWall() {
        const most = wall.contentHeight - wall.height;
        if (!opening || most <= 1)
            return;
        if (opensAt >= 0) {
            wall.contentY = Math.min(opensAt, most);
            return;
        }
        const tile = tileOf(model.selectedId);
        if (!tile)
            return;
        // Only if it is below what shows; a heading's room over it
        const top = tile.mapToItem(wall.contentItem, 0, 0).y;
        wall.contentY = top + tile.height > wall.height ? Math.min(top - 48, most) : 0;
    }
    /// The card the cursor was last on, and its place on the wall
    property string lastCard: ""
    property int lastPlace: 0
    function placesOnWall() {
        const ids = [];
        for (const g of model.groups)
            for (const r of g.runs)
                ids.push(...r.ids);
        return ids;
    }
    function noteCard(id) {
        lastCard = id;
        lastPlace = Math.max(0, placesOnWall().indexOf(id));
    }
    /// A change took the focused card off the wall (unstarred under Favourites): on to the one in its place, or to the
    /// empty wall's Clear
    function keepCursor() {
        const at = Window.activeFocusItem;
        const lost = !at || !at.visible || at === browser || at === wall;
        if (lastCard === "" || !lost || !browser.activeFocus && at)
            return;
        const ids = placesOnWall();
        // (Still there: its tile was made again)
        const next = ids.includes(lastCard) ? tileOf(lastCard) : ids.length ? tileOf(ids[Math.min(lastPlace, ids.length - 1)]) : clearButton.visible ? clearButton : search;
        if (next)
            next.forceActiveFocus();
    }

    // As it was left, or on the card in use
    Component.onCompleted: {
        opensAt = model.open();
        search.text = model.query;
        placeWall();
        opened.start();
    }
    Component.onDestruction: model.leave(wall.contentY)

    Timer {
        id: opened

        interval: 300
        onTriggered: {
            browser.placeWall();
            browser.opening = false;
        }
    }
    Connections {
        target: browser.model
        function onGroupsChanged() {
            Qt.callLater(browser.keepCursor);
        }
    }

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
        // The last row's line under its card shows too; empty, its message is in the middle
        contentHeight: browser.model.groups.length > 0 ? wallColumn.height + 10 : height
        onContentHeightChanged: browser.placeWall()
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
                id: clearButton

                objectName: "browserClear"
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

            // Wider than what is in it by the liveries' cursor, whose ring would be cut off at the edges
            x: 8
            y: 18
            width: parent.width - 16
            height: actions.y - 18 - 12
            contentHeight: paneColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            visible: browser.detail.id !== undefined

            Column {
                id: paneColumn

                x: 10
                width: paneScroll.width - 20
                spacing: 16

                // The picture: the car, or the layout's outline
                Well {
                    width: parent.width
                    height: Math.round(width * 9 / 16)

                    Image {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: browser.cars && status === Image.Ready
                        // In the livery pointed at or focused, else the one it wears
                        source: browser.cars ? (liveries.previewPicture || browser.detail.picture || "") : ""
                        retainWhileLoading: true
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
                        wrapMode: Text.Wrap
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

                // The best laps there: four cars', the driven one's among them
                Column {
                    width: parent.width
                    spacing: 6
                    visible: !browser.cars && (browser.detail.bests || []).length > 0

                    UiText {
                        role: "fieldLabel"
                        text: "Personal best"
                    }
                    Repeater {
                        model: browser.cars ? [] : (browser.detail.bests || [])

                        delegate: Item {
                            id: bestRow

                            required property var modelData
                            readonly property bool current: modelData.own && !modelData.older

                            objectName: "detailBest"
                            width: paneColumn.width
                            height: bestFigure.height

                            UiText {
                                id: bestCar

                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, parent.width - bestFigure.width - 24 - (oldTag.visible ? oldTag.width + 6 : 0))
                                elide: Text.ElideRight
                                size: 13
                                weight: bestRow.modelData.own ? 600 : 400
                                color: bestRow.modelData.own ? Theme.chalk : Theme.fog
                                text: bestRow.modelData.car
                            }
                            UiText {
                                id: oldTag

                                anchors.verticalCenter: parent.verticalCenter
                                x: bestCar.width + 6
                                visible: bestRow.modelData.older
                                size: 11
                                color: Theme.slate
                                text: "Old physics"
                            }
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                x: bestFigure.x - 18
                                visible: bestRow.current
                                name: "lapTimes"
                                size: 12
                                colour: Theme.best
                            }
                            UiText {
                                id: bestFigure

                                x: parent.width - width
                                role: "mono"
                                size: 13
                                weight: 600
                                color: bestRow.modelData.older ? Theme.fog : bestRow.modelData.own ? Theme.best : Theme.chalk
                                text: bestRow.modelData.time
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

                // A car's liveries: the one picked is put on at once if it is driven now, and kept for it
                LiveryPicker {
                    id: liveries

                    objectName: "browserLiveries"
                    width: parent.width
                    visible: browser.cars && skins.length > 0
                    carId: browser.cars ? (browser.detail.id || "") : ""
                    skins: browser.cars ? (browser.detail.skins || []) : []
                    value: browser.detail.skin || ""
                    gap: Theme.carbon
                    onChosen: id => browser.model.wear(browser.detail.id, id)
                }
                UiText {
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.Wrap
                    visible: browser.cars && !liveries.visible && !browser.detail.offer
                    text: Garage.texts.factoryLivery
                }

                // One on the content server says what it is, before it is here
                UiText {
                    objectName: "detailDescription"
                    width: parent.width
                    role: "hint"
                    wrapMode: Text.Wrap
                    maximumLineCount: 6
                    elide: Text.ElideRight
                    visible: text !== ""
                    text: browser.detail.offer ? (browser.detail.description || "") : ""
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
                        onClicked: {
                            UiSounds.cue("confirm", parent);
                            Qt.openUrlExternally(browser.detail.creditUrl);
                        }
                    }
                }
            }
        }

        // Nothing to show: the wall says why and offers Clear; the pane keeps its place, its picture well empty
        Well {
            x: 18
            y: 18
            width: parent.width - 36
            height: Math.round(width * 9 / 16)
            visible: browser.detail.id === undefined

            Icon {
                anchors.centerIn: parent
                name: "browse"
                size: 28
                colour: Theme.dim
            }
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
                        name: browser.detail.offer && browser.detail.offer.state === "failed" ? "warning" : "locked"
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
                // A download on its way: how far, and a way to stop it
                Row {
                    width: parent.width
                    spacing: 10
                    visible: browser.detail.cancelable === true

                    ProgressLine {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - cancelDownload.width - 10
                        progress: browser.detail.offer ? browser.detail.offer.progress : 0
                    }
                    Button {
                        id: cancelDownload

                        objectName: "detailCancel"
                        variant: "ghost"
                        size: "sm"
                        text: "Cancel"
                        onClicked: browser.model.cancel(browser.detail.id)
                    }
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
        /// The detail pane shows it
        readonly property bool previewed: modelData === browser.model.selectedId
        // The one in use is lit white and stays so; the cursor is volt
        chosen: card.inUse === true
        Nav.entry: previewed
        onSelected: browser.choose(tile.modelData)
        onDoubleClicked: browser.model.run(tile.modelData)
        // The arrows and a pad show what they land on; the mouse only by clicking
        onActiveFocusChanged: {
            if (!activeFocus)
                return;
            browser.noteCard(tile.modelData);
            if (Navigation.mode !== "pointer" && !previewed)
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

        // A download on its way, along the foot of the picture
        ProgressLine {
            parent: tile
            x: tile.edge + 8
            y: tile.frameHeight - 10
            width: tile.width - 2 * tile.edge - 16
            visible: tile.card.offer !== undefined && ["queued", "downloading", "checking"].indexOf(tile.card.offer.state) >= 0
            progress: tile.card.offer ? tile.card.offer.progress : 0
        }

        // The card the detail pane shows: a short chalk line under it, in the gap between the rows
        Rectangle {
            parent: tile
            x: tile.width * 0.3
            y: tile.height + 6
            width: tile.width * 0.4
            height: 2
            radius: 1
            color: Theme.alpha(Theme.chalk, 0.7)
            visible: tile.previewed
        }

        media: [
            Image {
                /// When it was asked for: one that takes a moment fades in, one at hand is there at once
                property double asked: Date.now()

                onSourceChanged: asked = Date.now()
                onStatusChanged: {
                    if (status === Image.Ready && Date.now() - asked > 60)
                        arriving.restart();
                }
                NumberAnimation on opacity {
                    id: arriving

                    running: false
                    from: 0
                    to: 1
                    duration: 180
                    easing.type: Easing.OutCubic
                }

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
        // The best lap there: the driven car's own, else another's by its name
        note: Row {
            readonly property var best: tile.card.best || ({})

            objectName: "cardBest"
            width: parent.width
            height: best.time !== undefined ? implicitHeight : 0
            visible: best.time !== undefined
            spacing: 6

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "lapTimes"
                size: 12
                colour: parent.best.own && !parent.best.older ? Theme.best : Theme.slate
            }
            UiText {
                id: bestTime

                anchors.verticalCenter: parent.verticalCenter
                role: "mono"
                size: 12
                weight: 600
                color: parent.best.own && !parent.best.older ? Theme.chalk : Theme.fog
                text: parent.best.time || ""
            }
            UiText {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x
                elide: Text.ElideRight
                size: 11
                color: Theme.slate
                text: parent.best.own ? (parent.best.older ? "Old physics" : "") : (parent.best.car || "") + (parent.best.older ? " · Old" : "")
            }
        }
        // In use; or on the content server: its size, or how its download goes
        overlay: Badge {
            readonly property var offer: tile.card.offer || null

            objectName: "cardOffer"
            visible: tile.card.inUse === true || offer !== null
            text: !offer ? "In use"
                : offer.state === "downloading" ? Math.floor(offer.progress * 100) + " %"
                : offer.state === "queued" ? "Waiting"
                : offer.state === "checking" ? "Checking"
                : offer.state === "failed" ? "Failed"
                : offer.size
            variant: offer ? "outline" : "solid"
            tone: offer && offer.state === "failed" ? "bad" : "neutral"
            icon: !offer ? "check" : offer.state === "failed" ? "warning" : offer.state === "" ? "download" : "downloading"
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

    component ProgressLine: Rectangle {
        property real progress

        height: 4
        radius: 2
        color: Theme.white(0.12)

        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, parent.progress))
            height: parent.height
            radius: parent.radius
            color: Theme.volt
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
