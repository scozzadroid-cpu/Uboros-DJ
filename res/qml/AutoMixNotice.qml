import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import "Theme"

// Warning on screen when Auto Mix has no track left in the chosen playlists and goes
// back to all tracks. Sent when the next track is picked, long before the transition: the
// music never stops. A touch closes it; it takes no focus and is gone after 9 s.
Popup {
    id: root

    readonly property bool italian: Qt.locale().name.startsWith("it")

    closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
    focus: false
    modal: false
    padding: 12
    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    background: Rectangle {
        border.color: "#4ee04e"
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: Column {
        spacing: 2

        Text {
            color: "#4ee04e"
            font.capitalization: Font.AllUppercase
            font.family: Theme.fontFamily
            font.letterSpacing: 1.2
            font.pixelSize: 12
            font.weight: Theme.weightLabel
            text: root.italian ? "Auto Mix: playlist finita" : qsTr("Auto Mix: playlists used up")
        }
        Text {
            color: Theme.white
            font.family: Theme.fontFamily
            font.pixelSize: 15
            text: root.italian ? "Nessun brano adatto rimasto: da ora pesca da tutti i brani." : qsTr("No suitable track left: from now on it picks from all tracks.")
            width: root.availableWidth
            wrapMode: Text.WordWrap
        }
    }

    Timer {
        id: hideTimer

        interval: 9000

        onTriggered: root.close()
    }
    Connections {
        function onPlaylistsExhausted() {
            root.open();
            hideTimer.restart();
        }

        target: Mixxx.AutoMix
    }
}
