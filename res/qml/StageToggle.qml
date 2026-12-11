import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": a flat square toggle of the deck column (Q, LOCK).
// It reads and writes the same control as the round buttons of the other
// profiles (a press switches it, like ControlButton.toggleable): dark gray
// while off, the blue of what is selected while on.
Rectangle {
    id: root

    required property string group
    required property string key
    property alias text: label.text
    readonly property bool active: control.value > 0

    function toggle() {
        control.value = control.value > 0 ? 0 : 1;
    }

    color: press.pressed ? (active ? Qt.lighter(Theme.stageBlue, 1.25) : Theme.stageTab) : (active ? Theme.stageBlue : Theme.stageTab2)

    Mixxx.ControlProxy {
        id: control

        group: root.group
        key: root.key
    }
    Skin.StageText {
        id: label

        anchors.centerIn: parent
        color: root.active ? Theme.white : Theme.stageLabel
        font.letterSpacing: 0.4
        font.pixelSize: 11
        font.weight: Theme.weightLabel
    }
    MouseArea {
        id: press

        anchors.fill: parent

        onPressed: root.toggle()
    }
}
