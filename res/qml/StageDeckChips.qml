import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": the state chips of the deck bar of the other interfaces (same
// controls, same words, same colors) in the title band of a deck panel, each shown only
// while it has something to say: the analysis of the loaded track in progress; KEY SYNC with
// its state (waiting, armed, no key, Auto Mix) or refused (NO KSYNC, flashing); the EQ not
// flat while stems are in use; STEMS (a tap separates the stems of this track now, as SMART
// CFX does); the star and the skull of the library (a tap turns one off).
Row {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group
    readonly property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    readonly property bool loaded: trackLoadedControl.value != 0
    // The panel of the stem mode says the EQ warning itself while it is up
    property bool stemPanelUp: false
    readonly property real analysisProgress: root.deckPlayer ? root.deckPlayer.analysisProgress : -1

    // A chip: a small flat box lit in its color
    component Chip: Rectangle {
        id: chip

        property bool active: false
        // A chip that does something on a tap (the box is small: the touch area is not)
        property bool tappable: false
        property alias text: label.text
        property color tint: Theme.white

        signal tapped

        border.color: chip.tint
        border.width: 1
        color: Qt.darker(chip.tint, 3)
        height: 16
        implicitWidth: label.implicitWidth + 10
        visible: chip.active

        Skin.StageText {
            id: label

            anchors.centerIn: parent
            color: chip.tint
            font.pixelSize: 10
            font.weight: Theme.weightLabel
        }
        TapHandler {
            enabled: chip.tappable
            margin: 6

            onTapped: chip.tapped()
        }
    }

    height: 16
    spacing: 4

    // Analysis of the loaded track (waveform, beats, key) in progress
    Chip {
        active: root.loaded && root.analysisProgress >= 0
        text: qsTr("Analyzing %1%").arg(Math.round(root.analysisProgress * 100))
        tint: Theme.stageBlue
    }
    // KEY SYNC: KSYNC (the track that comes in follows), KSYNC … (waits: nothing plays, or no
    // other deck has a key yet), KSYNC ! in red (the incoming track has no key), KSYNC · (armed,
    // no incoming track), KSYNC AUTO (Auto Mix does it); NO KSYNC flashing in red = refused a
    // moment ago (no key on this track or on the other ones); KSYNC ✓ in green = following and
    // the audio of the two tracks confirms the shift (key_sync_confirmed)
    Chip {
        active: keySyncControl.value > 0 || keyRefusedControl.value > 0
        opacity: keyRefusedControl.value > 0 && !refuseTimer.blinkOn ? 0.25 : 1
        text: keyRefusedControl.value > 0 ? "NO KSYNC" : keySyncStatusControl.value === 4 ? "KSYNC AUTO" : (keySyncStatusControl.value === 3 ? "KSYNC ·" : (keySyncStatusControl.value === 2 ? "KSYNC !" : (keySyncStatusControl.value === 1 ? "KSYNC …" : (keySyncConfirmedControl.value > 0 ? "KSYNC ✓" : "KSYNC"))))
        tint: keyRefusedControl.value > 0 || keySyncStatusControl.value === 2 ? Theme.errorColor : (keySyncStatusControl.value === 4 ? "#7be0a0" : (keySyncStatusControl.value === 1 || keySyncStatusControl.value === 3 ? "#a08a4a" : (keySyncConfirmedControl.value > 0 ? Theme.green : "#ffd24a")))
    }
    // Stems in use and the EQ not flat
    Chip {
        active: eqWarning.text !== "" && !root.stemPanelUp
        opacity: eqWarning.lit ? 1 : 0.25
        text: eqWarning.text
        tint: "#ff9a3c"
    }
    // Instant stems: progress, green when ready. Tap: separate the stems of this track now
    Chip {
        readonly property real progress: stemProgressControl.value
        // Stems asked for a track longer than any of them: said here for a few seconds
        readonly property bool tooLong: stemsTooLongControl.value > 0

        active: tooLong || progress >= 0
        tappable: true
        text: tooLong ? "NO STEMS: TOO LONG" : (progress >= 1 ? "STEMS" : (progress > 0 ? "STEMS " + Math.floor(progress * 100) + "%" : "STEMS ▶"))
        tint: tooLong ? "#ff9a3c" : (progress >= 1 ? "#40ff60" : "#33c8ff")

        onTapped: stemSeparateControl.value = 1
    }
    // The marks of the library: a star (favourite) and a skull (dangerous to play), each only
    // when on; a tap turns it off
    Chip {
        active: root.loaded && favouriteControl.value > 0
        tappable: true
        text: "★"
        tint: Theme.favouriteColor

        onTapped: {
            favouriteToggleControl.value = 1;
            favouriteToggleControl.value = 0;
        }
    }
    Chip {
        active: root.loaded && skullControl.value > 0
        tappable: true
        text: "☠"
        tint: Theme.skullColor

        onTapped: {
            skullToggleControl.value = 1;
            skullToggleControl.value = 0;
        }
    }
    Skin.EqWarning {
        id: eqWarning

        group: root.group
    }
    // Flashes the refused Key Sync in red
    Timer {
        id: refuseTimer

        property bool blinkOn: false

        interval: 220
        repeat: true
        running: keyRefusedControl.value > 0

        onRunningChanged: blinkOn = running
        onTriggered: blinkOn = !blinkOn
    }
    Mixxx.ControlProxy {
        id: trackLoadedControl

        group: root.group
        key: "track_loaded"
    }
    Mixxx.ControlProxy {
        id: keySyncControl

        group: root.group
        key: "key_sync_enabled"
    }
    Mixxx.ControlProxy {
        id: keySyncStatusControl

        group: root.group
        key: "key_sync_status"
    }
    Mixxx.ControlProxy {
        id: keySyncConfirmedControl

        group: root.group
        key: "key_sync_confirmed"
    }
    Mixxx.ControlProxy {
        id: keyRefusedControl

        group: root.group
        key: "key_sync_refused"
    }
    Mixxx.ControlProxy {
        id: stemProgressControl

        group: root.group
        key: "stem_progress"
    }
    Mixxx.ControlProxy {
        id: stemsTooLongControl

        group: root.group
        key: "stems_too_long"
    }
    Mixxx.ControlProxy {
        id: stemSeparateControl

        group: root.group
        key: "stem_separate"
    }
    Mixxx.ControlProxy {
        id: favouriteControl

        group: root.group
        key: "favorite"
    }
    Mixxx.ControlProxy {
        id: favouriteToggleControl

        group: root.group
        key: "favorite_toggle"
    }
    Mixxx.ControlProxy {
        id: skullControl

        group: root.group
        key: "skull"
    }
    Mixxx.ControlProxy {
        id: skullToggleControl

        group: root.group
        key: "skull_toggle"
    }
}
