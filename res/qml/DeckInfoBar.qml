import "." as Skin
import Mixxx 1.0 as Mixxx
import Mixxx.Controls 1.0 as MixxxControls
import Qt5Compat.GraphicalEffects
import QtQuick 2.12
import "Theme"
import "Library/Harmony.js" as Harmony

Rectangle {
    id: root

    required property string group
    required property int rightColumnWidth
    // Size of the BPM number (Deck.qml: bigger on the Club minimized deck)
    property int bpmFontSize: 17
    // The small chip with the pad mode of the controller (DeckPadChip.qml);
    // off where the deck shows the pads on a strip of its own (Club)
    property bool padChip: true
    // Key / remaining time column: narrower than the BPM column (its
    // content is short), the room goes to title and artist
    readonly property int keyColumnWidth: Math.min(rightColumnWidth, 74)
    property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    property var currentTrack: deckPlayer ? deckPlayer.currentTrack : null
    property color lineColor: Theme.deckLineColor
    readonly property color deckColor: Theme.deckColor(group)
    readonly property string deckNumber: {
        const match = /(\d+)\]$/.exec(group);
        return match ? match[1] : "";
    }

    // The strip under the artist for the state chips (MASTER, SYNC, MT, STEMS ...): the
    // chips used to share the artist row and cut its name short (09/12/2026)
    readonly property int chipStrip: 14

    border.width: 1
    border.color: Theme.deckLineColor
    radius: Theme.radiusMedium
    height: 56 + 10

    // Deck color stripe on the left edge
    Rectangle {
        z: 1
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 6
        anchors.bottomMargin: 6
        width: 3
        radius: 1.5
        color: root.deckColor
    }

    Image {
        id: coverArt

        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 5
        height: 46
        width: height
        source: root.currentTrack ? root.currentTrack.coverArtUrl : ""
        sourceSize.width: 160
        sourceSize.height: 160
        visible: false
        asynchronous: true
    }

    Rectangle {
        id: coverArtCircle

        anchors.fill: coverArt
        radius: height / 2
        visible: false
    }

    OpacityMask {
        anchors.fill: coverArt
        source: coverArt
        maskSource: coverArtCircle
    }

    Rectangle {
        id: spinnyCircle

        anchors.fill: coverArt
        radius: height / 2
        border.width: 2
        border.color: Qt.darker(root.deckColor, 1.6)
        color: "transparent"
    }

    // Deck number, in the deck color
    Rectangle {
        z: 2
        anchors.right: coverArt.right
        anchors.bottom: coverArt.bottom
        anchors.rightMargin: -3
        anchors.bottomMargin: -3
        width: 17
        height: 17
        radius: 8.5
        color: root.deckColor
        border.width: 2
        border.color: Theme.deckBackgroundColor

        Text {
            anchors.centerIn: parent
            text: root.deckNumber
            font.pixelSize: 10
            font.bold: true
            color: "#0b0c0f"
        }
    }

    Item {
        id: spinny

        anchors.fill: coverArt

        // The Spinnies are automatically hidden if the track
        // is stopped. This is not really useful, but is nice for
        // demo'ing transitions.
        Mixxx.ControlProxy {
            group: root.group
            key: "play"
            onValueChanged: (value) => {
                spinnyIndicator.indicatorVisible = (value > 0);
            }
        }

        MixxxControls.Spinny {
            id: spinnyIndicator

            anchors.fill: parent
            group: root.group
            indicatorVisible: false

            indicator: Item {
                width: spinnyIndicator.width
                height: spinnyIndicator.height

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 2
                    height: parent.height / 2
                    color: Theme.deckTextColor
                }
            }
        }
    }

    Mixxx.ControlProxy {
        id: trackLoadedControl

        group: root.group
        key: "track_loaded"
    }

    // Empty deck, or track being opened: playback of the other deck goes on
    Text {
        id: emptyDeckText

        property string failure: ""

        visible: trackLoadedControl.value == 0
        anchors.left: coverArt.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        // With the hint under it the title moves up a little
        anchors.verticalCenterOffset: emptyDeckHint.visible ? -8 : 0
        // The spinner of "Loading…" sits in front of the text
        leftPadding: root.deckPlayer && root.deckPlayer.isLoading ? 24 : 0
        text: root.deckPlayer && root.deckPlayer.isLoading ? qsTr("Loading…") : (failure !== "" ? (failure.indexOf("File not") === 0 || failure.indexOf("Unsupported") === 0 ? failure : qsTr("Couldn't load track: %1").arg(failure)) : qsTr("Load a track"))
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textFontPixelSize
        font.weight: failure === "" ? Theme.weightLabel : Theme.weightBody
        color: failure !== "" ? Theme.errorColor : (root.deckPlayer && root.deckPlayer.isLoading ? Theme.white : Theme.lightGray2)
        elide: Text.ElideRight
        maximumLineCount: 2
        wrapMode: Text.Wrap

        Skin.Spinner {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            height: 16
            tint: root.deckColor
            visible: !!(root.deckPlayer && root.deckPlayer.isLoading)
            width: 16
        }

        Timer {
            id: failureTimer

            interval: 8000
            onTriggered: emptyDeckText.failure = ""
        }

        Connections {
            target: root.deckPlayer
            ignoreUnknownSignals: true

            function onLoadFailed(reason) {
                emptyDeckText.failure = reason;
                failureTimer.restart();
            }

            function onTrackLoading() {
                emptyDeckText.failure = "";
            }
        }
    }

    // What to do on an empty deck
    Text {
        id: emptyDeckHint

        anchors.left: emptyDeckText.left
        anchors.right: emptyDeckText.right
        anchors.top: emptyDeckText.bottom
        anchors.topMargin: 2
        color: Theme.textMutedColor
        elide: Text.ElideRight
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textFontPixelSize - 2
        text: qsTr("Pick one in the library")
        visible: emptyDeckText.visible && emptyDeckText.failure === "" && !(root.deckPlayer && root.deckPlayer.isLoading) && root.height >= 50
    }

    // Track title: scrolls (marquee) when it does not fit, as on a DJ player
    Item {
        id: infoBarTitle

        anchors.top: infoBarHSeparator1.top
        anchors.left: infoBarVSeparator.left
        anchors.right: infoBarHSeparator1.left
        anchors.bottom: infoBarVSeparator.bottom
        clip: true

        readonly property real overflow: Math.max(0, titleText.implicitWidth - width)

        Skin.EmbeddedText {
            id: titleText

            text: root.currentTrack ? root.currentTrack.title : ""
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: Math.max(implicitWidth, parent.width)
            horizontalAlignment: Text.AlignLeft
            font.weight: Theme.weightStrong
            font.pixelSize: Theme.textFontPixelSize
            elide: Text.ElideNone
            color: Theme.white
            x: 0

            onTextChanged: infoBarTitle.resetScroll()
        }

        // The marquee runs only while the title is shown (not with the DJ view
        // hidden or the screen asleep: an endless animation keeps the window
        // rendering every frame)
        // and only while the deck plays: a stopped deck with a long title
        // kept the window redrawing at 120 Hz for nothing
        readonly property bool deckPlaying: playControl.value > 0

        function resetScroll() {
            titleScroll.stop();
            titleText.x = 0;
            if (overflow > 0 && visible && deckPlaying)
                titleScroll.restart();
        }

        onOverflowChanged: resetScroll()
        onVisibleChanged: resetScroll()
        onDeckPlayingChanged: resetScroll()

        SequentialAnimation {
            id: titleScroll

            loops: Animation.Infinite

            PauseAnimation {
                duration: 2000
            }
            NumberAnimation {
                target: titleText
                property: "x"
                from: 0
                to: -infoBarTitle.overflow
                // ~30 px per second, readable while mixing
                duration: Math.max(1000, infoBarTitle.overflow * 33)
                easing.type: Easing.Linear
            }
            PauseAnimation {
                duration: 1500
            }
            NumberAnimation {
                target: titleText
                property: "x"
                to: 0
                duration: 400
                easing.type: Easing.InOutQuad
            }
        }
    }

    Rectangle {
        id: infoBarVSeparator

        // Hidden on an empty deck: it would cross the "Load a track" hint
        opacity: trackLoadedControl.value != 0 ? 1 : 0
        anchors.left: coverArt.right
        anchors.right: root.right
        anchors.verticalCenter: root.verticalCenter
        anchors.verticalCenterOffset: -root.chipStrip / 2
        anchors.margins: 5
        height: 1
        color: root.lineColor
    }

    // Analysis of the loaded track (waveform, beats, key) in progress
    Rectangle {
        id: analysisBadge

        readonly property real progress: root.deckPlayer ? root.deckPlayer.analysisProgress : -1

        visible: progress >= 0 && trackLoadedControl.value != 0
        z: 1
        anchors.left: infoBarVSeparator.left
        anchors.bottom: root.bottom
        anchors.bottomMargin: 3
        height: analysisText.implicitHeight + 2
        width: analysisText.implicitWidth + 10
        radius: height / 2
        color: Theme.darkGray2
        border.width: 1
        border.color: Theme.accentColor

        Text {
            id: analysisText

            anchors.centerIn: parent
            text: qsTr("Analyzing %1%").arg(Math.round(analysisBadge.progress * 100))
            font.family: Theme.fontFamily
            font.pixelSize: Theme.textFontPixelSize - 5
            font.weight: Theme.weightLabel
            font.features: Theme.numericFeatures
            color: Theme.white
        }
    }

    // Bottom of the rows of text (artist, time, rate): the chip strip is under it
    Item {
        id: lowerEdge

        anchors.left: root.left
        anchors.right: root.right
        anchors.bottom: root.bottom
        anchors.bottomMargin: 5 + root.chipStrip
        height: 1
    }

    Skin.EmbeddedText {
        id: infoBarArtist

        text: root.currentTrack ? root.currentTrack.artist : ""
        anchors.top: infoBarVSeparator.bottom
        anchors.left: infoBarVSeparator.left
        anchors.right: infoBarHSeparator1.left
        anchors.bottom: lowerEdge.bottom
        horizontalAlignment: Text.AlignLeft
        font.weight: Theme.weightBody
        font.pixelSize: Theme.textFontPixelSize - 1
        color: Theme.textSecondaryColor
        elide: Text.ElideRight
    }

    // Deck state as on a DJ player's display, on a row of its own under the artist (small chips):
    // shown only when on (MASTER, SYNC, MT, Q)
    Row {
        id: statusChips

        visible: trackLoadedControl.value != 0 && !analysisBadge.visible
        anchors.left: infoBarVSeparator.left
        anchors.bottom: root.bottom
        anchors.bottomMargin: 3
        spacing: 2

        // The star (favourite) of the loaded track: shown only when it is on, so it takes no
        // room otherwise. The controller turns it on (FLX4: SHIFT + BEAT arrow of the deck);
        // a tap on it turns it off.
        Skin.StatusChip {
            text: "\u2605"
            tint: Theme.favouriteColor
            active: favouriteControl.value > 0

            TapHandler {
                // The chip is 15 px high: the finger is not
                margin: 12
                onTapped: {
                    favouriteToggleControl.value = 1;
                    favouriteToggleControl.value = 0;
                }
            }
        }

        // The skull (dangerous to play in an evening), the same way: a tap turns it off
        Skin.StatusChip {
            text: "\u2620"
            tint: Theme.skullColor
            active: skullControl.value > 0

            TapHandler {
                margin: 12
                onTapped: {
                    skullToggleControl.value = 1;
                    skullToggleControl.value = 0;
                }
            }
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

        // Pad mode of the controller (only when it reports it)
        Skin.DeckPadChip {
            group: root.group
            allowed: root.padChip
        }

        // Instant stems: progress, green when ready. Tap: separate the stems
        // of this track now (as SMART CFX)
        Skin.StatusChip {
            id: instantStemBadge

            readonly property real progress: stemProgressControl.value

            // Stems asked for a track longer than any of them: said here for a few seconds
            readonly property bool tooLong: stemsTooLongControl.value > 0

            text: tooLong
                ? "NO STEMS: TOO LONG"
                : (progress >= 1
                    ? "STEMS"
                    : (progress > 0 ? "STEMS " + Math.floor(progress * 100) + "%" : "STEMS \u25B6"))
            tint: tooLong ? "#ff9a3c" : (progress >= 1 ? "#40ff60" : "#33c8ff")
            active: tooLong || progress >= 0

            TapHandler {
                // The chip is 15 px high: the finger is not
                margin: 12
                onTapped: stemSeparateControl.value = 1
            }
        }

        // One chip for the sync: MASTER (orange) when this deck leads, SYNC (blue) when it follows
        Skin.StatusChip {
            text: syncLeaderControl.value > 0 ? "MASTER" : "SYNC"
            tint: syncLeaderControl.value > 0 ? "#ff9a3c" : "#4ec3ff"
            active: syncLeaderControl.value > 0 || syncEnabledControl.value > 0
        }

        Skin.StatusChip {
            // Master Tempo, as DJ players call keylock
            text: "MT"
            tint: "#c38bff"
            active: keylockStateControl.value > 0
        }

        Skin.StatusChip {
            // Key Sync armed: the track that comes in (a loaded deck that does not play)
            // follows the key of the one that plays; the playing one is never shifted.
            // "KSYNC …" = waiting (nothing plays, or no other deck has a key yet),
            // "KSYNC !" in red = the incoming track has no key, "KSYNC ·" = armed, no
            // incoming track, "KSYNC AUTO" = Auto Mix does it
            // "NO KSYNC" flashing in red: Key Sync was refused a moment ago (no key
            // on this track or on the other ones): it is not armed, shifting by hand works
            // "KSYNC ✓" in green: following, and the audio of the two tracks confirms
            // the shift (key_sync_confirmed 1); plain yellow "KSYNC" = not (yet) confirmed
            text: keyRefusedControl.value > 0 ? "NO KSYNC" : keySyncStatusControl.value === 4 ? "KSYNC AUTO" : (keySyncStatusControl.value === 3 ? "KSYNC ·" : (keySyncStatusControl.value === 2 ? "KSYNC !" : (keySyncStatusControl.value === 1 ? "KSYNC …" : (keySyncConfirmedControl.value > 0 ? "KSYNC ✓" : "KSYNC"))))
            tint: keyRefusedControl.value > 0 || keySyncStatusControl.value === 2 ? Theme.errorColor : (keySyncStatusControl.value === 4 ? "#7be0a0" : (keySyncStatusControl.value === 1 || keySyncStatusControl.value === 3 ? "#a08a4a" : (keySyncConfirmedControl.value > 0 ? Theme.green : "#ffd24a")))
            active: keySyncControl.value > 0 || keyRefusedControl.value > 0
            opacity: keyRefusedControl.value > 0 && !refuseTimer.blinkOn ? 0.25 : 1
        }

        // Stems in use and the EQ not flat
        Skin.StatusChip {
            text: eqWarning.text
            tint: "#ff9a3c"
            // With the stem volumes shown, the overlay says it
            active: eqWarning.text !== "" && !(stemModeOverlay.visible && stemModeOverlay.hasStems)
            opacity: eqWarning.lit ? 1 : 0.25
        }

        Mixxx.ControlProxy {
            id: keyRefusedControl

            group: root.group
            key: "key_sync_refused"
        }

        // Flashes the refused Key Sync (KSYNC chip and key pill) in red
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
            id: quantizeControl

            group: root.group
            key: "quantize"
        }

        Mixxx.ControlProxy {
            id: syncLeaderControl

            group: root.group
            key: "sync_leader"
        }

        Mixxx.ControlProxy {
            id: syncEnabledControl

            group: root.group
            key: "sync_enabled"
        }

        Mixxx.ControlProxy {
            id: keylockStateControl

            group: root.group
            key: "keylock"
        }
    }

    Rectangle {
        id: infoBarHSeparator1

        anchors.top: root.top
        anchors.bottom: root.bottom
        anchors.right: infoBarKey.left
        anchors.topMargin: 5
        anchors.bottomMargin: 5
        width: 1
        color: root.lineColor
    }

    // Key in a pill colored like the Camelot wheel
    Item {
        id: infoBarKey

        readonly property var camelot: Harmony.fromChromaticKey(keyControl.value)
        // Semitones of key shift (the shift of less than half a semitone is a
        // pitch fader nudge, not a shift) and whether to show the key after it
        readonly property int shiftSteps: Math.round(pitchAdjustControl.value)
        readonly property bool shifted: shiftSteps !== 0 && camelot !== null

        anchors.top: infoBarHSeparator1.top
        anchors.bottom: infoBarVSeparator.top
        anchors.right: infoBarHSeparator2.left
        width: root.keyColumnWidth

        Rectangle {
            anchors.centerIn: parent
            visible: keyText.text !== ""
            width: Math.min(parent.width - 6, keyText.implicitWidth + 10)
            height: Math.min(parent.height - 4, 18)
            radius: height / 2
            color: keyRefusedControl.value > 0 ? (refuseTimer.blinkOn ? Qt.darker(Theme.errorColor, 1.6) : Theme.darkGray2) : (infoBarKey.camelot ? Qt.darker(Theme.camelotColor(infoBarKey.camelot.n), 1.5) : Theme.darkGray2)
            border.width: 1
            border.color: keyRefusedControl.value > 0 ? Theme.errorColor : (infoBarKey.camelot ? Theme.camelotColor(infoBarKey.camelot.n) : Theme.deckLineColor)
        }

        Text {
            id: keyText

            anchors.centerIn: parent
            width: parent.width - 8
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            // The key after a key shift / key sync ("9A +2"), else the one of the file
            text: keyRefusedControl.value > 0 ? (keyRefusedControl.value === 1 ? "NO KEY" : "OTHER NO KEY") : infoBarKey.shifted ? Harmony.camelotText(keyControl.value) + " " + (infoBarKey.shiftSteps > 0 ? "+" : "") + infoBarKey.shiftSteps : (root.currentTrack ? root.currentTrack.keyText : "")
            font.pixelSize: 11
            font.weight: Theme.weightLabel
            color: Theme.white
        }

        // KEY SYNC (rekordbox): a tap switches it on or off. On, the deck follows the
        // key of the other deck (nearest compatible key) also when another track is
        // loaded; off, the shift stays. A long press switches it off and takes the
        // shift away. The FLX4 does it with pad 8 of the KEY SHIFT mode.
        MouseArea {
            anchors.fill: parent
            enabled: !!root.currentTrack
            onClicked: keySyncControl.value = keySyncControl.value > 0 ? 0 : 1
            onPressAndHold: {
                keySyncControl.value = 0;
                resetKeyControl.value = 1;
                resetKeyControl.value = 0;
            }
        }

        Mixxx.ControlProxy {
            id: keyControl

            group: root.group
            key: "key"
        }

        Mixxx.ControlProxy {
            id: pitchAdjustControl

            group: root.group
            key: "pitch_adjust"
        }

        Mixxx.ControlProxy {
            id: keySyncControl

            group: root.group
            key: "key_sync_enabled"
        }

        Mixxx.ControlProxy {
            id: resetKeyControl

            group: root.group
            key: "reset_key"
        }
    }

    Rectangle {
        id: infoBarHSeparator2

        anchors.top: root.top
        anchors.bottom: root.bottom
        anchors.right: infoBarRateRatio.left
        anchors.topMargin: 5
        anchors.bottomMargin: 5
        width: 1
        color: root.lineColor
    }

    Skin.EmbeddedText {
        id: infoBarRate

        anchors.top: infoBarHSeparator2.top
        anchors.bottom: infoBarVSeparator.top
        anchors.right: root.right
        anchors.rightMargin: 5
        width: root.rightColumnWidth
        // Current BPM as on a DJ player: the track's BPM times the tempo fader.
        // Not the local "bpm" of the beat grid, which wanders by a few
        // hundredths on rekordbox grids (one tempo per beat). With SYNC on,
        // the tempo that sync matches (the local "bpm"), so that synced decks
        // show the same BPM even when a grid is not constant.
        readonly property real displayBpm: fileBpmControl.value > 0 && !syncEnabledControl.value
            ? fileBpmControl.value * rateRatioControl.value
            : bpmControl.value
        // A rekordbox grid that could not be checked against the audio (its
        // two halves disagree, usually a wrong BPM): show it, like a warning
        readonly property bool unsure: root.currentTrack ? root.currentTrack.beatsUnsure : false
        text: displayBpm > 0 ? displayBpm.toFixed(2) + (unsure ? "?" : "") : "-"
        font.weight: Theme.weightStrong
        font.pixelSize: root.bpmFontSize
        font.features: Theme.numericFeatures
        // A narrow column (mixer view) makes the number smaller instead of
        // cutting it ("118...")
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 11
        color: displayBpm > 0 ? (unsure ? Theme.yellow : Theme.white) : Theme.textMutedColor

        Mixxx.ControlProxy {
            id: bpmControl

            group: root.group
            key: "bpm"
        }
    }

    Skin.EmbeddedText {
        id: infoBarRateRatio

        property real ratio: ((rateRatioControl.value - 1) * 100).toPrecision(2)

        anchors.top: infoBarVSeparator.bottom
        anchors.bottom: lowerEdge.bottom
        width: root.rightColumnWidth
        anchors.right: root.right
        anchors.rightMargin: 5
        // Difference from the original BPM of the track and tempo change,
        // as on a DJ player's display: "+2.0 (+1.6%)"
        readonly property real bpmDelta: fileBpmControl.value > 0 ? fileBpmControl.value * (rateRatioControl.value - 1) : 0
        text: {
            const percent = ((ratio > 0) ? "+" : "") + ratio.toFixed(1) + "%";
            const range = " \u00b1" + Math.round(rateRangeControl.value * 100);
            if (fileBpmControl.value <= 0)
                return percent + range;
            return ((bpmDelta > 0) ? "+" : "") + bpmDelta.toFixed(2) + " (" + percent + ")" + range;
        }

        // Tap to cycle the tempo range, shown as "±10" (SHIFT + BEAT
        // SYNC on the FLX4 is keylock now)
        TapHandler {
            onTapped: {
                const ranges = [0.06, 0.10, 0.16, 0.25];
                const current = ranges.findIndex(r => Math.abs(r - rateRangeControl.value) < 0.001);
                rateRangeControl.value = ranges[(current + 1) % ranges.length];
            }
        }

        Mixxx.ControlProxy {
            id: rateRangeControl

            group: root.group
            key: "rateRange"
        }
        font.pixelSize: 11
        font.weight: Theme.weightBody
        font.features: Theme.numericFeatures
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 10
        color: Math.abs(ratio) < 0.05 ? Theme.textMutedColor : (ratio > 0 ? "#ff9a3c" : "#4ec3ff")

        Mixxx.ControlProxy {
            id: fileBpmControl

            group: root.group
            key: "file_bpm"
        }

        Mixxx.ControlProxy {
            id: rateRatioControl

            group: root.group
            key: "rate_ratio"
        }
    }

    // Remaining time, as on a DJ player, or the time played (a tap on it): red and
    // blinking during the last 30 s of a playing track
    Skin.EmbeddedText {
        id: infoBarTime

        readonly property real remaining: Math.max(0, durationControl.value * (1 - playPositionControl.value))
        readonly property bool ending: playControl.value > 0 && durationControl.value > 0 && remaining < 30
        property bool blink: false

        anchors.top: infoBarVSeparator.bottom
        anchors.bottom: lowerEdge.bottom
        anchors.right: infoBarHSeparator2.left
        width: root.keyColumnWidth
        text: {
            if (durationControl.value <= 0)
                return "";
            const seconds = Math.floor(Theme.timeElapsed ? Math.max(0, durationControl.value * playPositionControl.value) : remaining);
            const minutes = Math.floor(seconds / 60);
            const rest = seconds % 60;
            return (Theme.timeElapsed ? "" : "-") + minutes + ":" + (rest < 10 ? "0" : "") + rest;
        }
        color: ending ? (blink ? Theme.white : "#ff3030") : Theme.deckTextColor
        font.weight: Theme.weightStrong
        font.pixelSize: 14
        font.features: Theme.numericFeatures
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 10

        // Time left / time played, on all decks. The area goes down to the edge of the bar,
        // unless the STEMS chip (a tap too) reaches this column, and not up: the key pill is there
        MouseArea {
            anchors.bottomMargin: instantStemBadge.visible && statusChips.x + instantStemBadge.x + instantStemBadge.width > infoBarTime.x ? 0 : -5 - root.chipStrip
            anchors.fill: parent
            enabled: durationControl.value > 0
            onClicked: Theme.timeElapsed = !Theme.timeElapsed
        }

        Timer {
            interval: 500
            repeat: true
            running: infoBarTime.ending && infoBarTime.visible
            onTriggered: infoBarTime.blink = !infoBarTime.blink
            onRunningChanged: infoBarTime.blink = false
        }

        Mixxx.ControlProxy {
            id: durationControl

            group: root.group
            key: "duration"
        }

        Mixxx.ControlProxy {
            id: playPositionControl

            group: root.group
            key: "playposition"
            // Android: playposition changes on every audio callback; feeds only the time text.
            // Hidden (DJ view off, screen asleep): at most once a second; caught up as soon as shown
            updateInterval: !infoBarTime.visible ? 1000 : (Qt.platform.os === "android" ? 100 : 0)
        }

        Mixxx.ControlProxy {
            id: playControl

            group: root.group
            key: "play"
        }
    }

    gradient: Gradient {
        orientation: Gradient.Horizontal

        GradientStop {
            position: 0
            color: {
                const trackColor = root.currentTrack ? root.currentTrack.color : undefined;
                if (!trackColor || !trackColor.valid)
                    return Theme.deckBackgroundColor;

                return Qt.darker(trackColor, 2);
            }
        }

        GradientStop {
            position: 1
            color: Theme.deckBackgroundColor
        }
    }

    // DDJ-FLX4 SMART CFX held: the EQ knobs drive the stems. A deck whose
    // track has no stems keeps its EQ, and says so.
    Mixxx.ControlProxy {
        id: stemModeControl

        group: "[Skin]"
        key: "stem_mode"
    }
    // SMART CFX as a switch (Dashboard): the mode stays on, the overlay says so
    Mixxx.ControlProxy {
        id: stemLockControl

        group: "[Skin]"
        key: "stem_lock"
    }

    Mixxx.ControlProxy {
        id: stemCountControl

        group: root.group
        key: "stem_count"
    }

    Mixxx.ControlProxy {
        id: stemsTooLongControl

        group: root.group
        key: "stems_too_long"
    }

    // Instant stems (StemSeparationService): -1 none, 0..1 separated share
    Mixxx.ControlProxy {
        id: stemProgressControl

        group: root.group
        key: "stem_progress"
    }

    Mixxx.ControlProxy {
        id: stemsReadyControl

        group: root.group
        key: "stems_ready"
    }

    Mixxx.ControlProxy {
        id: stemSeparateControl

        group: root.group
        key: "stem_separate"
    }

    Skin.EqWarning {
        id: eqWarning

        group: root.group
    }

    // DDJ-FLX4 stem mode: the title and the artist stay readable, the overlay only takes the place
    // of the key / time and BPM columns (a deck that is not in stem mode shows them again)
    Rectangle {
        id: stemModeOverlay

        // Real stems, or instant stems already computed at the play position
        readonly property bool hasStems: stemCountControl.value > 0 && stemsReadyControl.value > 0
        readonly property bool separating: stemProgressControl.value >= 0 && stemProgressControl.value < 1
        readonly property bool locked: stemLockControl.value > 0
        readonly property color accent: hasStems ? "#33c8ff" : "#ffb000"

        visible: stemModeControl.value > 0 && trackLoadedControl.value != 0
        z: 20
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: infoBarHSeparator1.left
        anchors.right: parent.right
        anchors.margins: 1
        radius: Math.max(0, root.radius - 1)
        color: hasStems ? "#ff102a3a" : "#ff3a2a08"

        // The overlay covers controls (key sync, tempo range): a touch on it
        // must not reach them unseen
        MouseArea {
            anchors.fill: parent
        }
        border.width: 1
        border.color: accent

        // The volume of each stem, live: 0 = silent, 100 = normal, more = amplified (up to 200)
        StemLevels {
            id: stemLevels

            group: root.group
        }

        // With stems: the mode on the left (LOCKED = stays on, HOLD = while SMART CFX is pressed),
        // then one cell per knob: the name small, the volume big, a bar with a tick at 100
        Row {
            visible: stemModeOverlay.hasStems
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 4

            Column {
                width: 42
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Text {
                    width: parent.width
                    text: qsTr("STEMS")
                    horizontalAlignment: Text.AlignHCenter
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 7
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.bold: true
                    color: "#9fe6ff"
                }
                Text {
                    width: parent.width
                    text: stemModeOverlay.locked ? qsTr("LOCKED") : qsTr("HOLD")
                    horizontalAlignment: Text.AlignHCenter
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 6
                    font.family: Theme.fontFamily
                    font.pixelSize: 9
                    font.bold: stemModeOverlay.locked
                    color: stemModeOverlay.locked ? "#ffd27a" : "#6f8fa0"
                }
                // Stems in use and the EQ not flat
                Text {
                    width: parent.width
                    visible: eqWarning.text !== ""
                    opacity: eqWarning.lit ? 1 : 0.25
                    text: eqWarning.text
                    horizontalAlignment: Text.AlignHCenter
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 6
                    font.family: Theme.fontFamily
                    font.pixelSize: 9
                    font.bold: true
                    color: "#ff9a3c"
                }
            }

            Repeater {
                // HIGH, MID and LOW knobs, in the order of the knobs on the controller
                model: [
                    {name: qsTr("VOCALS"), percent: stemLevels.vocalsPercent},
                    {name: qsTr("MELODY"), percent: stemLevels.melodyPercent},
                    {name: qsTr("DRUMS"), percent: stemLevels.drumsPercent}
                ]

                delegate: Item {
                    id: stemCell

                    required property var modelData
                    readonly property int percent: modelData.percent
                    readonly property color levelColor: stemLevels.colorFor(percent)

                    width: (parent.width - 42) / 3
                    height: parent.height

                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 6
                        spacing: 1

                        Text {
                            width: parent.width
                            text: stemCell.modelData.name
                            horizontalAlignment: Text.AlignHCenter
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 6
                            font.family: Theme.fontFamily
                            font.pixelSize: 9
                            color: "#8fb3c4"
                        }
                        Text {
                            width: parent.width
                            text: stemCell.percent
                            horizontalAlignment: Text.AlignHCenter
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 10
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.textFontPixelSize + 4
                            font.bold: true
                            font.features: Theme.numericFeatures
                            color: stemCell.levelColor
                        }
                        // 0 .. 200, the tick in the middle is the normal volume (100)
                        Item {
                            width: parent.width
                            height: 4

                            Rectangle {
                                anchors.fill: parent
                                radius: 2
                                color: Qt.rgba(1, 1, 1, 0.16)
                            }
                            Rectangle {
                                height: parent.height
                                width: parent.width * Math.min(200, stemCell.percent) / 200
                                radius: 2
                                color: stemCell.levelColor
                            }
                            Rectangle {
                                x: parent.width / 2 - 0.5
                                y: -1
                                width: 1
                                height: parent.height + 2
                                color: Qt.rgba(1, 1, 1, 0.75)
                            }
                        }
                    }
                }
            }
        }

        // Without usable stems: the knobs keep working as the EQ, and it says so in two lines
        Column {
            visible: !stemModeOverlay.hasStems
            anchors.centerIn: parent
            width: parent.width - 8
            spacing: 1

            Text {
                width: parent.width
                text: stemModeOverlay.separating
                    ? qsTr("SEPARATING %1%").arg(Math.floor(Math.max(0, stemProgressControl.value) * 100))
                    : qsTr("NO STEMS")
                horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 8
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textFontPixelSize + 1
                font.bold: true
                color: "#ffd27a"
            }
            Text {
                width: parent.width
                text: stemModeOverlay.separating ? qsTr("knobs wait until ready") : qsTr("knobs = EQ")
                horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 6
                font.family: Theme.fontFamily
                font.pixelSize: 9
                color: "#c9a25a"
            }
        }
    }
}
