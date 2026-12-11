import "." as Skin
import QtQuick 2.12

// Interface profile "Stage", Browse page: the two deck panels of the Play page
// (StageDeckPanel), one per half of the width, under the library, where the
// screen of a stand-alone DJ player has them. main.qml loads this while that page
// is shown and gives the library the rest of the height; the height asked for here
// is the one of the panels, as in StageLayout.qml.
Item {
    id: root

    implicitHeight: Math.max(leftPanel.implicitHeight, rightPanel.implicitHeight)

    Row {
        anchors.fill: parent

        Skin.StageDeckPanel {
            id: leftPanel

            group: "[Channel1]"
            height: parent.height
            titleTappable: false
            width: Math.floor(parent.width / 2)
        }
        Skin.StageDeckPanel {
            id: rightPanel

            group: "[Channel2]"
            height: parent.height
            titleTappable: false
            width: Math.ceil(parent.width / 2)
        }
    }
}
