import Mixxx 1.0 as Mixxx
import QtQuick

// How far each of the three stem knobs of the DDJ-FLX4 has turned its stem down, for the stem
// message of a deck: 0% = untouched (full volume), 100% = silent or muted. HIGH = vocals
// (stem 4), MID = melody (bass + other, stems 2 and 3, the same volume), LOW = drums (stem 1).
Item {
    id: root

    // The deck, e.g. "[Channel1]"
    required property string group
    readonly property int drumsPercent: root.cutPercent(root.level(v1, m1))
    readonly property int melodyPercent: root.cutPercent((root.level(v2, m2) + root.level(v3, m3)) / 2)
    readonly property int vocalsPercent: root.cutPercent(root.level(v4, m4))
    // The message, updated while a knob turns
    readonly property string text: qsTr("HIGH vocals %1% · MID melody %2% · LOW drums %3%").arg(vocalsPercent).arg(melodyPercent).arg(drumsPercent)

    function cutPercent(level) {
        return Math.max(0, Math.min(100, Math.round((1 - level) * 100)));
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
