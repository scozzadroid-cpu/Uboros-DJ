import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// The settings that are changed most, as switches that show their state: at the top
// of the Dashboard (PortraitDashboard.qml), in the panel that drops from the
// toolbar of the DJ view (QuickSettingsPanel.qml) and, on the desktop, as a section
// of the Settings (Settings/Quick.qml). Each tile writes the same setting
// as its page in the Dashboard, so the two never disagree.
GridLayout {
    id: root

    // English by default, Italian on an Italian system (as the dashboard sections)
    readonly property bool italian: Qt.locale().name.startsWith("it")

    function tr(en, it) {
        return root.italian ? it : en;
    }
    function onOff(value) {
        return value ? root.tr("On", "Attivo") : root.tr("Off", "Spento");
    }

    columnSpacing: 8
    columns: width >= 500 ? 3 : 2
    rowSpacing: 8

    Mixxx.ControlProxy {
        id: liveStems

        group: "[Stems]"
        key: "live_stems"
    }
    Mixxx.ControlProxy {
        id: perfMode

        group: "[Skin]"
        key: "performance_mode"
    }

    // One switch: the whole tile is the touch target (at least 64 px high)
    component Tile: AbstractButton {
        id: tile

        property bool on: false
        property string stateText
        property string title

        // As high as the tallest one of its row
        Layout.fillHeight: true
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: Math.max(64, labels.implicitHeight + 2 * Theme.spacingL)
        leftPadding: Theme.spacingXL
        rightPadding: Theme.spacingL
        topPadding: Theme.spacingL
        bottomPadding: Theme.spacingL

        background: Rectangle {
            border.color: tile.on ? Qt.alpha(Theme.accentColor, 0.8) : Theme.deckLineColor
            border.width: 1
            color: tile.pressed ? Qt.darker(Theme.accentColor, 1.8) : (tile.on ? Qt.alpha(Theme.accentColor, 0.18) : Theme.darkGray2)
            radius: Theme.radiusLarge

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.spacingL
                anchors.left: parent.left
                anchors.leftMargin: 1
                anchors.top: parent.top
                anchors.topMargin: Theme.spacingL
                color: tile.on ? Theme.accentColor : Theme.buttonBorderColor
                radius: 2
                width: 4
            }
        }
        contentItem: ColumnLayout {
            id: labels

            spacing: Theme.spacingXS

            Text {
                Layout.fillWidth: true
                color: Theme.white
                elide: Text.ElideRight
                font.weight: Theme.weightLabel
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBody
                maximumLineCount: 2
                text: tile.title
                wrapMode: Text.WordWrap
            }
            Text {
                Layout.fillWidth: true
                color: tile.on ? Theme.accentColor : Theme.textMutedColor
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeSmall
                maximumLineCount: 2
                text: tile.stateText
                wrapMode: Text.WordWrap
            }
            // Takes the room left in a taller row
            Item {
                Layout.fillHeight: true
            }
        }
    }

    Tile {
        on: Mixxx.Config.normalizeLevel
        stateText: root.onOff(on)
        title: root.tr("Normalize volume", "Normalizza volume")

        onClicked: Mixxx.Config.normalizeLevel = !Mixxx.Config.normalizeLevel
    }
    Tile {
        on: Mixxx.Config.stemLock
        stateText: on ? root.tr("Click = on / off", "Un click = on / off") : root.tr("Hold to use", "Da tenere premuto")
        title: root.tr("SMART CFX lock", "Blocco SMART CFX")

        onClicked: Mixxx.Config.stemLock = !Mixxx.Config.stemLock
    }
    Tile {
        on: liveStems.value > 0
        stateText: root.onOff(on)
        title: root.tr("Live stems", "Stem dal vivo")
        visible: Qt.platform.os === "android"

        onClicked: liveStems.value = on ? 0 : 1
    }
    Tile {
        on: perfMode.value > 0
        stateText: on ? root.tr("On (uses more battery)", "Attivo (più batteria)") : root.tr("Off (saves battery)", "Spento (risparmia batteria)")
        title: root.tr("Full speed", "Massime prestazioni")

        onClicked: perfMode.value = on ? 0 : 1
    }
    Tile {
        readonly property var choices: [0, 2, 5, 10, 15]

        on: Mixxx.Config.screenOffMinutes > 0
        stateText: on ? root.tr("after %1 min idle", "dopo %1 min fermo").arg(Mixxx.Config.screenOffMinutes) : root.tr("never", "mai")
        title: root.tr("Screen off", "Schermo spento")
        visible: Qt.platform.os === "android"

        onClicked: {
            const index = choices.indexOf(Mixxx.Config.screenOffMinutes);
            Mixxx.Config.screenOffMinutes = choices[(index + 1) % choices.length];
        }
    }
    Tile {
        on: Mixxx.Config.crossfaderOffAtStart
        stateText: on ? root.tr("Off at start (SMART FADER turns it on)", "Spento fino a SMART FADER") : root.tr("On at start", "Acceso all'avvio")
        title: "Crossfader"

        onClicked: Mixxx.Config.crossfaderOffAtStart = !Mixxx.Config.crossfaderOffAtStart
    }
    Tile {
        on: Mixxx.Config.burnInProtection
        stateText: root.onOff(on)
        title: root.tr("Burn-in protection", "Protezione burn-in")

        onClicked: Mixxx.Config.burnInProtection = !Mixxx.Config.burnInProtection
    }
}
