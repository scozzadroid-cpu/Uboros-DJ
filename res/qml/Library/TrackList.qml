import ".." as Skin
import "." as LibraryComponent
import Mixxx 1.0 as Mixxx
import Qt.labs.qmlmodels
import QtQml
import QtQuick
import QtQml.Models
import QtQuick.Layouts
import QtQuick.Controls.Basic
import "../Theme"

Rectangle {
    id: root

    color: Theme.darkGray

    required property var model
    // Rows of tracks on a drive that is not connected are dimmed (Library.isDriveMissing,
    // cached per drive); the counter makes the visible rows ask again when the list is on
    // screen (a drive mounted later lights its tracks up within a few seconds)
    property int driveEpoch: 0
    // Path of the source whose tracks are shown (set by Library.qml from
    // Browser.qml), e.g. "Rekordbox > Playlists > House"
    property string pathText: ""

    // Search field (SearchField.qml), on the line above the column headers
    // together with the path: Uboros a magnifier at the end of the line that
    // opens into a field; Club the field at the end of the line (the library
    // header); Stack a wide bar at the start of the line, always there, the
    // path after it. (Uboros: the line is no taller than it was before.)
    // Stage: a bar of 26 dp (a finger can find the magnifier)
    readonly property int searchRowHeight: Theme.isStage ? 26 : (Theme.isClub || Theme.isStack ? 20 : Math.max(16, Math.ceil(pathLabel.implicitHeight) + 2))
    readonly property bool searchOnLeft: Theme.isStack

    // What the list has been asked to search for (after the pause of the field)
    property string appliedSearch: ""

    // Stage: rows of 30 dp (zebra of black and gray, the selected one blue) and, on the selected
    // row, the D1 / D2 buttons (load on deck 1 / 2) that put its track on a deck. They sit in a strip of their
    // own (loadGutter) after the last column that shows: that column keeps its width and its cells.
    readonly property int stageRowHeight: 30
    // Narrow on purpose ("D1"/"D2", 11/12): the room that the old "LOAD 1" / "LOAD 2" buttons took
    // goes to the dynamic columns, title (3 parts) and artist (2 parts)
    readonly property int loadButtonWidth: 32
    readonly property int loadGutter: 2 * loadButtonWidth + 4 + 14

    // Every list starts without a filter: the field is emptied
    onModelChanged: {
        root.appliedSearch = "";
        searchField.reset();
    }

    // The keyboard of the phone is closed and the cursor goes back to the
    // list (typing is over: Enter/Done, a tap on a row, the BROWSE encoder).
    // Delayed: the key press that ends the typing is still being handled.
    function leaveSearch() {
        Qt.inputMethod.hide();
        Qt.callLater(() => {
            view.forceActiveFocus();
            libraryControl.focusWidget = Skin.FocusedWidgetControl.WidgetKind.LibraryView;
        });
    }

    LibraryComponent.Control {
        id: libraryControl

        onMoveVertical: (offset) => {
            view.selectionModel.moveSelectionVertical(offset);
        }
        onLoadSelectedTrack: (group, play) => {
            view.loadSelectedTrack(group, play);
        }
        onLoadSelectedTrackIntoNextAvailableDeck: (play) => {
            view.loadSelectedTrackIntoNextAvailableDeck(play);
        }
        onFocusWidgetChanged: {
            switch (focusWidget) {
                case Skin.FocusedWidgetControl.WidgetKind.LibraryView:
                    view.forceActiveFocus();
                    // The cursor must be on the screen when it comes here from the
                    // sources: the list may have been scrolled away from it
                    Qt.callLater(view.showCursor);
                    break;
            }
        }
    }

    Mixxx.ControlProxy {
        group: "[Skin]"
        key: "favourite_selected"
        onValueChanged: (value) => {
            if (value > 0 && root.visible)
                view.cycleMarksOfSelection();
        }
    }

    // The path line, as high as the search field that shares it
    Rectangle {
        // Stage: the bar over the list is a flat band
        anchors.fill: pathBar
        color: Theme.stageRow
        visible: Theme.isStage
    }
    Item {
        id: pathBar

        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.isStage ? 0 : 5
        anchors.rightMargin: Theme.isStage ? 0 : 5
        anchors.topMargin: Theme.isStage ? 0 : 3
        height: root.searchRowHeight

        Text {
            id: pathLabel

            anchors.left: parent.left
            anchors.right: parent.right
            // Room for the search field: at the end of the line, in Stack
            // at the start
            anchors.rightMargin: root.searchOnLeft ? 0 : searchField.width + 8
            anchors.leftMargin: root.searchOnLeft ? searchField.width + 10 : (Theme.isStage ? 8 : 10)
            anchors.verticalCenter: parent.verticalCenter
            // The end of a long path (the open folder) stays visible
            elide: Text.ElideLeft
            text: root.pathText
            color: Theme.isStage ? Theme.stageLabel : Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 13 : (Qt.platform.os === "android" ? 10 : 12)
            font.weight: Theme.weightBody
        }
    }

    LibraryComponent.SearchField {
        id: searchField

        z: 2
        iconMode: !(Theme.isClub || Theme.isStack)
        available: root.model ? root.model.searchAvailable : false
        // Stage: the icon is a bigger target
        collapsedWidth: Theme.isStage ? 36 : 28
        height: root.searchRowHeight
        expandedWidth: Theme.isStack ? Math.max(140, root.width * 0.5) : Math.min(190, Math.max(120, root.width * 0.38))
        // Uboros and Club: at the end of the line (the icon grows to the
        // left); Stack: at the start
        x: root.searchOnLeft ? 5 : root.width - width - (Theme.isStage ? 4 : 5)
        y: Theme.isStage ? 0 : 3

        onSearchRequested: (text) => {
            root.appliedSearch = text.trim();
            if (root.model)
                root.model.searchText = text;
        }
        onFinished: root.leaveSearch()
    }

    Rectangle {
        // Stage: the headers are a flat band
        anchors.fill: horizontalHeader
        color: Theme.stageTab
        visible: Theme.isStage
    }
    HorizontalHeaderView {
        id: horizontalHeader

        anchors.top: pathBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: Theme.isStage ? 0 : 5
        syncView: view

        property int sortingColumn: -1
        property var sortingOrder: Qt.Descending

        delegate: Item {
            id: column
            required property string display
            required property int index
            // Stage: the strip of the LOAD buttons is the end of the last column; its header
            // keeps the label, the sort arrow and the width of the column itself before the strip
            readonly property int loadStrip: Theme.isStage && index === view.stageLoadColumn ? root.loadGutter : 0
            // The title column keeps 16 dp at its start for the tick of a played track (SourceTree.qml)
            readonly property int markRoom: view.libraryColumns && view.libraryColumnKinds[index] === "title" ? 16 : 0

            implicitHeight: Theme.isStage ? 26 : columnName.contentHeight + 5
            implicitWidth: columnName.contentWidth + 5

            MouseArea {
                id: columnMouseHandler
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onClicked: {
                    if (horizontalHeader.sortingColumn == index) {
                        horizontalHeader.sortingOrder = horizontalHeader.sortingOrder == Qt.DescendingOrder ? Qt.AscendingOrder : Qt.DescendingOrder
                    } else {
                        horizontalHeader.sortingColumn = index
                        horizontalHeader.sortingOrder = Qt.AscendingOrder
                    }
                    view.model.sort(horizontalHeader.sortingColumn, horizontalHeader.sortingOrder);
                }
            }

            Text {
                id: columnName

                text: display
                anchors.fill: parent
                // Same start as the text of the cells (SourceTree.qml), room
                // for the sort arrow at the end
                anchors.leftMargin: (Theme.isStage ? 8 : (Qt.platform.os === "android" ? 6 : 15)) + column.markRoom
                anchors.rightMargin: (sortIndicator.visible ? 14 : 2) + column.loadStrip
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                font.family: Theme.fontFamily
                font.capitalization: Font.AllUppercase
                font.letterSpacing: Theme.capsLetterSpacing
                font.pixelSize: 11
                font.weight: horizontalHeader.sortingColumn == index ? Theme.weightStrong : Theme.weightLabel
                // The sorted column is brighter (Stage: the label gray of the screen's headers)
                color: horizontalHeader.sortingColumn == index ? Theme.white : (Theme.isStage ? Theme.stageLabel : Theme.textMutedColor)
            }

            Item {
                anchors {
                    right: parent.right
                    rightMargin: 9 + column.loadStrip
                    top: parent.top
                    bottom: parent.bottom
                }
                Label {
                    id: sortIndicator

                    visible: horizontalHeader.sortingColumn == index

                    text: "▶"
                    rotation: horizontalHeader.sortingOrder == Qt.AscendingOrder ? 90 : -90

                    anchors.centerIn: parent
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    font.family: Theme.fontFamily
                    font.capitalization: Font.AllUppercase
                    font.bold: true
                    font.pixelSize: Theme.buttonFontPixelSize
                    // The sorted column: accent color (red read as an error)
                    color: Theme.isStage ? Theme.white : Theme.accentColor
                }
            }
            // Line under the headers (Stage: the band has none)
            Rectangle {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                color: Theme.buttonBorderColor
                height: 1
                visible: !Theme.isStage
            }
            Rectangle {
                id: columnResizer
                color: Theme.isStage ? Theme.stageBlack : Theme.dividerColor
                width: 1
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    right: parent.right
                }
                MouseArea {
                    id: columnResizeHandler

                    property int sizeOffset: 0

                    anchors.fill: parent
                    preventStealing: true
                    drag {
                        target: parent
                        axis: Drag.XAxis
                        threshold: 2
                        onActiveChanged: {
                            if (!drag.active && columnResizeHandler.sizeOffset !== 0) {
                                view.model.columns[index].preferredWidth = column.width - column.loadStrip
                                columnResizeHandler.sizeOffset = 0
                                view.updateColumnSize()
                                view.forceLayout()
                            }
                        }
                    }
                    cursorShape: Qt.SizeHorCursor
                    onMouseXChanged: {
                        if (drag.active) {
                            column.width += mouseX
                            sizeOffset += mouseX
                        }
                    }
                }
            }
        }
    }

    TableView {
        id: view

        // A plugin may get the selected track in the background: told once
        // the selection rests (the browse knob passes many rows)
        Timer {
            id: selectionRest

            interval: 700
            onTriggered: {
                const urls = view.selectionModel ? view.selectionModel.selectedTrackUrls() : [];
                if (urls.length > 0)
                    Mixxx.Plugins.trackSelected(urls[0]);
            }
        }

        function loadSelectedTrackIntoNextAvailableDeck(play) {
            const urls = this.selectionModel.selectedTrackUrls();
            if (urls.length == 0)
                return ;

            Mixxx.PlayerManager.loadLocationUrlIntoNextAvailableDeck(urls[0], play);
        }

        // The marks of the highlighted row in turn: none, star, star and skull, none (the
        // controller: FLX4 SHIFT + MASTER CUE)
        function cycleMarksOfSelection() {
            const selected = this.selectionModel.selectedIndexes;
            if (selected.length == 0 || !this.model)
                return ;

            this.model.cycleMarks(selected[0].row);
        }

        function loadSelectedTrack(group, play) {
            const urls = this.selectionModel.selectedTrackUrls();
            if (urls.length == 0)
                return ;

            const player = Mixxx.PlayerManager.getPlayer(group);
            if (!player) {
                console.warn(`No player for group ${group}`);
                return;
            }
            player.loadTrackFromLocationUrl(urls[0], play);
        }

        // Asked by the cells (Track.qml)
        function openTrackMenu(row, track, capabilities, scenePosition) {
            trackMenu.openFor(view.model, row, track, capabilities, scenePosition);
        }

        // The controller cursor (e.g. the BROWSE encoder of a DJ controller) is
        // on the track list and not on the sources (see Control.qml): the
        // cells (Cell.qml) draw the selected row stronger, or dim
        readonly property bool controllerFocus: libraryControl.focusWidget == Skin.FocusedWidgetControl.WidgetKind.LibraryView

        ScrollBar.vertical: ScrollBar {
            id: verticalBar

            policy: ScrollBar.AlwaysOn
        }

        // The list is being scrolled (finger on it, flick still running, scroll
        // bar held): the batch analysis sleeps and does not touch the table
        // until the list has been still for ~1.5 s (Analysis.libraryScrolling,
        // option "pauseWhileScrolling"). Told only when it starts and stops
        // moving: nothing runs per frame.
        readonly property bool userScrolling: view.moving || verticalBar.pressed
        onUserScrollingChanged: Mixxx.Analysis.libraryScrolling(userScrolling)
        Component.onDestruction: {
            if (userScrolling)
                Mixxx.Analysis.libraryScrolling(false);
        }

        anchors.top: horizontalHeader.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.isStage ? 0 : 5
        clip: true
        reuseItems: true
        // Touch: scroll vertically only, and give the flick a moment to win
        // over the cells' mouse areas
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Qt.platform.os === "android" ? Flickable.VerticalFlick : Flickable.AutoFlickDirection
        pressDelay: Qt.platform.os === "android" ? 80 : 0
        Keys.onUpPressed: this.selectionModel.moveSelectionVertical(-1)
        Keys.onDownPressed: this.selectionModel.moveSelectionVertical(1)
        Keys.onEnterPressed: this.loadSelectedTrackIntoNextAvailableDeck(false)
        Keys.onReturnPressed: this.loadSelectedTrackIntoNextAvailableDeck(false)
        model: root.model
        // Columns of the interface profiles. The models keep their own copy of
        // the columns of SourceTree.qml, so the widths of the profile are
        // applied here, by position in that list (the Browse source, with
        // other columns, is left as it is). "uboros": every width is the one
        // of the source.
        readonly property var libraryColumnKinds: ["cover", "favourite", "title", "artist", "album", "year", "bpm", "key", "stems", "filetype", "bitrate", "duration"]

        // Stage: the LOAD buttons of the selected row sit in a strip after the last column that
        // shows (hidden ones have no width): that column keeps its own width and its own cells,
        // the strip is added to it and stays empty. Set by updateColumnSize()
        property int stageLoadColumn: -1
        // The columns are the library ones, not those of Browse. Set by updateColumnSize()
        // (model.columns has no change signal, a binding on it warns)
        property bool libraryColumns: false

        function findStageLoadColumn() {
            if (!Theme.isStage || model == null)
                return -1;
            for (let c = model.columns.length - 1; c >= 0; c--) {
                if (!model.columns[c].hidden && profileWidthOf(c) !== 0)
                    return c;
            }
            return -1;
        }

        // The width a column has in the interface profile, before the strip of the LOAD buttons
        // (Stage). "uboros": the width of the source. Every profile shows the length of the
        // track (hidden in the source): Club 52 dp, the others 56 dp. A source with other
        // columns (Browse) is left as it is.
        function profileWidthOf(c) {
            const own = model.columns[c].preferredWidth;
            if (model.columns.length !== libraryColumnKinds.length)
                return own;
            const kind = libraryColumnKinds[c];
            if (kind === "duration")
                return Theme.isClub ? 52 : 56;
            if (Theme.isStage) {
                // The star and skull get a finger each (28 dp), the key its whole text
                if (own > 0 && kind === "favourite")
                    return Math.max(own, 56);
                if (own > 0 && kind === "key")
                    return Math.max(own, 84);
            } else if (Theme.isClub) {
                // Title, artist, BPM, key, duration (and the stems badge). No
                // cover in the list (it made scrolling stutter): decision 19/11
                if (kind === "cover" || kind === "album" || kind === "year" || kind === "filetype" || kind === "bitrate")
                    return 0;
            } else if (Theme.isStack && kind === "cover") {
                // Stack: dense rows, no room for a cover
                return 0;
            }
            return own;
        }

        function preferredWidthOf(c) {
            const width = profileWidthOf(c);
            // Stage: the strip of the LOAD buttons comes after the last column's own width
            if (c === stageLoadColumn && width >= 0)
                return width + root.loadGutter;
            return width;
        }

        // The selected row into view, or the first one on the screen when none is
        function showCursor() {
            if (!root.visible || !model || rows === 0)
                return;
            const picked = selectionModel.selectedIndexes;
            if (picked.length > 0)
                positionViewAtRow(picked[0].row, TableView.Contain);
            else
                selectionModel.selectRow(Math.max(0, topRow));
        }

        function updateColumnSize() {
            usedWidth = 0;
            dynamicColumnCount = 0;
            stageLoadColumn = findStageLoadColumn();
            libraryColumns = model != null && model.columns.length === libraryColumnKinds.length;
            if (model == null) {
                return;
            }
            for (let c = 0; c < model.columns.length; c++) {
                const preferredWidth = preferredWidthOf(c);
                if (model.columns[c].hidden || preferredWidth === 0) {
                    continue
                } else if (preferredWidth > 0) {
                    usedWidth += preferredWidth;
                } else {
                    dynamicColumnCount += model.columns[c].fillSpan || 1
                }
            }
        }
        Component.onCompleted: this.updateColumnSize()
        onModelChanged: this.updateColumnSize()

        // The interface profile changed: the widths of the columns and the
        // height of the rows are read again
        Connections {
            target: Theme

            function onProfileChanged() {
                view.updateColumnSize();
                view.forceLayout();
            }
        }

        property int usedWidth: 0
        property int dynamicColumnCount: 0

        // Club and Stack have their own row height ("uboros": the height of
        // the cells, as before); Stage 30 dp
        rowHeightProvider: function (row) {
            return Theme.isStage ? root.stageRowHeight : ((Theme.isClub || Theme.isStack) ? Theme.trackRowHeight : -1);
        }

        columnWidthProvider: function(column) {
            const columnDef = view.model.columns[column]
            if (columnDef.hidden) {
                return 0;
            }
            const preferredWidth = view.preferredWidthOf(column);
            if (preferredWidth >= 0) {
                return preferredWidth;
            }
            const span = columnDef.fillSpan || 1;
            return span * (view.width - view.usedWidth) / view.dynamicColumnCount;
        }

        selectionModel: ItemSelectionModel {
            onSelectionChanged: selectionRest.restart()

            function selectRow(row) {
                const rowCount = this.model.rowCount();
                if (rowCount == 0) {
                    this.clear();
                    return ;
                }
                const newRow = Mixxx.MathUtils.positiveModulo(row, rowCount);
                // A row chosen (touch or controller) ends the typing: the
                // keyboard closes, the controller keeps working on the list
                if (searchField.inputFocus)
                    root.leaveSearch();
                // Choosing a row (touch, or the controller already here) puts
                // the controller cursor on the list, not on the sources
                if (libraryControl.focusWidget == Skin.FocusedWidgetControl.WidgetKind.Sidebar)
                    libraryControl.focusWidget = Skin.FocusedWidgetControl.WidgetKind.LibraryView;
                this.select(this.model.index(newRow, 0), ItemSelectionModel.Rows | ItemSelectionModel.Select | ItemSelectionModel.Clear | ItemSelectionModel.Current);
                // Keep the selected track visible, e.g. when browsing with
                // the controller's browse knob
                view.positionViewAtRow(newRow, TableView.Contain);
            }

            function moveSelectionVertical(value) {
                if (value == 0)
                    return ;

                const selected = this.selectedIndexes;
                const oldRow = (selected.length == 0) ? 0 : selected[0].row;
                this.selectRow(oldRow + value);
            }

            function selectedTrackUrls() {
                return this.selectedIndexes.map((index) => {
                        return this.model.getUrl(index.row);
                });
            }
            model: view.model
        }

        // What the cells of every column need, read for each cell
        // (required properties). The roles only some columns use (track,
        // cover_art, has_stems, decoration) are read through cellData by the
        // cells that show them: a required property is fetched from the model
        // for every cell, and the track role loads the whole track.
        readonly property var trackCapabilities: model ? model.getCapabilities() : Mixxx.LibraryTrackListModel.Capability.None

        // Stage: the row of the selected track (-1: none). It is read again when the list is
        // sorted, reset or changed under the selection (the selection model does not tell)
        property int selectionEpoch: 0
        readonly property int selectedRow: {
            if (!Theme.isStage || selectionEpoch < 0)
                return -1;
            const sel = selectionModel;
            if (!sel || !model || !sel.hasSelection)
                return -1;
            const picked = sel.selectedIndexes;
            return picked.length > 0 ? picked[0].row : -1;
        }

        Connections {
            target: Theme.isStage ? view.model : null

            function onLayoutChanged() {
                view.selectionEpoch++;
            }
            function onModelReset() {
                view.selectionEpoch++;
            }
            function onRowsInserted() {
                view.selectionEpoch++;
            }
            function onRowsRemoved() {
                view.selectionEpoch++;
            }
        }

        // Stage: D1 / D2 (load on deck 1 / 2) at the end of the selected row, light flat buttons like the ones
        // of a stand-alone player's browse page. The same action as the LOAD buttons of a
        // controller: the selected track goes to that deck (stopped: it is not played). Made in
        // the content of the table so that it moves with the rows; the cells under it are the
        // empty strip at the end of the last column (see preferredWidthOf).
        Item {
            id: stageLoad

            readonly property bool wanted: Theme.isStage && view.selectedRow >= 0 && (view.trackCapabilities & Mixxx.LibraryTrackListModel.Capability.LoadToDeck) !== 0

            height: root.stageRowHeight
            visible: wanted
            width: root.loadGutter
            // The right end of the view, where the sort bar is (10 dp)
            x: view.contentX + view.width - width
            y: view.selectedRow * root.stageRowHeight
            z: 10

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Repeater {
                    model: ["[Channel1]", "[Channel2]"]

                    Rectangle {
                        id: loadButton

                        required property int index
                        required property string modelData

                        color: loadArea.pressed ? "#b4bcbc" : "#dce4e4"
                        height: 26
                        width: root.loadButtonWidth

                        Text {
                            anchors.centerIn: parent
                            color: "#1c1c1c"
                            font.family: Theme.fontFamily
                            font.features: Theme.numericFeatures
                            font.pixelSize: 14
                            font.weight: Theme.weightLabel
                            text: "D" + (loadButton.index + 1)
                        }
                        MouseArea {
                            id: loadArea

                            // A finger is bigger than the 26 dp of the button: the whole row
                            anchors.fill: parent
                            anchors.margins: -2
                            onClicked: view.loadSelectedTrack(loadButton.modelData, false)
                        }
                    }
                }
            }
        }

        delegate: Item {
            id: item
            required property bool selected
            required property var display
            required property string file_url
            required property int row
            required property bool played
            // The model item: its roles are read from the model when a
            // binding uses them (cellData.track, cellData.cover_art...)
            required property var model
            // On a removable drive that is not mounted now: the row says so, loading it fails
            readonly property bool driveMissing: Mixxx.Library.isDriveMissing(file_url, root.driveEpoch)

            implicitHeight: Qt.platform.os === "android" ? 22 : 30

            Loader {
                id: loader
                anchors.fill: parent
                property bool selected: item.selected
                property var display: item.display
                property url file_url: item.file_url
                property int row: item.row
                property bool played: item.played
                property var cellData: item.model
                property var tableView: view
                property var capabilities: view.trackCapabilities
                sourceComponent: delegate
                focus: true

                onLoaded: {
                // Workaround needed for WaveformOverview column to load the data
                //     if (track)
                //         Mixxx.Library.analyze(track)
                }
            }
            // A drag image made for the previous row is dropped (Cell.qml)
            TableView.onPooled: {
                if (loader.item && loader.item.dragImageWanted)
                    loader.item.dragImageWanted = false;
            }
            // Workaround needed for WaveformOverview column to load the data
            // TableView.onReused: {
            //     if (track)
            //         Mixxx.Library.analyze(track)
            // }

            // The drive of this track is not connected: veil and a mark at the start of the row
            // (made only for the cells that need it)
            Loader {
                active: item.driveMissing
                anchors.fill: parent
                z: 1

                sourceComponent: Rectangle {
                    color: Qt.rgba(Theme.darkGray.r, Theme.darkGray.g, Theme.darkGray.b, 0.62)

                    Rectangle {
                        color: Theme.yellow
                        height: parent.height
                        width: 3
                    }
                }
            }
        }
    }

    LibraryComponent.TrackMenu {
        id: trackMenu
    }

    Timer {
        interval: 5000
        repeat: true
        running: root.visible
        onTriggered: root.driveEpoch++
    }

    // A list with nothing in it says why and what to do, instead of staying blank:
    // a search (or Matching) that finds nothing, an empty playlist, a drive being read
    Skin.EmptyState {
        id: emptyState

        readonly property bool empty: view.rows === 0
        readonly property bool matching: root.pathText.indexOf(qsTr("Matching")) === 0
        readonly property bool searching: root.appliedSearch !== ""
        // Shown once the list has stayed empty for a moment: a playlist that is
        // loading is empty for a few frames and must not flash this message
        property bool settled: false

        anchors.fill: view
        anchors.topMargin: 24
        loading: Mixxx.Analysis.deviceBusy !== ""
        subtitle: loading ? "" : (searching ? qsTr("Try a shorter word, or clear the search.") : (matching ? "" : qsTr("Choose a playlist or a drive in the sources on the left.")))
        symbol: searching || matching ? "?" : "♪"
        tint: loading ? Theme.accentColor : Theme.textMutedColor
        title: loading ? Mixxx.Analysis.deviceBusy : (searching ? qsTr("No tracks match \"%1\"").arg(root.appliedSearch) : (matching ? qsTr("No tracks match the track on the deck") : qsTr("No tracks here")))
        visible: empty && (settled || loading)

        onEmptyChanged: {
            if (!empty)
                settled = false;
        }

        Timer {
            interval: 450
            running: emptyState.empty && !emptyState.settled
            onTriggered: emptyState.settled = true
        }
    }

    // USB drive being read / prepared (Mixxx.Analysis.deviceBusy)
    Rectangle {
        id: deviceBusyBanner

        readonly property string busyText: Mixxx.Analysis.deviceBusy
        // With an empty list the empty state already says it
        visible: busyText !== "" && !(emptyState.visible && emptyState.loading)
        z: 50
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 36
        width: Math.min(busyLabel.implicitWidth + 48, parent.width - 16)
        height: busyLabel.implicitHeight + 18
        radius: Theme.isStage ? 0 : height / 2
        color: Theme.isStage ? Theme.stageBar : "#e6141c24"
        border.width: 1
        border.color: Theme.isStage ? Theme.stageBlue : Theme.accentColor

        Skin.Spinner {
            id: busyDot

            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            height: 16
            running: deviceBusyBanner.visible
            width: 16
        }

        Text {
            id: busyLabel

            anchors.left: busyDot.right
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            anchors.rightMargin: 12
            elide: Text.ElideRight
            text: deviceBusyBanner.busyText
            color: Theme.white
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textFontPixelSize
            font.weight: Theme.weightLabel
        }
    }
}
