import ".." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../Theme"

// The menu of a track (long press, right click), one for the whole list (TrackList.qml). Not in the
// cells: they go away when the model reads its rows again (a download or an analysis that ends),
// and the open menu went with them. It acts on the track it was opened for, whatever the rows do.
Item {
    id: root

    readonly property var library: Mixxx.Library
    property var capabilities: Mixxx.LibraryTrackListModel.Capability.None
    // The list and the row it was opened on
    property var model: null
    property int row: -1
    property string fileUrl: ""
    property var track: null
    property int openMenus: 0

    // `track` is undefined in the lists of files (a drive, a folder), see pickedTrack()
    function openFor(model, row, track, capabilities, scenePosition) {
        root.capabilities = capabilities;
        root.model = model;
        root.row = row;
        root.fileUrl = model.getUrl(row).toString();
        root.track = track ?? null;
        contextMenuLoader.active = true;
        const position = root.mapFromItem(null, scenePosition.x, scenePosition.y);
        contextMenuLoader.item.popup(position.x, position.y);
    }

    // In a list of files getTrack() puts the file in the library: only when an entry of the menu
    // needs it, not when the menu opens. The rows may have moved in the meantime.
    function pickedTrack() {
        if (!root.track && root.model) {
            const rows = root.model.rowCount();
            let at = root.row;
            if (at >= rows || root.model.getUrl(at).toString() !== root.fileUrl) {
                at = rows - 1;
                while (at >= 0 && root.model.getUrl(at).toString() !== root.fileUrl)
                    at--;
            }
            root.track = at >= 0 ? root.model.getTrack(at) : null;
        }
        return root.track;
    }

    // Nothing open any more: the track is let go (it is saved when nobody holds it)
    function release() {
        if (root.openMenus > 0 || newPlaylistLoader.active)
            return;
        root.track = null;
        root.model = null;
    }

    onOpenMenusChanged: Qt.callLater(root.release)

    function hasCapabilities(caps) {
        return (root.capabilities & caps) == caps;
    }

    function notify(text, warning) {
        const mainWindow = root.ApplicationWindow.window;
        if (mainWindow && mainWindow.showNotice)
            mainWindow.showNotice(text, warning);
    }

    function loadTo(group) {
        const track = root.pickedTrack();
        if (track)
            Mixxx.PlayerManager.getPlayer(group).loadTrack(track);
        else
            root.notify(qsTr("This track is no longer in the list"), true);
    }

    // Add to playlists (17/12/2026): any track of a list can go in one of the user's playlists,
    // the results of a plugin search too (they stay out of "All tracks" but show in the playlist)
    function addToPlaylist(playlistId) {
        const track = root.pickedTrack();
        const there = root.library.isInPlaylist(track, playlistId);
        const added = !there && root.library.addToPlaylist(track, playlistId);
        const list = root.library.playlists().find(p => p.id === playlistId);
        const name = list ? list.name : "";
        if (added)
            root.notify(qsTr("Added to %1").arg(name), false);
        else if (there)
            root.notify(qsTr("Not added: it is already in %1").arg(name), true);
        else
            root.notify(qsTr("The track could not be added to %1. Try again").arg(name), true);
    }

    // The menu tree is created on demand, the first time
    Loader {
        id: contextMenuLoader
        active: false
        sourceComponent: contextMenuComponent
    }

    // The window to name a new playlist, made on demand like the menu
    Loader {
        id: newPlaylistLoader
        active: false
        sourceComponent: newPlaylistComponent

        onActiveChanged: Qt.callLater(root.release)
    }

    Component {
        id: newPlaylistComponent

        Popup {
            id: newPlaylistPopup

            // Why the playlist was not made; the window stays open
            property string problem: ""

            function create() {
                const id = root.library.createPlaylist(nameField.text);
                if (id < 0) {
                    problem = nameField.text.trim() === "" ? qsTr("Write a name for the playlist") : qsTr("The playlist could not be created. Try again");
                    return;
                }
                root.addToPlaylist(id);
                close();
            }

            parent: Overlay.overlay
            anchors.centerIn: parent
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            modal: true
            padding: 16
            width: Math.min(420, parent ? parent.width - 40 : 420)

            onClosed: newPlaylistLoader.active = false
            Component.onCompleted: {
                open();
                nameField.forceActiveFocus();
            }

            background: Rectangle {
                border.color: Theme.deckLineColor
                color: Theme.darkGray2
                radius: 10
            }

            contentItem: ColumnLayout {
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    color: Theme.white
                    font.bold: true
                    font.pixelSize: 18
                    text: qsTr("New playlist")
                }
                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    color: Theme.white
                    placeholderText: qsTr("Name")
                    selectByMouse: true
                    background: Skin.EmbeddedBackground {
                    }
                    onAccepted: newPlaylistPopup.create()
                    onTextEdited: newPlaylistPopup.problem = ""
                }
                Text {
                    Layout.fillWidth: true
                    color: Theme.errorColor
                    font.pixelSize: 14
                    text: newPlaylistPopup.problem
                    visible: text !== ""
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    Layout.fillWidth: true

                    Item {
                        Layout.fillWidth: true
                    }
                    Skin.Button {
                        activeColor: Theme.white
                        text: qsTr("Cancel")

                        onClicked: newPlaylistPopup.close()
                    }
                    Skin.Button {
                        activeColor: Theme.green
                        enabled: nameField.text.trim() !== ""
                        text: qsTr("Create and add")

                        onClicked: newPlaylistPopup.create()
                    }
                }
            }
        }
    }

    // Counted while it is open (on a phone a menu closes when its submenu opens)
    component CountedMenu: Menu {
        onVisibleChanged: root.openMenus += visible ? 1 : -1
    }

    Component {
        id: contextMenuComponent

        CountedMenu {
            title: qsTr("File")

            CountedMenu {
                title: qsTr("Load to")
                enabled: root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToDeck) || root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToSampler) || root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToPreviewDeck)

                CountedMenu {
                    id: loadToDeckMenu
                    title: qsTr("Deck")
                    enabled: root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToDeck)
                    Instantiator {
                        model: 4
                        delegate: MenuItem {
                            required property int modelData
                            text: qsTr("Deck %1").arg(modelData + 1)
                            onTriggered: root.loadTo(`[Channel${modelData + 1}]`)
                        }

                        onObjectAdded: (index, object) => loadToDeckMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => loadToDeckMenu.removeItem(object)
                    }
                }

                CountedMenu {
                    title: qsTr("Sampler")
                    enabled: root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToSampler)
                }
            }

            CountedMenu {
                id: addToPlaylistMenu

                // Read again each time the menu opens: playlists come and go
                property var playlists: []

                title: qsTr("Add to playlists")
                onAboutToShow: playlists = root.library.playlists()

                Instantiator {
                    model: addToPlaylistMenu.playlists
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name
                        onTriggered: root.addToPlaylist(modelData.id)
                    }

                    onObjectAdded: (index, object) => addToPlaylistMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => addToPlaylistMenu.removeItem(object)
                }

                MenuSeparator {}

                MenuItem {
                    text: qsTr("Create New Playlist")
                    onTriggered: newPlaylistLoader.active = true
                }
            }

            CountedMenu {
                title: qsTr("Crates")
                enabled: root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.AddToTrackSet)

                MenuSeparator {}

                MenuItem {
                    enabled: false // TODO implement
                    text: qsTr("Create New Crate")
                }
            }

            CountedMenu {
                title: qsTr("Analyze")
                enabled: root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.EditMetadata) || root.hasCapabilities(Mixxx.LibraryTrackListModel.Capability.Analyze)
                MenuItem {
                    text: qsTr("Analyze")
                    onTriggered: {
                        const track = root.pickedTrack();
                        if (track)
                            root.library.analyze(track);
                    }
                }
                MenuItem {
                    enabled: false // TODO implement
                    text: qsTr("Reanalyze")
                }
                MenuItem {
                    enabled: false // TODO implement
                    text: qsTr("Reanalyze (constant BPM)")
                }
                MenuItem {
                    enabled: false // TODO implement
                    text: qsTr("Reanalyze (variable BPM)")
                }
            }
        }
    }
}
