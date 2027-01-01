import "." as Skin
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// A short message over the interface: what was just done, or what went wrong. A touch
// closes it; it takes no focus and goes away by itself. ApplicationWindow.window.showNotice()
Popup {
    id: root

    property color accent: Theme.white
    property string message: ""

    property string actionText: ""
    property var action: null

    // With a button under the text: callback() when it is pressed
    function ask(text, label, callback) {
        show(text, true);
        action = callback;
        actionText = label;
        hideTimer.interval = 20000;
        hideTimer.restart();
    }

    function show(text, warning) {
        actionText = "";
        action = null;
        message = text;
        accent = warning ? "#ff9f43" : Theme.white;
        hideTimer.interval = warning ? 9000 : 3000;
        open();
        hideTimer.restart();
    }

    closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
    focus: false
    modal: false
    padding: 12
    // No transition: instant, nothing animated while the music plays
    enter: null
    exit: null

    background: Rectangle {
        border.color: root.accent
        border.width: 1
        color: Theme.darkGray3
        radius: Theme.radiusLarge
    }
    contentItem: ColumnLayout {
        spacing: 10

        Text {
            Layout.fillWidth: true
            color: Theme.white
            font.family: Theme.fontFamily
            font.pixelSize: 15
            text: root.message
            wrapMode: Text.WordWrap
        }
        Skin.FormButton {
            Layout.alignment: Qt.AlignRight
            Layout.preferredHeight: 44
            Layout.preferredWidth: 150
            activeColor: Theme.accentColor
            text: root.actionText
            visible: text !== ""

            onClicked: {
                const callback = root.action;
                root.close();
                if (callback)
                    callback();
            }
        }
    }

    Timer {
        id: hideTimer

        onTriggered: root.close()
    }
}
