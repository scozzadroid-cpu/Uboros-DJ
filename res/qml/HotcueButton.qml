import "." as Skin
import QtQuick 2.12

Skin.Button {
    id: root

    required property int hotcueNumber
    required property string group

    text: hotcueNumber
    activeColor: hotcue.color
    highlight: hotcue.isSet

    Skin.Hotcue {
        id: hotcue

        group: root.group
        hotcueNumber: root.hotcueNumber
        activate: root.down
        onIsSetChanged: {
            if (!isSet)
                popupLoader.close();
        }
    }

    // Created when it is first opened (one per hot cue button)
    Loader {
        id: popupLoader

        function close() {
            if (item)
                item.close();
        }
        function openAt(x, y) {
            active = true;
            item.x = x;
            item.y = y;
            item.open();
        }

        active: false

        sourceComponent: Skin.HotcuePopup {
            hotcue: hotcue
            parent: root
        }
    }

    MouseArea {
        id: mousearea

        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: (mouse) => {
            if (hotcue.isSet)
                popupLoader.openAt(mouse.x, mouse.y);
        }
    }
}
