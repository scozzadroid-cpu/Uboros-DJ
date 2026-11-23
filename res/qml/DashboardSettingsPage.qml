import QtQuick
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import "." as Skin
import "Theme"

// A page of the settings (Settings/<section>.qml: SoundHardware, Controller, Interface) inside the
// Android hub: the same pages as the Settings popup of the desktop interface, without the popup
// (no category list that does not fit, no way back). Built only when the page is opened.
Item {
    id: root

    // File name in Settings/ without .qml
    property string section: "SoundHardware"

    readonly property var pageItem: loader.item
    readonly property var tabs: pageItem && pageItem.tabs ? pageItem.tabs : []
    readonly property int selectedIndex: pageItem && pageItem.selectedIndex !== undefined ? pageItem.selectedIndex : 0

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        // Tabs of the page (e.g. engine / delays), as buttons that fit a phone
        Flow {
            Layout.fillWidth: true
            spacing: 6
            visible: root.tabs.length > 0

            Repeater {
                model: root.tabs

                Skin.Button {
                    required property int index
                    required property string modelData

                    activeColor: Theme.white
                    checked: root.selectedIndex === index
                    implicitHeight: 40
                    implicitWidth: Math.max(96, label.implicitWidth + 28)
                    text: modelData

                    onPressed: root.pageItem.selectedIndex = index

                    Text {
                        id: label
                        visible: false
                        text: parent.text
                        font.pixelSize: 14
                    }
                }
            }
        }
        // DDJ-FLX4: SMART CFX as a switch (the mapping has no settings of its own)
        Skin.DashboardToggle {
            readonly property bool italian: Qt.locale().name.startsWith("it")

            Layout.fillWidth: true
            on: Mixxx.Config.stemLock
            subtitle: italian ? "Un click su SMART CFX accende la modalità stem (le manopole EQ diventano i volumi degli stem) su entrambi i deck e resta accesa finché lo premi di nuovo: così le due mani girano insieme i due canali. Il doppio click rimette gli stem al 100% senza cambiare la modalità. Spento: SMART CFX funziona solo finché lo tieni premuto" : qsTr("One click on SMART CFX turns the stem mode on (the EQ knobs become the stem volumes) for both decks and it stays on until you press it again, so both hands can turn both channels. A double click puts the stems back to 100% without changing the mode. Off: SMART CFX works only while you hold it")
            title: italian ? "SMART CFX: modalità stem bloccata" : qsTr("SMART CFX: stem mode locked")
            visible: root.section === "Controller"

            onSwitched: value => Mixxx.Config.stemLock = value
        }
        Mixxx.SettingParameterManager {
            Layout.fillHeight: true
            Layout.fillWidth: true

            Loader {
                id: loader

                anchors.fill: parent
                source: "Settings/" + root.section + ".qml"
            }
        }
    }
}
