import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": the list of the effects an effect slot can load (the
// visible list of the effects manager, "no effect" first), to pick one at once
// instead of stepping through them. The effects page puts it in a popup.
Item {
    id: root

    // The effect that is loaded ("" = none): lit
    property string currentId: ""
    readonly property int rowHeight: 30

    signal picked(string effectId)

    // The loaded effect in view
    function showCurrent() {
        const model = Mixxx.EffectsManager.visibleEffectsModel;
        for (let i = 0; model && i < model.rowCount(); i++) {
            const entry = model.get(i);
            if (entry && (entry.effectId || "") === root.currentId) {
                list.positionViewAtIndex(i, ListView.Center);
                return;
            }
        }
        list.positionViewAtBeginning();
    }

    ListView {
        id: list

        anchors.fill: parent
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        model: Mixxx.EffectsManager.visibleEffectsModel

        delegate: Item {
            id: entry

            required property int index
            required property string display
            // Empty for the "no effect" row
            required property var effectId
            readonly property bool current: (entry.effectId || "") === root.currentId

            height: root.rowHeight
            width: list.width

            // The row is one pixel shorter than its slot: black between rows
            Rectangle {
                anchors.fill: parent
                anchors.bottomMargin: 1
                color: entry.current ? Theme.stageBlue : Theme.stageTab2
            }
            Skin.StageText {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                color: entry.current ? Theme.white : Theme.stageLabel
                elide: Text.ElideRight
                font.capitalization: Font.AllUppercase
                font.pixelSize: 15
                font.weight: Font.Light
                text: entry.effectId ? entry.display : "No effect"
            }
            TapHandler {
                onTapped: root.picked(entry.effectId || "")
            }
        }
    }
}
