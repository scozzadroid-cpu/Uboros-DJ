import Mixxx 1.0 as Mixxx
import QtQuick 2.12

// Interface profile "Stage": what the BPM readout of the right panel needs of a
// deck, a tempo and two facts. The tempo is the one the deck panel shows: the
// BPM of the file times the tempo fader (the local "bpm" of an imported grid
// wanders by a few hundredths, and a readout of one decimal would flicker); with
// SYNC on, the tempo that sync matches. No visual of its own.
Item {
    id: root

    required property string group
    readonly property bool leader: leaderControl.value > 0
    readonly property bool playing: playControl.value > 0
    readonly property real bpm: fileBpmControl.value > 0 && !(syncControl.value > 0) ? fileBpmControl.value * rateRatioControl.value : bpmControl.value

    visible: false

    Mixxx.ControlProxy {
        id: bpmControl

        group: root.group
        key: "bpm"
    }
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
    Mixxx.ControlProxy {
        id: syncControl

        group: root.group
        key: "sync_enabled"
    }
    Mixxx.ControlProxy {
        id: leaderControl

        group: root.group
        key: "sync_leader"
    }
    Mixxx.ControlProxy {
        id: playControl

        group: root.group
        key: "play"
    }
}
