import Mixxx 1.0 as Mixxx
import QtQuick 2.12

// The beat countdown of a deck, the same for every interface profile: bars and
// beats from the play point to the next saved cue ahead (the main cue, the hot
// cues and the saved loops), counted with the BPM of the file (the play point is
// a time of the file, not of the tempo fader). Nothing is drawn here: `text` is
// shown by StageDeckColumn.qml (Stage) and CueCountdownBadge.qml (the others).
Item {
    id: root

    required property string group
    // The track on the deck: its cues are the ones counted
    property var track: null

    readonly property real duration: durationControl.value
    // Seconds of the file to the next cue, -1 = none ahead
    readonly property real secondsToCue: {
        const rate = sampleRateControl.value;
        if (!(duration > 0) || !(rate > 0))
            return -1;
        const now = duration * playPositionControl.value;
        let best = -1;
        const positions = [cuePointControl.value];
        for (const cue of marks.cues)
            positions.push(cue.pos);
        for (const pos of positions) {
            // Engine samples (two per frame); -1 = not set
            const ahead = pos / 2 / rate - now;
            if (pos > 0 && ahead > 0.01 && (best < 0 || ahead < best))
                best = ahead;
        }
        return best;
    }
    // "03.2", empty when there is no cue ahead
    readonly property string text: {
        if (secondsToCue < 0 || !(fileBpmControl.value > 0))
            return "";
        const beats = secondsToCue * fileBpmControl.value / 60;
        const bars = Math.floor(beats / 4);
        return (bars < 10 ? "0" : "") + bars + "." + (Math.floor(beats % 4) + 1);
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
        // Android: it changes on every audio callback and feeds only the
        // countdown, which changes once a beat; hidden: at most once a second
        updateInterval: !root.visible ? 1000 : (Qt.platform.os === "android" ? 100 : 0)
    }
    Mixxx.ControlProxy {
        id: sampleRateControl

        group: root.group
        key: "track_samplerate"
    }
    Mixxx.ControlProxy {
        id: fileBpmControl

        group: root.group
        key: "file_bpm"
    }
    Mixxx.ControlProxy {
        id: cuePointControl

        group: root.group
        key: "cue_point"
    }
    // The hot cues and saved loops of the track, in engine samples (the same
    // list the overview of the deck draws; made once per track)
    Mixxx.TrackMarks {
        id: marks

        track: root.track
    }
}
