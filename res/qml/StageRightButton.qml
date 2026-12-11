import "." as Skin
import QtQuick 2.12
import QtQuick.Controls.Basic
import "Theme"

// Interface profile "Stage": the flat, square button of the right panel (zoom,
// key and beat grid pages). A dark gray surface with a small label; lit (a mode
// that is on) it takes the blue of the selection. The drawn surface is inset by 1
// on every side, so two buttons side by side are 2 apart with the black of the
// page between them; the touch area is the whole item.
AbstractButton {
    id: root

    // Lit: the mode this button stands for is on
    property bool highlight: false
    // Surface and label while it is off, label while it is lit
    property color fillColor: Theme.stageTab2
    property color textColor: Theme.stageLabel
    property color litTextColor: Theme.white
    property int pixelSize: 12
    property int weight: Theme.weightLabel
    readonly property bool lit: root.highlight || root.checked
    // The color of the label, or of an icon drawn over the button
    readonly property color foregroundColor: root.lit ? root.litTextColor : root.textColor

    implicitHeight: 28
    implicitWidth: 40
    leftInset: 1
    rightInset: 1
    topInset: 1
    bottomInset: 1
    opacity: enabled ? 1 : Theme.disabledOpacity

    background: Rectangle {
        // Pressed is clearly lighter than at rest
        color: root.lit ? (root.pressed ? Qt.lighter(Theme.stageBlue, 1.25) : Theme.stageBlue) : (root.pressed ? Qt.lighter(root.fillColor, 1.7) : root.fillColor)
    }
    contentItem: Skin.StageText {
        color: root.foregroundColor
        font.pixelSize: root.pixelSize
        font.weight: root.weight
        fontSizeMode: Text.HorizontalFit
        horizontalAlignment: Text.AlignHCenter
        minimumPixelSize: 6
        text: root.text
        verticalAlignment: Text.AlignVCenter
    }
}
