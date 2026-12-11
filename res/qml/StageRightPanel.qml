import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick 2.12
import "Theme"

// Interface profile "Stage" (StageLayout.qml): the panel at the right of the
// waveforms, laid out like the column of the screen of a stand-alone DJ player:
// a band with the name of the page, the page itself (effects, key or beat grid),
// the ZOOM of the waveforms of both decks and, at the bottom, the tabs that
// choose the page.
Rectangle {
    id: root

    // Index in pages: 0 = effects, 1 = key, 2 = grid
    property int page: 0
    // title: the tab; heading: the band at the top
    readonly property var pages: [
        {
            "title": "FX",
            "heading": "BEAT FX",
            "source": "StageFxPage.qml"
        },
        {
            "title": "KEY",
            "heading": "KEY",
            "source": "StageKeyPage.qml"
        },
        {
            "title": "GRID",
            "heading": "GRID",
            "source": "StageGridPage.qml"
        }
    ]
    readonly property int sideMargin: 6

    // Zoom in (+1) shows fewer beats: the zoom control counts the other way
    function zoomBy(step) {
        for (const control of [zoom1, zoom2])
            control.value = Math.max(1, Math.min(10, Math.round(control.value) - step));
    }

    color: Theme.stageBlack

    Mixxx.ControlProxy {
        id: zoom1

        group: "[Channel1]"
        key: "waveform_zoom"
    }
    Mixxx.ControlProxy {
        id: zoom2

        group: "[Channel2]"
        key: "waveform_zoom"
    }
    // The name of the page
    Rectangle {
        id: heading

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        color: Theme.stageTab
        height: 18

        Skin.StageText {
            anchors.centerIn: parent
            color: Theme.stageLabel
            font.letterSpacing: Theme.capsLetterSpacing
            font.pixelSize: 11
            text: root.pages[root.page].heading
        }
    }
    Loader {
        anchors.bottom: zoomBar.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: heading.bottom
        // A page that does not load leaves the panel empty, nothing else
        source: root.pages[root.page].source
    }
    // The zoom of the waveforms: less, a ZOOM mark (the mode of the screen it
    // stands for) and more
    Item {
        id: zoomBar

        readonly property int buttonWidth: 40

        anchors.bottom: tabs.top
        anchors.left: parent.left
        anchors.leftMargin: root.sideMargin
        anchors.right: parent.right
        anchors.rightMargin: root.sideMargin
        height: 28

        Skin.StageRightButton {
            height: parent.height
            pixelSize: 20
            text: "−"
            textColor: Theme.white
            weight: Font.Normal
            width: zoomBar.buttonWidth

            onClicked: root.zoomBy(-1)
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            border.color: Theme.stageBlue
            border.width: 1
            color: Theme.stageBlack
            height: parent.height - 6
            width: parent.width - 2 * zoomBar.buttonWidth - 8

            Skin.StageText {
                anchors.centerIn: parent
                color: Theme.stageBlue
                font.letterSpacing: Theme.capsLetterSpacing
                font.pixelSize: 12
                font.weight: Theme.weightStrong
                text: "ZOOM"
            }
        }
        Skin.StageRightButton {
            anchors.right: parent.right
            height: parent.height
            pixelSize: 20
            text: "+"
            textColor: Theme.white
            weight: Font.Normal
            width: zoomBar.buttonWidth

            onClicked: root.zoomBy(1)
        }
    }
    // The tabs: the selected one light gray with dark text, the others black
    // with gray text, a thin frame around and between
    Rectangle {
        id: tabs

        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        anchors.left: parent.left
        anchors.leftMargin: root.sideMargin
        anchors.right: parent.right
        anchors.rightMargin: root.sideMargin
        color: Theme.stageTab2
        height: 34

        Row {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 1

            Repeater {
                model: root.pages

                Rectangle {
                    id: tab

                    required property int index
                    required property var modelData
                    readonly property bool current: root.page === tab.index

                    color: tab.current ? Theme.stageTabOn : Theme.stageBlack
                    height: parent.height
                    width: Math.floor((parent.width - (root.pages.length - 1) * parent.spacing) / root.pages.length)

                    Skin.StageText {
                        anchors.centerIn: parent
                        color: tab.current ? "#101010" : Theme.stageLabel
                        font.letterSpacing: 0.4
                        font.pixelSize: 14
                        text: tab.modelData.title
                    }
                    TapHandler {
                        onTapped: root.page = tab.index
                    }
                }
            }
        }
    }
}
