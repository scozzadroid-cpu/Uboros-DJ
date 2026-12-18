import ".." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../Theme"

MouseArea {
    id: dragArea

    required property var capabilities

    readonly property var library: Mixxx.Library

    // On touch screens dragging must scroll the list, not move the cell
    drag.target: Qt.platform.os === "android" ? null : value
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    onClicked: (mouse) => {
        if (mouse.button === Qt.RightButton)
            openContextMenu()
    }
    onPressAndHold: (mouse) => {
        // Long press opens the menu on touch screens too ("Load to" deck)
        if (mouse.source === Qt.MouseEventNotSynthesized || Qt.platform.os === "android")
            openContextMenu()
    }

    // The menu tree is created on demand: one per cell (hundreds in the
    // track table, recreated while scrolling) was a large hidden cost.
    function openContextMenu() {
        contextMenuLoader.active = true;
        contextMenuLoader.item.popup();
    }

    Loader {
        id: contextMenuLoader
        active: false
        sourceComponent: contextMenuComponent
    }

    function hasCapabilities(caps) {
        return (dragArea.capabilities & caps) == caps;
    }

    function cellTrack() {
        return cellData.track ?? tableView.model.getTrack(row);
    }

    // Add to playlists (17/12/2026): any track of a list can go in one of the user's playlists,
    // the results of a plugin search too (they stay out of "All tracks" but show in the playlist)
    function addToPlaylist(playlistId) {
        library.addToPlaylist(cellTrack(), playlistId);
    }

    // The window to name a new playlist, made on demand like the menu
    Loader {
        id: newPlaylistLoader
        active: false
        sourceComponent: newPlaylistComponent
    }

    Component {
        id: newPlaylistComponent

        Popup {
            id: newPlaylistPopup

            function create() {
                const id = dragArea.library.createPlaylist(nameField.text);
                if (id >= 0)
                    dragArea.addToPlaylist(id);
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

    Component {
        id: contextMenuComponent

        Menu {
            id: contextMenu
            title: qsTr("File")

            Menu {
                title: qsTr("Load to")
                enabled: {
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToDeck) ||
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToSampler) ||
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToPreviewDeck)
                }

                Menu {
                    id: loadToDeckMenu
                    title: qsTr("Deck")
                    enabled: hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToDeck)
                    Instantiator {
                        model: 4
                        delegate: MenuItem {
                            text: qsTr("Deck %1").arg(modelData+1)
                            onTriggered: Mixxx.PlayerManager.getPlayer(`[Channel${modelData+1}]`).loadTrack(cellData.track ?? tableView.model.getTrack(row))
                        }

                        onObjectAdded: (index, object) => loadToDeckMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => loadToDeckMenu.removeItem(object)
                    }
                }

                Menu {
                    title: qsTr("Sampler")
                    enabled: hasCapabilities(Mixxx.LibraryTrackListModel.Capability.LoadToSampler)
                }

                // Instantiator {
                //     id: recentFilesInstantiator
                //     model: settings.recentFiles
                //     delegate: MenuItem {
                //         text: settings.displayableFilePath(modelData)
                //         onTriggered: loadFile(modelData)
                //     }

                //     onObjectAdded: (index, object) => recentFilesMenu.insertItem(index, object)
                //     onObjectRemoved: (index, object) => recentFilesMenu.removeItem(object)
                // }
            }

            Menu {
                id: addToPlaylistMenu

                // Read again each time the menu opens: playlists come and go
                property var playlists: []

                title: qsTr("Add to playlists")
                onAboutToShow: playlists = dragArea.library.playlists()

                Instantiator {
                    model: addToPlaylistMenu.playlists
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name
                        onTriggered: dragArea.addToPlaylist(modelData.id)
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

            Menu {
                id: addToCrateMenu
                title: qsTr("Crates")
                enabled: {
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.AddToTrackSet)
                }

                MenuSeparator {}

                MenuItem {
                    enabled: false // TODO implement
                    text: qsTr("Create New Crate")
                }
            }

            Menu {
                id: analyzeMenu
                title: qsTr("Analyze")
                enabled: {
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.EditMetadata)||
                    hasCapabilities(Mixxx.LibraryTrackListModel.Capability.Analyze)
                }
                MenuItem {
                    text: qsTr("Analyze")
                    onTriggered: {
                        library.analyze(cellData.track)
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
