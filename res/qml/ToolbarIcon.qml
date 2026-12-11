import QtQuick 2.12
import "Theme"

// Small symbol for a toolbar button instead of its name, drawn with plain
// rectangles (no image, no shader effect): "library" (a list), "mixer"
// (three faders) or "waves" (a waveform).
Item {
    id: root

    property string kind: "library"
    property color color: "white"
    // Stage: square corners, like the rest of that profile (the others: 1 dp)
    readonly property real corner: Theme.isStage ? 0 : 1

    implicitHeight: 16
    implicitWidth: 22

    // Library: three rows, a dot and a line each
    Repeater {
        model: root.kind === "library" ? 3 : 0

        Item {
            required property int index

            height: 3
            width: root.width
            y: 1 + index * 5.5

            Rectangle {
                color: root.color
                height: 3
                radius: root.corner
                width: 3
            }
            Rectangle {
                color: root.color
                height: 2.5
                radius: root.corner
                width: parent.width - 6
                x: 6
                y: 0.25
            }
        }
    }

    // Mixer: three fader tracks with their caps at different heights
    Repeater {
        model: root.kind === "mixer" ? [0.2, 0.6, 0.35] : []

        Item {
            required property int index
            required property var modelData

            height: root.height
            width: 7
            x: 1 + index * 7.5

            Rectangle {
                color: root.color
                height: parent.height
                opacity: 0.6
                radius: root.corner
                width: 1.5
                x: (parent.width - width) / 2
            }
            Rectangle {
                color: root.color
                height: 4
                radius: root.corner
                width: parent.width
                y: modelData * (parent.height - height)
            }
        }
    }

    // Waves: bars of a waveform around the middle line
    Repeater {
        model: root.kind === "waves" ? [0.3, 0.6, 0.45, 0.9, 0.65, 1.0, 0.5, 0.75, 0.35] : []

        Rectangle {
            required property int index
            required property var modelData

            color: root.color
            height: Math.max(2, modelData * root.height)
            radius: root.corner
            width: 1.6
            x: index * 2.5
            y: (root.height - height) / 2
        }
    }
}
