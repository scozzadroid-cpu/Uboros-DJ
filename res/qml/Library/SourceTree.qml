import QtQuick
import Mixxx 1.0 as Mixxx
import "." as LibraryComponent
import "../Theme"
import "Harmony.js" as Harmony

Mixxx.LibrarySourceTree {
    id: root

    // Harmonic hints: the Key and Bpm columns are
    // highlighted when the track can be mixed with the reference deck, i.e.
    // the sync leader if it plays, otherwise the first deck that plays.
    component DeckState: QtObject {
        id: deckState

        required property string group
        readonly property Mixxx.ControlProxy play: Mixxx.ControlProxy {
            group: deckState.group
            key: "play"
        }
        readonly property Mixxx.ControlProxy leader: Mixxx.ControlProxy {
            group: deckState.group
            key: "sync_leader"
        }
        // The deck that holds Key Sync follows the key of the others
        readonly property Mixxx.ControlProxy keySync: Mixxx.ControlProxy {
            group: deckState.group
            key: "key_sync_enabled"
        }
        readonly property Mixxx.ControlProxy key: Mixxx.ControlProxy {
            group: deckState.group
            key: "key"
        }
        readonly property Mixxx.ControlProxy bpm: Mixxx.ControlProxy {
            group: deckState.group
            key: "bpm"
        }
        // BPM and key of the loaded track itself (they change once, when a
        // track is loaded, not with the pitch fader): what Matching is built on
        readonly property Mixxx.ControlProxy fileBpm: Mixxx.ControlProxy {
            group: deckState.group
            key: "file_bpm"
            onValueChanged: root.deckTrackChanged(deckState)
        }
        readonly property Mixxx.ControlProxy fileKey: Mixxx.ControlProxy {
            group: deckState.group
            key: "file_key"
            onValueChanged: root.deckTrackChanged(deckState)
        }
    }

    readonly property list<QtObject> decks: [
        DeckState { group: "[Channel1]" },
        DeckState { group: "[Channel2]" },
        DeckState { group: "[Channel3]" },
        DeckState { group: "[Channel4]" }
    ]
    readonly property var referenceDeck: {
        for (const deck of decks) {
            if (deck.play.value > 0 && deck.leader.value > 0)
                return deck;
        }
        // A deck that plays and does not follow another key (Key Sync off): the
        // master of the key, which the deck in Key Sync is shifted to
        for (const deck of decks) {
            if (deck.play.value > 0 && deck.keySync.value <= 0)
                return deck;
        }
        for (const deck of decks) {
            if (deck.play.value > 0)
                return deck;
        }
        return null;
    }
    readonly property var referenceKey: referenceDeck ? Harmony.fromChromaticKey(referenceDeck.key.value) : null
    // (Stage: a neutral gray, the profile has no tinted grays)
    readonly property color playedTextColor: Theme.isStage ? "#8f8f8f" : "#6f8fb0"
    // The tick before the title of a played track
    readonly property color playedMarkColor: Theme.isStage ? "#d6d6d6" : "#9cc0e4"
    // To 0.1 BPM: a tempo move does not repaint every BPM cell at each step
    readonly property real referenceBpm: referenceDeck ? Math.round(referenceDeck.bpm.value * 10) / 10 : 0

    // Played tonight (11/12/2026). The "played" flag of the library is never set for the tracks of
    // a rekordbox stick (they are not in the library, and not in the history either), so the list
    // keeps its own count: a track that a deck has played for 20 seconds is "played" until nothing
    // has played for 8 hours (a new evening starts clean). It is kept in the settings of the app, but
    // only a crash keeps it: when the app was closed on purpose (the user closed it, force-stop, an
    // update) the next start is a clean evening. Android tells how the previous run ended
    // (Config.lastExitUnexpected). The key of a track is its file name, which is the same on the row
    // of the library and on the deck.
    property var playedMap: ({})
    property int playedRevision: 0
    property var playedHeard: ({})
    property double playedLastMs: 0
    property var playedStore: null
    readonly property int playedAfterSeconds: 20
    readonly property double playedGapMs: 8 * 3600 * 1000

    function playedKey(url) {
        const text = String(url);
        const name = text.substring(text.lastIndexOf("/") + 1);
        try {
            return decodeURIComponent(name).toLowerCase();
        } catch (e) {
            return name.toLowerCase();
        }
    }

    // (reads playedRevision: a binding that calls this is told when the set changes)
    function isPlayedTonight(url) {
        return playedRevision >= 0 && playedMap[playedKey(url)] === true;
    }

    function savePlayed() {
        if (!playedStore)
            return;
        playedStore.urls = JSON.stringify(Object.keys(playedMap));
        playedStore.lastMs = playedLastMs;
    }

    function markPlayed(key) {
        playedMap[key] = true;
        playedRevision++;
        savePlayed();
    }

    function restorePlayed() {
        try {
            playedStore = Qt.createQmlObject('import QtCore\nSettings { category: "playedTonight"; property string urls: "[]"; property double lastMs: 0 }', root, "playedStore");
        } catch (e) {
            // Without the settings the list still works, it only forgets at a restart
            console.warn("Played tonight is not kept between starts:", e);
            return;
        }
        // A deliberate restart starts a clean evening: the marks survive a crash, not a restart
        if (!Mixxx.Config.lastExitUnexpected) {
            playedStore.urls = "[]";
            playedStore.lastMs = 0;
            return;
        }
        if (Date.now() - playedStore.lastMs > playedGapMs)
            return;
        try {
            const map = ({});
            for (const key of JSON.parse(playedStore.urls))
                map[key] = true;
            playedMap = map;
            playedLastMs = playedStore.lastMs;
            playedRevision++;
        } catch (e) {
            console.warn("Played tonight could not be read:", e);
        }
    }

    function playedTick() {
        const now = Date.now();
        if (now - playedLastMs > playedGapMs && Object.keys(playedMap).length > 0) {
            // A new evening: yesterday's tracks are not "played" any more
            playedMap = ({});
            playedRevision++;
            savePlayed();
        }
        playedLastMs = now;
        for (let i = 0; i < decks.length; i++) {
            const deck = decks[i];
            if (deck.play.value <= 0)
                continue;
            const player = Mixxx.PlayerManager.getPlayer(deck.group);
            if (!player || !player.isLoaded || !player.currentTrack)
                continue;
            const key = playedKey(player.currentTrack.trackLocationUrl);
            if (key === "")
                continue;
            const seconds = (playedHeard[key] || 0) + 1;
            playedHeard[key] = seconds;
            if (seconds === playedAfterSeconds && playedMap[key] !== true)
                markPlayed(key);
        }
    }

    // (a property, not a child: the default property of this item takes library sources only)
    readonly property Timer playedTimer: Timer {
        interval: 1000
        repeat: true
        running: root.decks[0].play.value > 0 || root.decks[1].play.value > 0 || root.decks[2].play.value > 0 || root.decks[3].play.value > 0
        onTriggered: root.playedTick()
    }

    // Matching (Club): the tracks that fit the deck that plays (the sync
    // leader first), otherwise the deck that loaded a track last. The list
    // is built once per track: the search is computed by Harmony.js when the
    // BPM or the key of the file of that deck change (a short pause groups
    // the two changes of one load).
    property var lastLoadedDeck: null
    readonly property var matchDeck: {
        if (referenceDeck && referenceDeck.fileBpm.value > 0)
            return referenceDeck;
        if (lastLoadedDeck && lastLoadedDeck.fileBpm.value > 0)
            return lastLoadedDeck;
        for (const deck of decks) {
            if (deck.fileBpm.value > 0)
                return deck;
        }
        return null;
    }
    readonly property real matchBpm: matchDeck ? matchDeck.fileBpm.value : 0
    readonly property real matchKey: matchDeck ? matchDeck.fileKey.value : 0
    // What Matching is matched to, for the label above the list
    readonly property string matchingInfo: {
        if (!matchDeck)
            return qsTr("no track loaded");
        const key = Harmony.camelotText(matchKey);
        return matchDeck.group.replace(/^\[Channel(\d+)\]$/, "Deck $1") + "  " + matchBpm.toFixed(1) + " BPM" + (key !== "" ? "  " + key : "");
    }

    function deckTrackChanged(deck) {
        if (deck.fileBpm.value > 0)
            lastLoadedDeck = deck;
        matchTimer.restart();
    }

    onMatchBpmChanged: matchTimer.restart()
    onMatchKeyChanged: matchTimer.restart()

    // (properties, not children: the default property of this item takes
    // library sources only)
    readonly property Timer matchTimer: Timer {
        interval: 300
        // Only the Club profile has the Matching list
        onTriggered: {
            if (Theme.isClub)
                matchingSource.setQuery(Harmony.matchingQuery(root.matchBpm, root.matchKey));
        }
    }
    readonly property Connections themeWatcher: Connections {
        target: Theme

        function onProfileChanged() {
            root.matchTimer.restart();
        }
    }

    Component.onCompleted: {
        matchTimer.restart();
        restorePlayed();
    }

    component DefaultDelegate: LibraryComponent.Cell {
        id: cell
        readonly property var caps: capabilities
        // Tracks already played: dimmer text, like the history colour of a player's browser, and
        // a tick before the title. The flag of the library, or what a deck played tonight (see
        // playedKey). Stage: white on the selected (blue) row
        readonly property bool playedNow: played || root.isPlayedTonight(file_url)
        readonly property color baseTextColor: Theme.isStage && selected ? Theme.white : (playedNow ? root.playedTextColor : Theme.textColor)
        property color textColor: baseTextColor
        // Room for the tick at the start of the cell (the title column: TrackList.qml keeps the
        // header in line)
        property int markRoom: 0
        property bool textBold: false
        // FIXME: https://bugreports.qt.io/browse/QTBUG-111789
        Binding on Drag.active {
            value: dragArea.drag.active
            // This delays the update until the even queue is cleared
            // preventing any potential oscillations causing a loop
            delayed: true
        }

        LibraryComponent.Track {
            id: dragArea
            anchors.fill: parent
            capabilities: cell.caps

            onPressed: {
                if (pressedButtons == Qt.LeftButton) {
                    tableView.selectionModel.selectRow(row);
                    // No drag and drop on touch screens: skip the costly grab
                    if (Qt.platform.os === "android")
                        return;
                    cell.grabDragImage();
                }
            }
            onDoubleClicked: {
                tableView.selectionModel.selectRow(row);
                tableView.loadSelectedTrackIntoNextAvailableDeck(false);
            }
        }

        Text {
            id: value
            anchors.fill: parent
            anchors.leftMargin: (Theme.isStage ? 8 : (Qt.platform.os === "android" ? 6 : 15)) + cell.markRoom
            anchors.rightMargin: 4
            font.family: Theme.fontFamily
            // Stage: 16 dp text in rows of 30 dp (see TrackList.qml)
            font.pixelSize: Theme.isStage ? 16 : Theme.trackFontSize
            // Columns of numbers (BPM, year, bitrate, duration) line up
            font.features: Theme.numericFeatures
            text: display ?? ""
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: cell.textColor
            font.weight: cell.textBold ? Theme.weightLabel : Theme.weightBody
        }
    }

    // The title, with the tick of a played track (made for this column only)
    component TitleDelegate: DefaultDelegate {
        id: titleCell

        markRoom: 16

        Text {
            visible: titleCell.playedNow
            anchors.left: parent.left
            anchors.leftMargin: Theme.isStage ? 8 : (Qt.platform.os === "android" ? 6 : 15)
            anchors.verticalCenter: parent.verticalCenter
            text: "✓"
            color: Theme.isStage && selected ? Theme.white : root.playedMarkColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.isStage ? 16 : Theme.trackFontSize
            font.weight: Theme.weightStrong
        }
    }

    // Green: same key or compatible on the Camelot wheel
    // Yellow: not compatible as it is, but Key Sync makes it so with a shift of
    // at most one semitone (the engine's rule, Harmony.keySyncSteps; a 2 semitone
    // shift is not marked)
    // Stack: the key in the color of the Camelot wheel (a bar on the left
    // marks a compatible key, bold text a match with the playing deck)
    component KeyDelegate: DefaultDelegate {
        readonly property var camelot: Harmony.fromText(display)
        readonly property int match: Harmony.compatibility(camelot, root.referenceKey)
        readonly property var syncSteps: Harmony.keySyncSteps(camelot, root.referenceKey)
        readonly property bool syncable: match === 0 && syncSteps !== null && Math.abs(syncSteps) <= 1
        textColor: Theme.isStack && camelot ? (playedNow ? Qt.darker(Theme.camelotColor(camelot.n), 1.5) : Theme.camelotColor(camelot.n)) : (match == 2 ? "#4ee04e" : (match == 1 ? "#a6e36b" : (syncable ? "#e3c85a" : baseTextColor)))
        textBold: match > 0 || syncable || (Theme.isStack && camelot !== null)

        Rectangle {
            visible: Theme.isStack && (match > 0 || syncable)
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: parent.height - 6
            radius: 1.5
            color: match == 2 ? "#4ee04e" : (match == 1 ? "#a6e36b" : "#e3c85a")
        }
    }

    // Green: within 3% of the reference BPM (also half/double tempo),
    // yellow: within 6%
    component BpmDelegate: DefaultDelegate {
        readonly property real distance: Harmony.bpmDistancePercent(display, root.referenceBpm)
        textColor: distance <= 3 ? "#4ee04e" : (distance <= 6 ? "#e3c85a" : baseTextColor)
        textBold: distance <= 6
    }

    // Stems playable for the track (stem file or MIXXX/STEMS on the drive)
    component StemsDelegate: LibraryComponent.Cell {
        id: stemsCell
        readonly property var caps: capabilities

        LibraryComponent.Track {
            anchors.fill: parent
            capabilities: stemsCell.caps
            onPressed: {
                if (pressedButtons == Qt.LeftButton)
                    tableView.selectionModel.selectRow(row);
            }
            onDoubleClicked: {
                tableView.selectionModel.selectRow(row);
                tableView.loadSelectedTrackIntoNextAvailableDeck(false);
            }
        }
        Rectangle {
            // (read for the cells of this column only)
            visible: cellData?.has_stems === true
            // Stage: at the start of the cell, square (the end of the column is where the LOAD
            // buttons of the selected row go, see TrackList.qml)
            anchors.centerIn: Theme.isStage ? undefined : parent
            anchors.verticalCenter: Theme.isStage ? parent.verticalCenter : undefined
            anchors.left: Theme.isStage ? parent.left : undefined
            anchors.leftMargin: Theme.isStage ? 8 : 0
            width: stemsLabel.implicitWidth + 10
            height: stemsLabel.implicitHeight + 2
            radius: Theme.isStage ? 1 : Theme.radiusSmall - 1
            color: "#1f4a2a"
            border.width: 1
            border.color: "#4ee04e"

            Text {
                id: stemsLabel

                anchors.centerIn: parent
                text: "STEMS"
                color: "#9dff9d"
                font.family: Theme.fontFamily
                font.pixelSize: Qt.platform.os === "android" ? 9 : 11
                font.weight: Theme.weightLabel
                font.letterSpacing: 0.4
            }
        }
    }

    // The marks of a track: the star (a favourite or not, no 1-5 votes, kept in the rating of
    // the track) and the skull (dangerous to play in an evening: good, but not for dancing;
    // kept by file), both in library/favouritetracks.h. Small, at the start of the row, almost
    // invisible while they are off; a tap on one turns it on and off. The controller goes
    // through them in turn on the decks (FLX4: SHIFT + BEAT arrows: star, star and skull,
    // none) and on the highlighted row (SHIFT + MASTER CUE).
    component FavouriteDelegate: LibraryComponent.Cell {
        id: starCell

        // (read for the cells of this column only)
        readonly property bool on: cellData?.favourite === true
        readonly property bool skullOn: cellData?.skull === true

        Row {
            anchors.centerIn: parent
            spacing: 0

            Item {
                height: starCell.height
                width: starCell.width / 2

                MouseArea {
                    anchors.fill: parent
                    onPressed: tableView.selectionModel.selectRow(row)
                    onClicked: tableView.model.toggleFavourite(row)
                }
                Text {
                    anchors.centerIn: parent
                    text: starCell.on ? "\u2605" : "\u2606"
                    color: starCell.on ? Theme.favouriteColor : Theme.textMutedColor
                    opacity: starCell.on ? 1 : 0.3
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.isStage ? 17 : (Qt.platform.os === "android" ? 13 : 16)
                }
            }
            Item {
                height: starCell.height
                width: starCell.width / 2

                MouseArea {
                    anchors.fill: parent
                    onPressed: tableView.selectionModel.selectRow(row)
                    onClicked: tableView.model.toggleSkull(row)
                }
                Text {
                    anchors.centerIn: parent
                    text: "\u2620"
                    color: starCell.skullOn ? Theme.skullColor : Theme.textMutedColor
                    opacity: starCell.skullOn ? 1 : 0.3
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.isStage ? 17 : (Qt.platform.os === "android" ? 13 : 16)
                }
            }
        }
    }

    defaultColumns: [
        Mixxx.TrackListColumn {
            // No cover column on phones (width 0: TableView creates no cells
            // for it): covers are shown on the decks, and loading one per row
            // made scrolling stutter
            preferredWidth: Qt.platform.os === "android" ? 0 : 110

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Album

            delegate: Rectangle {
                // Track color behind the cover. No color (the model gives
                // black for a track without one): the list shows through
                // instead of a black block
                color: {
                    const c = cellData.decoration;
                    return c && c.valid && c.r + c.g + c.b > 0 ? c : "transparent";
                }
                implicitHeight: Qt.platform.os === "android" ? 22 : 30

                Image {
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    source: cellData.cover_art
                    // Decode a thumbnail, not the full size embedded cover
                    sourceSize.width: 96
                    sourceSize.height: 96
                    clip: true
                    asynchronous: true
                }
            }
        },
        // FIXME: WaveformOverview is currently disabled due to performance limitation. Like for the legacy UI, a cache likely needs to be implemented to help
        // Mixxx.TrackListColumn {
        //     label: qsTr("Preview")
        //     fillSpan: 3
        //     preferredWidth: 300
        //     columnIdx: Mixxx.TrackListColumn.SQLColumns.Title

        //     delegate: LibraryCell {
        //         // implicitHeight: 30
        //         anchors.fill: parent

        //         readonly property var trackProxy: track

        //         Drag.active: dragArea.drag.active
        //         Drag.dragType: Drag.Automatic
        //         Drag.supportedActions: Qt.CopyAction
        //         Drag.mimeData: {
        //             "text/uri-list": file_url,
        //             "text/plain": file_url
        //         }

        //         LibraryComponent.Track {
        //             id: dragArea
        //             anchors.fill: parent
        //             capabilities: parent.capabilities

        //             onPressed: {
        //                 if (pressedButtons == Qt.LeftButton) {
        //                     tableView.selectionModel.selectRow(row);
        //                     parent.dragImage.grabToImage((result) => {
        //                             parent.Drag.imageSource = result.url;
        //                     });
        //                 } else {
        //                 }
        //             }
        //             onDoubleClicked: {
        //                 tableView.selectionModel.selectRow(row);
        //                 tableView.loadSelectedTrackIntoNextAvailableDeck(false);
        //             }
        //         }

        //         Mixxx.WaveformOverview {
        //             anchors.fill: parent
        //             channels: Mixxx.WaveformOverview.Channels.LeftChannel
        //             renderer: Mixxx.WaveformOverview.Renderer.Filtered
        //             colorHigh: Theme.white
        //             colorMid: Theme.blue
        //             colorLow: Theme.green
        //             track: trackProxy
        //         }
        //         Rectangle {
        //             id: border
        //             color: Theme.darkGray2
        //             width: 1
        //             anchors {
        //                 top: parent.top
        //                 bottom: parent.bottom
        //                 right: parent.right
        //             }
        //         }
        //     }

        // },
        // The star and the skull (see FavouriteDelegate); clicking its header sorts the stars
        // first. Keep it second: libraryColumnKinds in TrackList.qml follows this order.
        Mixxx.TrackListColumn {
            label: "\u2605"
            preferredWidth: Qt.platform.os === "android" ? 44 : 56

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Rating
            delegate: FavouriteDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Title")
            fillSpan: 3
            columnIdx: Mixxx.TrackListColumn.SQLColumns.Title

            // 16 dp at the start for the tick of a played track (the header: TrackList.qml)
            delegate: TitleDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Artist")
            fillSpan: 2

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Artist
            delegate: DefaultDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Album")
            fillSpan: 1
            // Hidden on phones (0 width): title, artist, BPM and key matter most
            preferredWidth: Qt.platform.os === "android" ? 0 : -1

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Album
            delegate: DefaultDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Year")
            preferredWidth: Qt.platform.os === "android" ? 0 : 80

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Year
            delegate: DefaultDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Bpm")
            preferredWidth: 60

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Bpm
            delegate: BpmDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Key")
            preferredWidth: 70

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Key
            delegate: KeyDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Stems")
            preferredWidth: 64

            columnIdx: Mixxx.TrackListColumn.SQLColumns.FileType
            delegate: StemsDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("File Type")
            preferredWidth: Qt.platform.os === "android" ? 0 : 70

            columnIdx: Mixxx.TrackListColumn.SQLColumns.FileType
            delegate: DefaultDelegate { }
        },
        Mixxx.TrackListColumn {
            label: qsTr("Bitrate")
            preferredWidth: Qt.platform.os === "android" ? 0 : 70

            columnIdx: Mixxx.TrackListColumn.SQLColumns.Bitrate
            delegate: DefaultDelegate { }
        },
        // Track length (ColumnCache COLUMN_LIBRARYTABLE_DURATION = 12, not in
        // the SQLColumns enum). Hidden here (0 width); every interface profile shows
        // it, the width is set in TrackList.qml (profileWidthOf). Keep it last, and the order of
        // these columns in step with libraryColumnKinds there.
        Mixxx.TrackListColumn {
            label: qsTr("Time")
            preferredWidth: 0

            columnIdx: 12
            delegate: DefaultDelegate { }
        }
    ]
    // USB drives: exported with rekordbox, or plain ones with audio files in
    // folders (all their tracks and their folders). Found in the background.
    // First in the list, above the library (Browser.qml hides the entry without a drive on Android)
    Mixxx.LibraryRekordboxSource {
        label: qsTr("USB / rekordbox")
        columns: root.defaultColumns
    }
    Mixxx.LibraryAllTrackSource {
        label: qsTr("All...")
        columns: root.defaultColumns
    }
    // The tracks with the star (one star per track, see FavouriteDelegate)
    Mixxx.LibraryFavouritesSource {
        label: qsTr("Favourites")
        columns: root.defaultColumns
    }
    // Club only (Browser.qml hides the entry in the other profiles): the
    // tracks that fit a deck, see matchDeck above. The list is a search of
    // its own, the text field of the track list is off for it.
    Mixxx.LibraryMatchingSource {
        id: matchingSource

        label: qsTr("Matching")
        columns: root.defaultColumns
    }
    // Ways to split the library: playlists and crates (Mixxx), artists and
    // folders (groups of the library tracks)
    Mixxx.LibraryPlaylistSource {
        label: qsTr("Playlists")
        columns: root.defaultColumns
    }
    Mixxx.LibraryCrateSource {
        label: qsTr("Crates")
        columns: root.defaultColumns
    }
    // The sessions played, newest first; hidden until something has been
    // played (Browser.qml)
    Mixxx.LibraryHistorySource {
        label: qsTr("History")
        columns: root.defaultColumns
    }
    Mixxx.LibraryArtistSource {
        label: qsTr("Artists")
        columns: root.defaultColumns
    }
    // The tracks by genre (genre tag), one entry per genre with its number of
    // tracks (17/12/2026); a USB drive has its own "Genres" entry
    Mixxx.LibraryGenreSource {
        label: qsTr("Genres")
        columns: root.defaultColumns
    }
    Mixxx.LibraryFolderSource {
        label: qsTr("Folders")
        columns: root.defaultColumns
    }
    // Folders: quick links, removable devices (USB drives) and the local
    // storage. The columns are the ones of the file browser model, not the
    // library ones.
    Mixxx.LibraryBrowseSource {
        label: qsTr("Locale")

        Mixxx.TrackListColumn {
            label: qsTr("Filename")
            fillSpan: 3
            columnIdx: 1
            delegate: DefaultDelegate { }
        }
        Mixxx.TrackListColumn {
            label: qsTr("Title")
            fillSpan: 2
            columnIdx: 3
            delegate: DefaultDelegate { }
        }
        Mixxx.TrackListColumn {
            label: qsTr("Artist")
            fillSpan: 2
            columnIdx: 2
            delegate: DefaultDelegate { }
        }
        Mixxx.TrackListColumn {
            label: qsTr("Bpm")
            preferredWidth: 60
            columnIdx: 11
            delegate: BpmDelegate { }
        }
        Mixxx.TrackListColumn {
            label: qsTr("Key")
            preferredWidth: 70
            columnIdx: 12
            delegate: KeyDelegate { }
        }
    }
}
