import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import ".." as Skin

// The options of the app that are not in the preferences dialog: the same switches as in the
// Android Dashboard (QuickSettings.qml).
Category {
    id: root

    label: "Quick settings"

    Flickable {
        id: flickable

        anchors.fill: parent
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        contentHeight: tiles.implicitHeight + 16

        ScrollBar.vertical: ScrollBar {
        }

        Skin.QuickSettings {
            id: tiles

            width: Math.min(flickable.width - 12, 760)
        }
    }
}
