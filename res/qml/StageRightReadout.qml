import "." as Skin
import QtQuick 2.12
import "Theme"

// Interface profile "Stage": a number with its unit small beside it, on the
// same baseline (the BPM and the beat time of the effects page).
Item {
    id: root

    property string value: ""
    property string unit: ""
    property int valueSize: 20
    property int unitSize: 9
    property color valueColor: Theme.white
    property color unitColor: Theme.stageLabel
    property int weight: Font.Light

    implicitHeight: valueText.implicitHeight
    implicitWidth: valueText.implicitWidth + (unitText.visible ? 3 + unitText.implicitWidth : 0)

    Skin.StageText {
        id: valueText

        color: root.valueColor
        font.features: Theme.numericFeatures
        font.pixelSize: root.valueSize
        font.weight: root.weight
        text: root.value
    }
    Skin.StageText {
        id: unitText

        color: root.unitColor
        font.pixelSize: root.unitSize
        font.weight: Theme.weightLabel
        text: root.unit
        visible: root.unit !== ""
        x: valueText.implicitWidth + 3
        y: valueText.baselineOffset - unitText.baselineOffset
    }
}
