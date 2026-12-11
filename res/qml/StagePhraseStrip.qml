import QtQuick 2.12

// Interface profile "Stage": the thin strip under the progress bar of a deck
// panel. The phrases of the track (intro, verses, bridge, chorus, outro: flat
// colored segments with a one pixel gap, from Mixxx.TrackMarks) when the track
// has them; otherwise the scale of the track, a tick every 30 s (every 60 s in
// a track longer than 20 minutes). Static: made when the track or its phrases
// change, nothing moves with the play position.
Item {
    id: root

    // [{kind, number, mood, start, end}] in seconds, end 0 = to the end of the track
    property var phrases: []
    // Length of the track in seconds
    property real duration: 0
    readonly property bool hasPhrases: duration > 0 && phrases.length > 0
    // Seconds between two ticks; wider for a long mix, so that there are never
    // more than about a hundred
    readonly property real tickStep: {
        const step = duration > 1200 ? 60 : 30;
        return duration / step > 100 ? 60 * Math.ceil(duration / 100 / 60) : step;
    }

    // One color for each kind of phrase: the same ones as the other profiles
    function kindColor(phrase) {
        switch (phrase.kind) {
        case "intro":
            return "#4a8fe0";
        case "verse":
            return phrase.number % 2 === 0 ? "#2fa88a" : "#3cc08f";
        case "bridge":
            return "#e0a232";
        case "chorus":
            return "#e0507c";
        case "outro":
            return "#8a64d6";
        case "up":
            return "#f07c32";
        case "down":
            return "#30b4cc";
        }
        return "#808080";
    }

    // The phrase ends where the next one starts; an unknown end is the end of the track
    function endOf(phrase) {
        return phrase.end > phrase.start ? Math.min(phrase.end, root.duration) : root.duration;
    }

    Repeater {
        model: root.hasPhrases ? root.phrases : []

        Rectangle {
            id: segment

            required property var modelData
            readonly property real fromX: Math.round(root.width * Math.min(modelData.start / root.duration, 1))
            readonly property real toX: Math.round(root.width * Math.min(root.endOf(modelData) / root.duration, 1))

            color: root.kindColor(modelData)
            height: root.height
            // The black gap before the next phrase
            width: Math.max(toX - fromX - (toX - fromX > 3 ? 1 : 0), 1)
            x: fromX
        }
    }
    Repeater {
        model: root.duration > 0 && !root.hasPhrases ? Math.floor((root.duration - 1) / root.tickStep) : 0

        Rectangle {
            required property int index

            color: "#6c6c6c"
            height: Math.max(root.height - 2, 1)
            width: 1
            x: Math.round(root.width * (index + 1) * root.tickStep / root.duration)
            y: 1
        }
    }
}
