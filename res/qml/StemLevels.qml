import Mixxx 1.0 as Mixxx
import QtQuick

// The volume of each of the three stem knobs of the DDJ-FLX4, for the stem message of a deck, as
// a percentage of the normal volume: 0 = silent or muted (knob at the left end), 100 = normal
// volume (knob in the middle), up to the real amplification of the stem at the right end (200 =
// twice the volume, +6 dB). HIGH = vocals (stem 4), MID = melody (bass + other, stems 2 and 3, the
// same volume), LOW = drums (stem 1).
Item {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group
    readonly property int drumsPercent: root.volumePercent(root.level(v1, m1))
    readonly property int melodyPercent: root.volumePercent((root.level(v2, m2) + root.level(v3, m3)) / 2)
    readonly property int vocalsPercent: root.volumePercent(root.level(v4, m4))
    // The message, updated while a knob turns: 0 = silent, 100 = normal volume, more = amplified
    readonly property string text: qsTr("HIGH vocals %1 · MID melody %2 · LOW drums %3").arg(vocalsPercent).arg(melodyPercent).arg(drumsPercent)

    // The same message with the weight on the numbers: names in a quiet color, the volumes bold
    // and colored by how far they are from normal (for a one line text, StyledText)
    readonly property string styledText: qsTr("<font color=\"#8fb3c4\">vocals</font> <b><font color=\"%1\">%2</font></b> · <font color=\"#8fb3c4\">melody</font> <b><font color=\"%3\">%4</font></b> · <font color=\"#8fb3c4\">drums</font> <b><font color=\"%5\">%6</font></b>")
            .arg(colorFor(vocalsPercent)).arg(vocalsPercent)
            .arg(colorFor(melodyPercent)).arg(melodyPercent)
            .arg(colorFor(drumsPercent)).arg(drumsPercent)

    // The gain of the stem as it is applied by the engine (1 = normal) in percent
    function volumePercent(level) {
        return Math.max(0, Math.round(level * 100));
    }
    // Red = silent, blue = turned down, white = normal volume, amber = amplified
    function colorFor(percent) {
        if (percent <= 0) {
            return "#ff6b6b";
        }
        if (percent < 100) {
            return "#33c8ff";
        }
        return percent === 100 ? "#ffffff" : "#ffb000";
    }
    function level(volume, mute) {
        return mute.value > 0 ? 0 : volume.value;
    }
    function stemGroup(stem) {
        return root.group.substr(0, root.group.length - 1) + "_Stem" + stem + "]";
    }

    height: 0
    visible: false
    width: 0

    Mixxx.ControlProxy {
        id: v1

        group: root.stemGroup(1)
        key: "volume"
    }
    Mixxx.ControlProxy {
        id: v2

        group: root.stemGroup(2)
        key: "volume"
    }
    Mixxx.ControlProxy {
        id: v3

        group: root.stemGroup(3)
        key: "volume"
    }
    Mixxx.ControlProxy {
        id: v4

        group: root.stemGroup(4)
        key: "volume"
    }
    Mixxx.ControlProxy {
        id: m1

        group: root.stemGroup(1)
        key: "mute"
    }
    Mixxx.ControlProxy {
        id: m2

        group: root.stemGroup(2)
        key: "mute"
    }
    Mixxx.ControlProxy {
        id: m3

        group: root.stemGroup(3)
        key: "mute"
    }
    Mixxx.ControlProxy {
        id: m4

        group: root.stemGroup(4)
        key: "mute"
    }
}
