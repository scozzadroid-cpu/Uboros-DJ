import Mixxx 1.0 as Mixxx
import QtQuick

// On-screen warning (no controller LED needed): the stems of a deck are in use and its EQ is not
// flat, e.g. a bass left cut before the stem mode took the knobs over. `text` names the bands that
// are off ("EQ LOW", "EQ HI MID", "EQ ALL"), empty when there is nothing to say. Stems in use = on a track
// with stems, the stem mode is on (SMART CFX) or a stem is not at its normal volume (turned down,
// up or muted). After a track load the warning blinks for 5 s (`lit` false = the dim half of a
// blink), then it stays steady. No size of its own: the deck shows it where it fits.
Item {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group
    // A knob within this distance of its centre counts as flat (parameter: 0..1, 0.5 = centre)
    readonly property real tolerance: 0.02
    readonly property var deckPlayer: Mixxx.PlayerManager.getPlayer(group)
    readonly property bool loaded: trackLoaded.value > 0
    readonly property bool stemsInUse: stemCount.value > 0 && (stemMode.value > 0 || stemsTouched())
    readonly property string bands: {
        const off = [];
        if (root.isOff(high, highKill))
            off.push("HI");
        if (root.isOff(mid, midKill))
            off.push("MID");
        if (root.isOff(low, lowKill))
            off.push("LOW");
        // Short enough for the narrow column of the stem overlay
        return off.length === 3 ? "ALL" : off.join(" ");
    }
    readonly property string text: loaded && stemsInUse && bands !== "" ? "EQ " + bands : ""
    readonly property bool lit: !blink.running || blink.on

    // The stem volumes that StemLevels reads, as percentages of the normal one
    function stemsTouched() {
        return levels.drumsPercent !== 100 || levels.melodyPercent !== 100 || levels.vocalsPercent !== 100;
    }
    function isOff(knob, kill) {
        return kill.value > 0 || Math.abs(knob.parameter - 0.5) > root.tolerance;
    }

    height: 0
    width: 0

    // A new track: blink if the warning holds for it
    Connections {
        target: root.deckPlayer
        ignoreUnknownSignals: true

        function onTrackLoaded() {
            blink.start5s();
        }
    }

    Timer {
        id: blink

        property bool on: true
        property int ticks: 0

        function start5s() {
            ticks = 0;
            on = true;
            restart();
        }

        // 20 x 250 ms; runs only after a load
        interval: 250
        repeat: true

        onRunningChanged: {
            if (!running)
                on = true;
        }
        onTriggered: {
            ticks++;
            on = !on;
            if (ticks >= 20)
                stop();
        }
    }

    StemLevels {
        id: levels

        group: root.group
    }

    Mixxx.ControlProxy {
        id: trackLoaded

        group: root.group
        key: "track_loaded"
    }
    Mixxx.ControlProxy {
        id: stemCount

        group: root.group
        key: "stem_count"
    }
    Mixxx.ControlProxy {
        id: stemMode

        group: "[Skin]"
        key: "stem_mode"
    }
    Mixxx.ControlProxy {
        id: high

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "parameter3"
    }
    Mixxx.ControlProxy {
        id: mid

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "parameter2"
    }
    Mixxx.ControlProxy {
        id: low

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "parameter1"
    }
    Mixxx.ControlProxy {
        id: highKill

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "button_parameter3"
    }
    Mixxx.ControlProxy {
        id: midKill

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "button_parameter2"
    }
    Mixxx.ControlProxy {
        id: lowKill

        group: "[EqualizerRack1_" + root.group + "_Effect1]"
        key: "button_parameter1"
    }
}
