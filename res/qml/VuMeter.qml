import Mixxx 1.0 as Mixxx
import Qt5Compat.GraphicalEffects
import QtQuick 2.12
import "Theme"

Rectangle {
    id: root

    required property string group
    required property string key

    // Android: no OpacityMask (two offscreen buffers re-rendered at the VU
    // rate, 30 Hz, for every meter); the gradient is clipped by a plain Item
    readonly property bool cheapEffects: Qt.platform.os === "android"
    readonly property Gradient meterColors: Gradient {
        GradientStop {
            position: 0.1
            color: Theme.red
        }

        GradientStop {
            position: 0.15
            color: Theme.yellow
        }

        GradientStop {
            position: 0.25
            color: Theme.yellow
        }

        GradientStop {
            position: 0.3
            color: Theme.green
        }

        GradientStop {
            position: 1
            color: Theme.green
        }
    }

    radius: width / 2
    color: "black"

    Mixxx.ControlProxy {
        id: control

        group: root.group
        key: root.key
        // Hidden meter (mixer closed, screen asleep): at most once a second
        // instead of at the VU rate; caught up as soon as it is shown
        updateInterval: root.visible ? 0 : 1000
    }

    // Clip light: the peak reached full scale a moment ago (peak_indicator of the
    // engine, the same group as the meter); a red cap at the top of the meter
    Mixxx.ControlProxy {
        id: peakControl

        group: root.group
        key: root.key.replace("vu_meter", "peak_indicator")
        updateInterval: root.visible ? 0 : 1000
    }

    // Desktop: the mask and the gradient exist only where they are used
    Loader {
        anchors.fill: parent
        active: !root.cheapEffects

        sourceComponent: Item {
            Item {
                id: meterMask

                anchors.fill: parent
                visible: false

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 1
                    antialiasing: false // for performance reasons
                    height: control.parameter * (parent.height - 2 * anchors.margins)
                    radius: width / 2
                }
            }

            Rectangle {
                id: meterGradient

                antialiasing: false // for performance reasons
                anchors.fill: parent
                visible: false

                gradient: root.meterColors
            }

            OpacityMask {
                anchors.fill: parent
                source: meterGradient
                maskSource: meterMask
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: Math.max(3, root.width)
        radius: root.width / 2
        color: Theme.red
        visible: peakControl.value > 0
        z: 2
    }

    Loader {
        anchors.fill: parent
        anchors.margins: 1
        active: root.cheapEffects

        sourceComponent: Item {
            id: cheapMeter

            anchors.fill: parent

            Item {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Math.round(control.parameter * cheapMeter.height)
                clip: true

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: cheapMeter.height
                    radius: width / 2
                    antialiasing: false
                    gradient: root.meterColors
                }
            }
        }
    }
}
