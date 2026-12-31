import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Portrait start screen, shown when no DJ controller is connected (phones).
// It has no continuous animation, so the window does not redraw while idle.
Rectangle {
    id: root

    // Devices seen by the controller manager (known and unknown mappings)
    readonly property var knownDevices: Mixxx.ControllerManager.knownDevices
    readonly property var unknownDevices: Mixxx.ControllerManager.unknownDevices
    readonly property int deviceCount: knownDevices.length + unknownDevices.length
    // Opened from the DJ view (toolbar button): it stays open with a
    // controller connected
    property bool openedByUser: false
    // English by default, Italian on an Italian system (as the dashboard sections)
    readonly property bool italian: Qt.locale().name.startsWith("it")
    // Landscape (the phone docked beside the controller) or any wide screen: the list of
    // the sections stays on the left and the page opens on the right (no home page + back
    // arrow). In portrait: the home page with the tiles, as before.
    readonly property bool wide: width >= 640 && width > height
    readonly property real pageMaxWidth: wide ? 1000 : 760
    // Wide layout: the page that is open ("home" or the key of a section)
    property string section: "home"

    onWideChanged: section = "home"

    signal showTutorial
    signal continueWithoutController

    gradient: Gradient {
        GradientStop {
            position: 0.0
            color: "#1a1233"
        }
        GradientStop {
            position: 0.35
            color: Theme.backgroundColor
        }
        GradientStop {
            position: 1.0
            color: "#0b0c0f"
        }
    }

    // The Android hub: a home with one tile per category; each tile opens a page that
    // is built only when it is open (the dashboard used to build ~60 items at once).
    // Android back key / back gesture: one page back, then the DJ view.
    focus: visible
    Keys.onBackPressed: event => {
        event.accepted = true;
        root.goBack();
    }
    Keys.onEscapePressed: event => {
        event.accepted = true;
        root.goBack();
    }
    // Hidden because the screen went dark to rest: the page stays where it was
    property bool keepPage: false

    onVisibleChanged: {
        if (visible) {
            if (!keepPage)
                root.resetToHome();
            keepPage = false;
            forceActiveFocus();
        } else {
            keepPage = Mixxx.Config.screenAsleep;
        }
    }

    // The stack of the portrait layout (null while the wide layout is shown)
    readonly property var stack: narrowLoader.item ? narrowLoader.item.stack : null
    // The page area of the wide layout
    readonly property var pane: wideLoader.item ? wideLoader.item.pane : null

    function resetToHome() {
        if (root.wide) {
            root.openByKey("home", "");
        } else if (root.stack) {
            root.stack.pop(null);
        }
    }
    function goBack() {
        if (root.wide) {
            if (root.section !== "home")
                root.openByKey("home", "");
            else
                root.continueWithoutController();
        } else if (root.stack && root.stack.depth > 1) {
            root.stack.pop();
        } else {
            root.continueWithoutController();
        }
    }
    // Wide layout: replaces the page on the right (no growing stack)
    function wideShow(key, component, properties) {
        root.section = key;
        if (root.pane)
            root.pane.replace(null, component, properties);
    }
    // The key of a section as the side list names it: "home", "decks", "SoundHardware" |
    // "Controller" | "Interface" (Settings/*.qml) or a page of DashboardMaintenance
    function openByKey(key, title) {
        if (key === "home")
            root.wideShow(key, wideHome, {});
        else if (key === "decks")
            root.wideShow(key, deckPage, {
                "pageTitle": title
            });
        else if (key === "SoundHardware" || key === "Controller" || key === "Interface")
            root.wideShow(key, settingsPage, {
                "pageTitle": title,
                "section": key
            });
        else
            root.wideShow(key, maintenancePage, {
                "pageTitle": title,
                "page": key
            });
    }
    function openMaintenance(title, page) {
        if (root.wide)
            root.openByKey(page, title);
        else
            root.stack.push(maintenancePage, {
                "pageTitle": title,
                "page": page
            });
    }
    function openDeckPage(title) {
        if (root.wide)
            root.openByKey("decks", title);
        else
            root.stack.push(deckPage, {
                "pageTitle": title
            });
    }
    // Opened from "Updates & help": that section stays lit in the side list
    function openAboutPage(title) {
        if (root.wide)
            root.wideShow("updates", aboutPage, {
                "pageTitle": title
            });
        else
            root.stack.push(aboutPage, {
                "pageTitle": title
            });
    }
    function openSettingsSection(title, section) {
        if (root.wide)
            root.openByKey(section, title);
        else
            root.stack.push(settingsPage, {
                "pageTitle": title,
                "section": section
            });
    }
    function tr(en, it) {
        return root.italian ? it : en;
    }

    // Silent notice: the phone is hot or its battery is low. Nothing is held
    // back because of it, the user decides (the Stems page has the option of
    // the pass at the best quality, the heaviest work that can wait).
    component PowerNotice: Skin.DashboardAction {
        readonly property bool italian: Qt.locale().name.startsWith("it")
        readonly property int warning: Math.round(powerWarning.value)

        subtitle: {
            if (warning === 1)
                return italian ? "Gli stem e l'audio possono rallentare. Nulla viene fermato: se vuoi alleggerire, tocca per le opzioni degli stem" : qsTr("Stems and audio may slow down. Nothing is stopped: tap for the stem options if you want to lighten the load");
            return italian ? "Sotto il 30 % e non in carica (o risparmio energetico attivo). Nulla viene fermato: tocca per le opzioni degli stem" : qsTr("Under 30 % and not charging (or battery saver on). Nothing is stopped: tap for the stem options");
        }
        title: warning === 1 ? (italian ? "Il telefono è caldo" : qsTr("The phone is hot")) : (italian ? "Batteria bassa" : qsTr("Battery low"))
        visible: warning > 0

        Mixxx.ControlProxy {
            id: powerWarning

            group: "[Stems]"
            key: "power_warning"
        }
    }

    // Silent notice: stems or analyses kept for tracks that are gone or
    // changed (StemStore looks for them while no deck plays). Shown only when
    // there are some; the Stems page proposes to delete them.
    component OrphanNotice: Skin.DashboardAction {
        readonly property bool italian: Qt.locale().name.startsWith("it")
        readonly property int stems: Math.round(orphanStems.value)
        readonly property int analyses: Math.round(orphanAnalyses.value)
        readonly property real bytes: orphanBytes.value

        subtitle: {
            const size = bytes >= 1024 * 1024 * 1024 ? (bytes / (1024 * 1024 * 1024)).toFixed(1) + " GB" : Math.max(0.1, bytes / (1024 * 1024)).toFixed(1) + " MB";
            if (italian)
                return stems + " stem e " + analyses + " analisi di brani che non ci sono più o sono cambiati, " + size + ". Tocca per pulire";
            return qsTr("%1 stem files and %2 analyses of tracks that are gone or changed, %3. Tap to clean up").arg(stems).arg(analyses).arg(size);
        }
        title: italian ? "File rimasti senza brano" : qsTr("Files left without their track")
        visible: stems + analyses > 0

        // At most every 5 minutes (the store ignores the others)
        Component.onCompleted: orphanScan.value = 1

        Mixxx.ControlProxy {
            id: orphanStems

            group: "[Stems]"
            key: "orphan_stems"
        }
        Mixxx.ControlProxy {
            id: orphanAnalyses

            group: "[Stems]"
            key: "orphan_analyses"
        }
        Mixxx.ControlProxy {
            id: orphanBytes

            group: "[Stems]"
            key: "orphan_bytes"
        }
        Mixxx.ControlProxy {
            id: orphanScan

            group: "[Stems]"
            key: "orphan_scan"
        }
    }

    Loader {
        id: narrowLoader

        active: !root.wide
        anchors.fill: parent
        sourceComponent: narrowLayout
    }
    Loader {
        id: wideLoader

        active: root.wide
        anchors.fill: parent
        sourceComponent: wideLayout
    }

    // Portrait: the home page with the tiles; each tile opens a page with a back arrow
    Component {
        id: narrowLayout

        Item {
            property alias stack: stack

            StackView {
                id: stack

                anchors.bottom: backBar.visible ? backBar.top : parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                initialItem: homePage
                // No transitions: instant, nothing animated
                popEnter: null
                popExit: null
                pushEnter: null
                pushExit: null
                replaceEnter: null
                replaceExit: null
            }


            // Fixed bar at the bottom: the way back to the DJ view never scrolls away
            // (and stays within the thumb's reach). Not in the scrolling list.
            Rectangle {
                id: backBar

                // Only on the home page: the pages have their own back arrow
                visible: stack.depth === 1
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                color: "#0b0c0f"
                implicitHeight: backButton.implicitHeight + 16
                z: 5

                // Top edge line
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    color: Theme.deckLineColor
                    height: 1
                }
                AbstractButton {
                    id: backButton

                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: parent.verticalCenter
                    // Large touch target (at least 56 px high), same column width as the list
                    implicitHeight: Math.max(56, backLabels.implicitHeight + 20)
                    width: Math.min(parent.width - 32, 760)

                    background: Rectangle {
                        border.color: Qt.lighter(Theme.accentColor, 1.3)
                        border.width: 1
                        color: backButton.pressed ? Qt.darker(Theme.accentColor, 1.4) : Theme.accentColor
                        radius: 14
                    }
                    contentItem: RowLayout {
                        spacing: 12

                        Text {
                            Layout.leftMargin: 14
                            color: Theme.white
                            font.bold: true
                            font.pixelSize: 30
                            text: "‹"
                        }
                        ColumnLayout {
                            id: backLabels

                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                color: Theme.white
                                font.weight: Theme.weightLabel
                                font.pixelSize: 16
                                text: root.deviceCount > 0 ? (root.italian ? "Torna alla vista DJ" : qsTr("Back to the DJ view")) : (root.italian ? "Apri la vista DJ senza controller" : qsTr("Open the DJ view without a controller"))
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                Layout.fillWidth: true
                                color: Qt.alpha(Theme.white, 0.75)
                                font.pixelSize: 12
                                text: root.italian ? "Deck, libreria e mixer a schermo, in orizzontale" : qsTr("Decks, library and on-screen mixer, in landscape")
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    onClicked: root.continueWithoutController()
                }
            }
        }
    }

    // Landscape / wide: a list of the sections on the left (always there, one tap to change
    // page) and the page on the right with its own scrolling. No home page to go back to.
    Component {
        id: wideLayout

        Item {
            id: wideRoot

            property alias pane: pane

            // One section of the list on the left
            component NavItem: AbstractButton {
                id: nav

                property color dot: "transparent"
                required property string key
                property string title

                checked: root.section === key
                implicitHeight: 40
                leftPadding: Theme.spacingXL
                rightPadding: Theme.spacingL

                background: Rectangle {
                    border.color: nav.checked ? Qt.alpha(Theme.accentColor, 0.8) : "transparent"
                    border.width: 1
                    color: nav.pressed ? Qt.darker(Theme.accentColor, 1.8) : (nav.checked ? Qt.alpha(Theme.accentColor, 0.2) : "transparent")
                    radius: Theme.radiusLarge

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        anchors.left: parent.left
                        anchors.leftMargin: 1
                        anchors.top: parent.top
                        anchors.topMargin: 10
                        color: nav.checked ? Theme.accentColor : "transparent"
                        radius: 2
                        width: 4
                    }
                }
                contentItem: RowLayout {
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        color: nav.checked ? Theme.white : Theme.lightGray2
                        elide: Text.ElideRight
                        font.bold: nav.checked
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontSizeBody + 1
                        text: nav.title
                        verticalAlignment: Text.AlignVCenter
                    }
                    Rectangle {
                        color: nav.dot
                        implicitHeight: 10
                        implicitWidth: 10
                        radius: 5
                        visible: nav.dot.a > 0
                    }
                }

                onClicked: root.openByKey(key, title)
            }

            Rectangle {
                id: side

                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.top: parent.top
                color: "#0b0c0f"
                width: Math.min(300, Math.round(wideRoot.width * 0.34))

                // Edge line against the page
                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    anchors.top: parent.top
                    color: Theme.deckLineColor
                    width: 1
                }
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    anchors.rightMargin: 11
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Image {
                            Layout.preferredHeight: 36
                            Layout.preferredWidth: 36
                            fillMode: Image.PreserveAspectFit
                            mipmap: true
                            source: "images/logo.png"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0

                            Text {
                                color: Theme.white
                                font.bold: true
                                font.letterSpacing: 1
                                font.pixelSize: 20
                                text: "Ubøros DJ"
                            }
                            Text {
                                color: root.deviceCount > 0 ? Theme.green : Theme.red
                                elide: Text.ElideRight
                                font.pixelSize: 11
                                Layout.fillWidth: true
                                text: root.deviceCount > 0 ? root.tr("Controller connected", "Controller collegato") : root.tr("No controller", "Nessun controller")
                            }
                        }
                        Skin.Button {
                            activeColor: Theme.white
                            implicitHeight: 36
                            implicitWidth: 36
                            text: "?"

                            onClicked: root.showTutorial()
                        }
                    }
                    Flickable {
                        Layout.fillHeight: true
                        Layout.fillWidth: true
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true
                        contentHeight: navColumn.implicitHeight
                        contentWidth: width

                        // Shows that the list goes on (a short screen does not show all the sections)
                        ScrollIndicator.vertical: ScrollIndicator {
                        }

                        ColumnLayout {
                            id: navColumn

                            spacing: 2
                            width: parent.width

                            NavItem {
                                Layout.fillWidth: true
                                key: "home"
                                title: root.tr("Quick settings", "Impostazioni rapide")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "SoundHardware"
                                title: root.tr("Audio", "Audio")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                dot: root.deviceCount > 0 ? Theme.green : "transparent"
                                key: "Controller"
                                title: root.tr("Controllers", "Controller")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "decks"
                                title: root.tr("Decks", "Deck")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "Interface"
                                title: root.tr("Interface", "Interfaccia")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "library"
                                title: root.tr("Library & USB", "Libreria e USB")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                dot: Mixxx.Analysis.active ? Theme.green : "transparent"
                                key: "analysis"
                                title: root.tr("Analysis", "Analisi")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "display"
                                title: root.tr("Display & power", "Schermo e consumi")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                key: "stems"
                                title: root.tr("Stems", "Stem")
                            }
                            NavItem {
                                Layout.fillWidth: true
                                dot: Mixxx.AppUpdater.supported && (Mixxx.AppUpdater.state === "available" || Mixxx.AppUpdater.state === "ready" || Mixxx.AppUpdater.state === "downloading") ? Theme.yellow : "transparent"
                                key: "updates"
                                title: Mixxx.AppUpdater.supported ? root.tr("Updates & help", "Aggiornamenti e aiuto") : root.tr("Help", "Aiuto")
                            }
                        }
                    }
                    // The way back to the DJ view never scrolls away
                    AbstractButton {
                        id: wideBack

                        Layout.fillWidth: true
                        implicitHeight: 52

                        background: Rectangle {
                            border.color: Qt.lighter(Theme.accentColor, 1.3)
                            border.width: 1
                            color: wideBack.pressed ? Qt.darker(Theme.accentColor, 1.4) : Theme.accentColor
                            radius: 14
                        }
                        contentItem: RowLayout {
                            spacing: 8

                            Text {
                                Layout.leftMargin: 12
                                color: Theme.white
                                font.bold: true
                                font.pixelSize: 26
                                text: "‹"
                            }
                            Text {
                                Layout.fillWidth: true
                                color: Theme.white
                                elide: Text.ElideRight
                                font.weight: Theme.weightLabel
                                font.pixelSize: 15
                                text: root.deviceCount > 0 ? root.tr("Back to the DJ view", "Torna alla vista DJ") : root.tr("Open the DJ view", "Apri la vista DJ")
                            }
                        }

                        onClicked: root.continueWithoutController()
                    }
                }
            }
            StackView {
                id: pane

                anchors.bottom: parent.bottom
                anchors.left: side.right
                anchors.right: parent.right
                anchors.top: parent.top
                initialItem: wideHome
                // No transitions: instant, nothing animated
                popEnter: null
                popExit: null
                pushEnter: null
                pushExit: null
                replaceEnter: null
                replaceExit: null
            }
        }
    }

    // Wide layout, first page: the controller devices, the quick settings, the plugin sections
    Component {
        id: wideHome

        Flickable {
            id: wideFlick

            boundsBehavior: Flickable.StopAtBounds
            clip: true
            contentHeight: wideColumn.implicitHeight + 32
            contentWidth: width

            ColumnLayout {
                id: wideColumn

                spacing: 12
                width: Math.min(wideFlick.width - 32, root.pageMaxWidth)
                x: (wideFlick.width - width) / 2
                y: 16

                Text {
                    color: Theme.accentColor
                    font.weight: Theme.weightLabel
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 1.2
                    font.pixelSize: 12
                    text: root.tr("Quick settings", "Impostazioni rapide")
                }
                Skin.QuickSettings {
                    Layout.fillWidth: true
                }
                Skin.DashboardStatusCard {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    deviceCount: root.deviceCount
                    knownDevices: root.knownDevices
                    openedByUser: root.openedByUser
                    unknownDevices: root.unknownDevices
                }
                PowerNotice {
                    Layout.fillWidth: true

                    onClicked: root.openMaintenance(root.tr("Stems", "Stem"), "stems")
                }
                Repeater {
                    model: Mixxx.Plugins.dashboardSections

                    delegate: Loader {
                        required property string modelData

                        Layout.fillWidth: true
                        source: modelData
                    }
                }
                // Last on the page: it shows up some seconds later, and above the tiles it
                // moved them under the finger
                OrphanNotice {
                    Layout.fillWidth: true

                    onClicked: root.openMaintenance(root.tr("Stems", "Stem"), "stems")
                }
                Item {
                    Layout.preferredHeight: 8
                }
            }
        }
    }

    Component {
        id: homePage

        Flickable {
            id: homeFlick

            // Tablets / big screens: a centered column, not stretched edge to edge
            readonly property real contentMaxWidth: 760

            boundsBehavior: Flickable.StopAtBounds
            clip: true
            contentHeight: column.implicitHeight + 32
            contentWidth: width

            ColumnLayout {
                id: column

                spacing: 14
                width: Math.min(homeFlick.width - 32, homeFlick.contentMaxWidth)
                x: (homeFlick.width - width) / 2
                y: 16

            // Header
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 12

                Image {
                    Layout.preferredHeight: 52
                    Layout.preferredWidth: 52
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    source: "images/logo.png"
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        color: Theme.white
                        font.bold: true
                        font.letterSpacing: 1
                        font.pixelSize: 26
                        text: "Ubøros DJ"
                    }
                    Text {
                        color: Theme.accentColor
                        font.letterSpacing: 1.5
                        font.pixelSize: 11
                        text: qsTr("FREE · OPEN SOURCE")
                    }
                }
                Skin.Button {
                    activeColor: Theme.white
                    implicitHeight: 40
                    implicitWidth: 40
                    text: "?"

                    onClicked: root.showTutorial()
                }
            }

            // Controller status card
            Skin.DashboardStatusCard {
                Layout.fillWidth: true
                deviceCount: root.deviceCount
                knownDevices: root.knownDevices
                openedByUser: root.openedByUser
                unknownDevices: root.unknownDevices
            }
            PowerNotice {
                Layout.fillWidth: true

                onClicked: root.openMaintenance(root.tr("Stems", "Stem"), "stems")
            }

                // The settings that are changed most, one tap each (also in the DJ view:
                // gear button / drag the toolbar down)
                Text {
                    Layout.topMargin: 6
                    color: Theme.accentColor
                    font.weight: Theme.weightLabel
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 1.2
                    font.pixelSize: 12
                    text: root.tr("Quick settings", "Impostazioni rapide")
                }
                Skin.QuickSettings {
                    Layout.fillWidth: true
                }

                Text {
                    Layout.topMargin: 6
                    color: Theme.accentColor
                    font.weight: Theme.weightLabel
                    font.capitalization: Font.AllUppercase
                    font.letterSpacing: 1.2
                    font.pixelSize: 12
                    text: root.tr("All settings", "Tutte le impostazioni")
                }

                GridLayout {
                    Layout.fillWidth: true
                    columnSpacing: 10
                    columns: 2
                    rowSpacing: 10

                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.tr("Output device, latency, routing", "Uscita audio, latenza, instradamento")
                        title: root.tr("Audio", "Audio")

                        onClicked: root.openSettingsSection(title, "SoundHardware")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.deviceCount > 0 ? root.tr("%1 connected", "%1 collegato").arg(root.deviceCount) : root.tr("None connected", "Nessuno collegato")
                        title: root.tr("Controllers", "Controller")

                        onClicked: root.openSettingsSection(title, "Controller")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.tr("CUE mode, tempo range, key lock, track load", "Modo CUE, intervallo del tempo, key lock, caricamento")
                        title: root.tr("Decks", "Deck")

                        onClicked: root.openDeckPage(title)
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: Theme.profileName(Mixxx.Config.interfaceProfile) + " · " + root.tr("profiles, waveform colors", "profili, colori delle onde")
                        title: root.tr("Interface", "Interfaccia")

                        onClicked: root.openSettingsSection(title, "Interface")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.tr("Import a USB drive, USB analyses, caches", "Importa una chiavetta, analisi USB, cache")
                        title: root.tr("Library & USB", "Libreria e USB")
                        visible: true

                        onClicked: root.openMaintenance(title, "library")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        // Cheap live state (no cache scan): the analysis runs in the background
                        accent: Mixxx.Analysis.active ? Theme.green : Theme.accentColor
                        subtitle: Mixxx.Analysis.active ? root.tr("Analysis running…", "Analisi in corso…") : root.tr("BPM and key detection, analyze tracks", "Rilevamento di BPM e tonalità, analisi dei brani")
                        title: root.tr("Analysis", "Analisi")

                        onClicked: root.openMaintenance(title, "analysis")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.tr("Waveforms, screen off, do not disturb", "Onde, spegnimento schermo, non disturbare")
                        title: root.tr("Display & power", "Schermo e consumi")

                        onClicked: root.openMaintenance(title, "display")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        subtitle: root.tr("Live stems, quality, preparing tracks", "Stem dal vivo, qualità, preparazione dei brani")
                        title: root.tr("Stems", "Stem")

                        onClicked: root.openMaintenance(title, "stems")
                    }
                    Skin.DashboardTile {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        // An update that is waiting is said here, on the home page
                        readonly property bool updateWaiting: Mixxx.AppUpdater.supported && (Mixxx.AppUpdater.state === "available" || Mixxx.AppUpdater.state === "ready" || Mixxx.AppUpdater.state === "downloading")

                        accent: updateWaiting ? Theme.yellow : Theme.accentColor
                        subtitle: updateWaiting ? root.tr("Update %1 available", "Aggiornamento %1 disponibile").arg(Mixxx.AppUpdater.availableVersion) : (Mixxx.AppUpdater.supported ? root.tr("Tutorial, automatic updates", "Tutorial, aggiornamenti automatici") : root.tr("Tutorial, maintenance", "Tutorial, manutenzione"))
                        title: Mixxx.AppUpdater.supported ? root.tr("Updates & help", "Aggiornamenti e aiuto") : root.tr("Help", "Aiuto")

                        onClicked: root.openMaintenance(title, "updates")
                    }
                }

                // Sections of the plugins (src/plugins; none without UBOROS_PLUGINS_DIR): one QML file each
                Repeater {
                    model: Mixxx.Plugins.dashboardSections

                    delegate: Loader {
                        required property string modelData

                        Layout.fillWidth: true
                        source: modelData
                    }
                }
                // Last on the page: it shows up some seconds later, and above the tiles it
                // moved them under the finger
                OrphanNotice {
                    Layout.fillWidth: true

                    onClicked: root.openMaintenance(root.tr("Stems", "Stem"), "stems")
                }
                Item {
                    Layout.preferredHeight: 8
                }
            }
        }
    }

    // A page of maintenance options (DashboardMaintenance.qml, one section only)
    Component {
        id: maintenancePage

        Item {
            id: pageRoot

            property string page
            property string pageTitle

            Skin.DashboardPageHeader {
                id: pageHeader

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                title: pageRoot.pageTitle

                showBack: !root.wide

                onBack: root.goBack()
            }
            Flickable {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: pageHeader.bottom
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                contentHeight: maintenance.implicitHeight + 32
                contentWidth: width

                Skin.DashboardMaintenance {
                    id: maintenance

                    page: pageRoot.page
                    width: Math.min(parent.width - 32, root.pageMaxWidth)
                    x: (parent.width - width) / 2
                    y: 8

                    onShowAbout: root.openAboutPage(root.tr("About and licences", "Informazioni e licenze"))
                    onShowTutorial: root.showTutorial()
                }
            }
        }
    }

    // About and licences (AboutPage.qml)
    Component {
        id: aboutPage

        Item {
            id: aboutRoot

            property string pageTitle

            Skin.DashboardPageHeader {
                id: aboutHeader

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                title: aboutRoot.pageTitle

                showBack: !root.wide

                onBack: root.goBack()
            }
            Flickable {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: aboutHeader.bottom
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                contentHeight: about.implicitHeight + 32
                contentWidth: width

                Skin.AboutPage {
                    id: about

                    width: Math.min(parent.width - 32, root.pageMaxWidth)
                    x: (parent.width - width) / 2
                    y: 8
                }
            }
        }
    }

    // The deck preferences (DashboardDeckPage.qml)
    Component {
        id: deckPage

        Item {
            id: deckRoot

            property string pageTitle

            Skin.DashboardPageHeader {
                id: deckHeader

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                title: deckRoot.pageTitle

                showBack: !root.wide

                onBack: root.goBack()
            }
            Flickable {
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: deckHeader.bottom
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                contentHeight: decks.implicitHeight + 32
                contentWidth: width

                Skin.DashboardDeckPage {
                    id: decks

                    width: Math.min(parent.width - 32, root.pageMaxWidth)
                    x: (parent.width - width) / 2
                    y: 8
                }
            }
        }
    }

    // A page of the settings (Settings/*.qml)
    Component {
        id: settingsPage

        Item {
            id: pageRoot

            property string pageTitle
            property string section

            Skin.DashboardPageHeader {
                id: pageHeader

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                title: pageRoot.pageTitle

                showBack: !root.wide

                onBack: root.goBack()
            }
            Skin.DashboardSettingsPage {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.margins: 12
                anchors.top: pageHeader.bottom
                section: pageRoot.section
                width: Math.min(parent.width - 24, Math.max(900, root.pageMaxWidth))
            }
        }
    }
}
