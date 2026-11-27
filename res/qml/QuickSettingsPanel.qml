import "." as Skin
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Quick settings of the DJ view: a panel that drops from the toolbar (like the quick
// settings of Android), opened by the gear button or by dragging the toolbar down.
// It does not darken or block the decks: a touch outside closes it.
Popup {
    id: root

    // The whole Dashboard, for what is not in the panel
    signal openDashboard

    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    modal: false
    padding: 12

    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    background: Rectangle {
        border.color: Theme.deckLineColor
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: ColumnLayout {
        spacing: 10

        Text {
            Layout.fillWidth: true
            color: Theme.accentColor
            font.weight: Theme.weightLabel
            font.capitalization: Font.AllUppercase
            font.letterSpacing: 1.2
            font.pixelSize: 12
            text: tiles.italian ? "Impostazioni rapide" : qsTr("Quick settings")
        }
        Skin.QuickSettings {
            id: tiles

            Layout.fillWidth: true
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: tiles.italian ? "Audio, controller, deck, analisi, stem, aggiornamenti" : qsTr("Audio, controllers, decks, analysis, stems, updates")
            title: tiles.italian ? "Tutte le impostazioni (Dashboard)" : qsTr("All settings (Dashboard)")

            onClicked: {
                root.close();
                root.openDashboard();
            }
        }
    }
}
