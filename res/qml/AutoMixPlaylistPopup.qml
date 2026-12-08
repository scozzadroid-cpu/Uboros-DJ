import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Where Auto Mix may pick from: opened by a long press on the AUTO MIX button.
// "All tracks" (nothing ticked) or one or more playlists: the tracks of all the ticked
// playlists are one pool, Auto Mix does not have to finish one before the next. When the
// pool is used up it goes back to all tracks by itself (AutoMixNotice warns first).
// The choice lives while the app runs.
Popup {
    id: root

    readonly property bool italian: Qt.locale().name.startsWith("it")
    // [{id, name, tracks}], read when the popup opens
    property var items: []
    // Ids ticked now (from the AutoMix singleton)
    readonly property var chosen: Mixxx.AutoMix.playlists

    function isChosen(id) {
        return root.chosen.indexOf(id) >= 0;
    }

    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    modal: false
    padding: 12
    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    onAboutToShow: root.items = Mixxx.AutoMix.availablePlaylists()

    background: Rectangle {
        border.color: Theme.deckLineColor
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: ColumnLayout {
        spacing: 8

        Text {
            Layout.fillWidth: true
            color: "#4ee04e"
            elide: Text.ElideRight
            font.capitalization: Font.AllUppercase
            font.family: Theme.fontFamily
            font.letterSpacing: 1.2
            font.pixelSize: 12
            font.weight: Theme.weightLabel
            text: root.italian ? "Auto Mix pesca da" : qsTr("Auto Mix picks from")
        }
        // All tracks = nothing ticked
        Skin.AutoMixPlaylistRow {
            Layout.fillWidth: true
            checked: root.chosen.length === 0
            name: root.italian ? "Tutti i brani" : qsTr("All tracks")
            detail: ""

            onToggled: Mixxx.AutoMix.clearPlaylists()
        }
        ListView {
            id: list

            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 260)
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            model: root.items
            spacing: 2

            delegate: Skin.AutoMixPlaylistRow {
                required property var modelData

                checked: root.isChosen(modelData.id)
                detail: modelData.tracks
                name: modelData.name
                width: list.width

                onToggled: Mixxx.AutoMix.setPlaylistSelected(modelData.id, !checked)
            }

            ScrollBar.vertical: ScrollBar {
            }
        }
        Text {
            Layout.fillWidth: true
            color: Theme.textMutedColor
            font.family: Theme.fontFamily
            font.pixelSize: 11
            text: root.italian ? "Si usano tutti i brani delle playlist scelte, in qualsiasi ordine. Quando finiscono, Auto Mix torna a tutti i brani e lo segnala sullo schermo." : qsTr("All the tracks of the ticked playlists are used, in any order. When they run out, Auto Mix goes back to all tracks and tells you on screen.")
            visible: root.chosen.length > 0
            wrapMode: Text.WordWrap
        }
        // Mix points from the song structure (phrases, drop, outro) when the
        // detector is sure; off = the old points (cues / 32 beats before the end)
        Skin.AutoMixPlaylistRow {
            Layout.fillWidth: true
            checked: Mixxx.AutoMix.structureMix
            detail: ""
            name: root.italian ? "Punti di mix dalla struttura del brano" : qsTr("Mix points from the song structure")

            onToggled: Mixxx.AutoMix.structureMix = !Mixxx.AutoMix.structureMix
        }
        Skin.Button {
            Layout.alignment: Qt.AlignRight
            activeColor: Theme.white
            implicitWidth: 90
            text: root.italian ? "Fatto" : qsTr("Done")

            onClicked: root.close()
        }
    }
}
