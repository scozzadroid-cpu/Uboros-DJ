import "." as Skin
import QtQuick 2.12
import QtQuick.Controls.Basic
import "Theme"

// Interface profile "Stage", Browse page: the two deck panels of the Play page
// (StageDeckPanel), one per half of the width, under the library, where the
// screen of a stand-alone DJ player has them. main.qml loads this while that page
// is shown and gives the library the rest of the height; the height asked for here
// is the one of the panels, as in StageLayout.qml.
Item {
    id: root

    implicitHeight: Math.max(leftPanel.implicitHeight, rightPanel.implicitHeight)

    // The details of the track of a deck (a tap on the title of its panel): the same screen
    // as on the Play page, in a panel at the top of the window, closed by a tap on it
    Popup {
        id: infoPopup

        property string group: "[Channel1]"

        closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
        height: Math.min(236, Overlay.overlay ? Overlay.overlay.height - 52 : 236)
        modal: false
        padding: 0
        parent: Overlay.overlay
        width: Math.min(568, Overlay.overlay ? Overlay.overlay.width - 24 : 568)
        x: Overlay.overlay ? Math.round((Overlay.overlay.width - width) / 2) : 0
        y: 46

        background: Rectangle {
            border.color: Theme.stageTab
            border.width: 1
            color: Theme.stageBlack
        }
        contentItem: Skin.StageInfoPanel {
            group: infoPopup.group

            onClosed: infoPopup.close()
        }
    }

    Row {
        anchors.fill: parent

        Skin.StageDeckPanel {
            id: leftPanel

            group: "[Channel1]"
            height: parent.height
            width: Math.floor(parent.width / 2)

            onTitleTapped: {
                infoPopup.group = group;
                infoPopup.open();
            }
        }
        Skin.StageDeckPanel {
            id: rightPanel

            group: "[Channel2]"
            height: parent.height
            width: Math.ceil(parent.width / 2)

            onTitleTapped: {
                infoPopup.group = group;
                infoPopup.open();
            }
        }
    }
}
