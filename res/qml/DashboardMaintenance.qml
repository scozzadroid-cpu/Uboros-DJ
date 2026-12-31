import "." as Skin
import Mixxx 1.0 as Mixxx
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "Theme"

// Dashboard pages of the Android hub (PortraitDashboard.qml): `page` chooses which
// section is built (analysis, library, display, stems, updates); the others are not
// created at all, so opening a page costs only that page.
ColumnLayout {
    id: root

    // "analysis", "library", "display", "stems" or "updates"
    property string page: ""
    // The pages that show the counters of the caches/analyses
    readonly property bool needsInfo: page === "analysis" || page === "library" || page === "stems"

    property var info: ({})
    signal showAbout
    signal showTutorial
    readonly property var options: Mixxx.Analysis.options
    // Destructive actions ask for a second tap within a few seconds
    property string armedAction: ""

    function formatBytes(bytes) {
        if (!bytes || bytes <= 0)
            return "0 MB";
        if (bytes >= 1024 * 1024 * 1024)
            return (bytes / (1024 * 1024 * 1024)).toFixed(1) + " GB";
        return Math.max(0.1, bytes / (1024 * 1024)).toFixed(1) + " MB";
    }
    function refresh() {
        root.info = Mixxx.Analysis.cacheInfo();
    }
    // First tap arms the action, a second tap within 4 s runs it
    function confirm(action) {
        if (root.armedAction === action) {
            root.armedAction = "";
            return true;
        }
        root.armedAction = action;
        disarmTimer.restart();
        return false;
    }

    // Italian system language -> Italian texts (like the Tutorial; English otherwise)
    readonly property bool updIt: Qt.locale().name.startsWith("it")

    function updStatusText() {
        const st = Mixxx.AppUpdater.state;
        const it = root.updIt;
        if (st === "checking")
            return it ? "Controllo in corso…" : qsTr("Checking…");
        if (st === "available")
            return (it ? "Disponibile: " : qsTr("Available: ")) + Mixxx.AppUpdater.availableVersion + " (" + Mixxx.AppUpdater.sizeMb.toFixed(0) + " MB)";
        if (st === "downloading")
            return (it ? "Download: " : qsTr("Downloading: ")) + Math.round(Mixxx.AppUpdater.progress * 100) + "%";
        if (st === "ready")
            return (it ? "Pronto da installare: " : qsTr("Ready to install: ")) + Mixxx.AppUpdater.availableVersion;
        if (st === "installing")
            return it ? "Installazione in corso…" : qsTr("Installing…");
        // A check that could not run (no network, no server answer) is not a
        // "last check": the neutral message below says it instead
        if (st === "error" && root.updErrorIsSoft())
            return "";
        const t = Mixxx.AppUpdater.lastCheck;
        const when = t > 0 ? new Date(t).toLocaleString(Qt.locale(), Locale.ShortFormat) : (it ? "mai" : qsTr("never"));
        const upToDate = Mixxx.AppUpdater.lastCheck > 0 && st === "idle";
        return (upToDate ? (it ? "Sei aggiornato. " : qsTr("You are up to date. ")) : "") + (it ? "Ultima verifica: " : qsTr("Last check: ")) + when;
    }
    // "network" and "check" only say that the website could not be asked or has
    // nothing to say (offline, server down, update.json not published yet): not
    // a fault of the app, so they are shown in neutral grey, not as an error.
    // The real errors (manifest, download, hash, missing, permission, install)
    // keep the warning colour; a wrong sha256 and a failed install are red.
    function updErrorIsSoft() {
        const code = Mixxx.AppUpdater.errorCode;
        return code === "network" || code === "check";
    }
    function updErrorColor() {
        const code = Mixxx.AppUpdater.errorCode;
        if (code === "network" || code === "check")
            return Theme.midGray;
        if (code === "hash" || code === "install")
            return Theme.red;
        return Theme.yellow;
    }
    function updErrorText() {
        if (Mixxx.AppUpdater.errorCode === "")
            return "";
        const it = root.updIt;
        switch (Mixxx.AppUpdater.errorCode) {
        case "network":
            return it ? "Impossibile controllare gli aggiornamenti: nessuna connessione. Riprova quando sei online." : qsTr("Could not check for updates: no network connection. Try again when you are online.");
        case "check":
            {
                // The detail is "<Exception>: <message>" (see AppUpdater.java): an HTTP
                // 4xx or a reply that is not update.json means "nothing published"
                const detail = Mixxx.AppUpdater.errorDetail || "";
                if (/HTTP (403|404|410)/.test(detail) || detail.indexOf("JSONException") >= 0)
                    return it ? "Nessun aggiornamento disponibile: il sito non ha ancora pubblicato informazioni di aggiornamento." : qsTr("No update available: the website has not published update information yet.");
                return it ? "Impossibile controllare gli aggiornamenti: il server non risponde. Riprova più tardi." : qsTr("Could not check for updates: the server is not reachable. Try again later.");
            }
        case "manifest":
            return it ? "Le informazioni di aggiornamento del sito non sono valide" : qsTr("The update information of the website is not valid");
        case "download":
            return it ? "Download interrotto: tocca \"Scarica\" per riprendere" : qsTr("Download interrupted: tap \"Download\" to resume");
        case "hash":
            return it ? "Il file scaricato non corrisponde (corrotto o alterato): scartato" : qsTr("The downloaded file does not match (corrupt or altered): discarded");
        case "missing":
            return it ? "File dell'aggiornamento non trovato: scaricalo di nuovo" : qsTr("Update file not found: download it again");
        case "permission":
            return it ? "Serve il permesso \"Installa app sconosciute\": nella pagina che si apre attiva \"Consenti da questa fonte\", torna qui e tocca di nuovo Installa" : qsTr("The \"Install unknown apps\" permission is needed: on the page that opens turn on \"Allow from this source\", come back and tap Install again");
        case "install":
            return (it ? "Installazione non riuscita: " : qsTr("Installation failed: ")) + Mixxx.AppUpdater.errorDetail;
        }
        return Mixxx.AppUpdater.errorCode;
    }

    spacing: 10

    // cacheInfo() reads the caches and the drives: only for the pages that show it
    Component.onCompleted: {
        if (needsInfo)
            refresh();
    }
    onVisibleChanged: {
        if (visible && needsInfo)
            refresh();
    }

    Connections {
        function onCacheChanged() {
            root.refresh();
        }

        target: Mixxx.Analysis
    }
    Timer {
        id: disarmTimer

        interval: 4000

        onTriggered: root.armedAction = ""
    }
    // Keep the counters fresh while a batch runs
    Timer {
        interval: 5000
        repeat: true
        running: root.needsInfo && Mixxx.Analysis.active && root.visible

        onTriggered: root.refresh()
    }

    component SectionTitle: Text {
        Layout.topMargin: 10
        color: Theme.midGray
        font.weight: Theme.weightLabel
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 1.2
        font.pixelSize: 12
    }
    // Group heading inside a section (the analysis options are many)
    component SubTitle: Text {
        Layout.topMargin: 8
        color: Theme.lightGray2
        font.weight: Theme.weightLabel
        font.pixelSize: 14
    }
    component Card: Rectangle {
        default property alias content: cardColumn.data

        Layout.fillWidth: true
        border.color: Theme.deckLineColor
        border.width: 1
        color: Theme.darkGray2
        implicitHeight: cardColumn.implicitHeight + 24
        radius: 12

        ColumnLayout {
            id: cardColumn

            anchors.left: parent.left
            anchors.margins: 14
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }
    component InfoLine: Text {
        Layout.fillWidth: true
        color: Theme.lightGray2
        font.pixelSize: 14
        wrapMode: Text.WordWrap
    }
    component Option: Skin.DashboardToggle {
        required property string option

        Layout.fillWidth: true
        on: !!Mixxx.Analysis.options[option]

        onSwitched: value => Mixxx.Analysis.setOption(option, value)
    }


    // ---- page "analysis" (built only when it is open)
    Loader {
        Layout.fillWidth: true
        active: root.page === "analysis"
        visible: active

        sourceComponent: ColumnLayout {
            spacing: 10
            width: parent ? parent.width : implicitWidth

        // ------------------------------------------------------------------ Volume
        SectionTitle {
            text: qsTr("Volume")
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: Mixxx.Config.normalizeLevel
            subtitle: qsTr("Brings every track to the same level, using the loudness measured by the analysis: loud tracks are lowered, quiet ones raised by up to 6 dB. A track not measured yet plays 6 dB lower until its analysis is done. Off: every track plays at its own level, untouched")
            title: qsTr("Normalize volume")

            onSwitched: value => Mixxx.Config.normalizeLevel = value
        }

        // ---------------------------------------------------------------- Analysis
        SectionTitle {
            text: qsTr("Track analysis")
        }
        Card {
            InfoLine {
                color: Theme.white
                font.weight: Theme.weightLabel
                font.pixelSize: 16
                text: Mixxx.Analysis.active ? (Mixxx.Analysis.totalTracks > 0 ? qsTr("Analyzing track %1 of %2").arg(Mixxx.Analysis.currentTrack).arg(Mixxx.Analysis.totalTracks) : qsTr("Analyzing…")) : qsTr("No analysis running")
            }
            ProgressBar {
                id: analysisProgress

                Layout.fillWidth: true
                from: 0
                implicitHeight: 8
                to: 1
                value: Mixxx.Analysis.totalTracks > 0 ? (Mixxx.Analysis.currentTrack - 1 + Mixxx.Analysis.trackProgress) / Mixxx.Analysis.totalTracks : 0
                visible: Mixxx.Analysis.active

                background: Rectangle {
                    color: Theme.darkGray3
                    radius: 4
                }
                contentItem: Item {
                    Rectangle {
                        color: Theme.accent
                        height: parent.height
                        radius: 4
                        width: analysisProgress.visualPosition * parent.width
                    }
                }
            }
            InfoLine {
                text: qsTr("%1 tracks in the library · %2 without BPM · %3 without waveform · %4 without loudness").arg(root.info.libraryTracks || 0).arg(root.info.tracksWithoutBpm || 0).arg(root.info.tracksWithoutWaveform || 0).arg(root.info.tracksWithoutReplayGain || 0)
            }
            InfoLine {
                color: Theme.midGray
                font.pixelSize: 12
                text: qsTr("The analysis pauses while a deck is playing and resumes afterwards.")
            }
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: qsTr("Stop the running analysis; finished tracks are kept")
            title: qsTr("Stop analysis")
            visible: Mixxx.Analysis.active

            onClicked: Mixxx.Analysis.stop()
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: qsTr("Only tracks without BPM, key or waveform")
            title: qsTr("Analyze missing tracks")

            onClicked: Mixxx.Analysis.analyze("missing")
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: qsTr("Tracks of the connected USB drives and SD cards")
            title: qsTr("Analyze USB drive tracks")

            onClicked: Mixxx.Analysis.analyze("drives")
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: qsTr("Every track; parts already analyzed are skipped")
            title: qsTr("Analyze the whole library")

            onClicked: Mixxx.Analysis.analyze("all")
        }
        SubTitle {
            text: root.updIt ? "In background" : qsTr("In the background")
        }
        Option {
            option: "pauseWhileScrolling"
            subtitle: qsTr("The analysis sleeps while you scroll the library, so the list stays smooth")
            title: qsTr("Pause while scrolling")
        }
        Option {
            option: "batchLittleCores"
            subtitle: qsTr("The analysis of the library uses only the slow, low-power cores of the phone (applies to the next analysis). Slower, but it stays out of the way of the app and keeps the phone cooler")
            title: qsTr("Analyze on the slow cores")
        }
        Option {
            option: "replayGain"
            subtitle: qsTr("Measure the loudness of the tracks that have none. It is used by Normalize volume")
            title: qsTr("Measure loudness")
        }
        SubTitle {
            text: root.updIt ? "Ritmo (BPM)" : qsTr("Tempo (BPM)")
        }
        Option {
            option: "bpmDetection"
            subtitle: qsTr("Detect BPM and beat grid of tracks that have none")
            title: qsTr("BPM detection")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.bpmDetection
            option: "bpmFixedTempo"
            subtitle: qsTr("Straight grid for electronic music; off for live drums")
            title: qsTr("Assume constant tempo")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.bpmDetection
            option: "bpmFast"
            subtitle: qsTr("Faster, less accurate: analyzes only part of the track")
            title: qsTr("Fast BPM analysis")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.bpmDetection
            option: "bpmReanalyzeOnChange"
            subtitle: qsTr("Analyze the beat grid again when these settings change")
            title: qsTr("Re-detect BPM after changes")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.bpmDetection
            option: "bpmReanalyzeImported"
            subtitle: qsTr("Replaces the rekordbox grids with the app's own: usually leave off")
            title: qsTr("Re-detect BPM of imported tracks")
        }
        SubTitle {
            text: root.updIt ? "Tonalità" : qsTr("Key")
        }
        Option {
            option: "keyDetection"
            subtitle: qsTr("Detect the key (shown as 8A (Am))")
            title: qsTr("Key detection")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.keyDetection
            option: "keyFast"
            subtitle: qsTr("Faster, less accurate")
            title: qsTr("Fast key analysis")
        }
        Option {
            Layout.leftMargin: 16
            enabled: !!root.options.keyDetection
            option: "keyReanalyzeOnChange"
            subtitle: qsTr("Analyze the key again when these settings change")
            title: qsTr("Re-detect key after changes")
        }
        }
    }

    // ---- page "library" (built only when it is open)
    Loader {
        Layout.fillWidth: true
        active: root.page === "library"
        visible: active

        sourceComponent: ColumnLayout {
            spacing: 10
            width: parent ? parent.width : implicitWidth

            // USB drives that Android does not mount (e.g. FAT32 without a partition table):
            // copied to the phone, no root needed. Only here and in the Dashboard.
            Skin.DashboardAction {
                Layout.fillWidth: true
                // Refused while a deck plays (the import takes the drives from Android)
                property bool refused: false

                subtitle: refused ? (root.updIt ? "Ferma i deck prima di importare: l'importazione scollega le chiavette" : qsTr("Stop the decks first: the import disconnects the drives")) : (root.updIt ? "Copia una chiavetta sul telefono, senza root: export rekordbox o solo file audio in cartelle" : qsTr("Copy a USB drive to the phone, no root needed: a rekordbox export or just audio files in folders"))
                title: root.updIt ? "Importa chiavetta USB" : qsTr("Import USB drive")
                visible: Qt.platform.os === "android"

                onClicked: refused = !Mixxx.Library.importUsbDrives()
            }
        SubTitle {
            text: root.updIt ? "Chiavette USB" : qsTr("USB drives")
        }
        Option {
            option: "devicePreanalysis"
            subtitle: qsTr("Analyze all the tracks of a USB drive in the background when it is opened")
            title: qsTr("Pre-analyze USB drives")
        }
        Option {
            option: "deviceStore"
            subtitle: qsTr("Keep the analyses on the drive (MIXXX folder, next to PIONEER): the drive works on another phone without analyzing again")
            title: qsTr("Store analyses on the USB drive")
        }
        // ------------------------------------------------------------------- Cache
        SectionTitle {
            text: qsTr("Cache")
        }
        Card {
            InfoLine {
                text: qsTr("Waveforms on the phone: %1 (overviews %2)").arg(root.formatBytes(root.info.waveformBytes)).arg(root.formatBytes(root.info.summaryBytes))
            }
            Repeater {
                model: root.info.drives || []

                delegate: InfoLine {
                    required property var modelData

                    text: qsTr("%1: %2 analyses on the drive, %3 · %4 free%5").arg(modelData.label).arg(modelData.sidecars).arg(root.formatBytes(modelData.bytes)).arg(root.formatBytes(modelData.freeBytes)).arg(modelData.writable ? "" : qsTr(" · read-only"))
                }
            }
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: root.armedAction === "waveforms" ? qsTr("Tap again to confirm") : qsTr("Rebuilt when a track is loaded or analyzed; USB drive tracks reload theirs from the drive")
            title: qsTr("Clear waveform cache")

            onClicked: {
                if (root.confirm("waveforms"))
                    Mixxx.Analysis.clearWaveformCache();
            }
        }
        Repeater {
            model: (root.info.drives || []).filter(drive => drive.sidecars > 0)

            delegate: Skin.DashboardAction {
                required property var modelData

                Layout.fillWidth: true
                subtitle: root.armedAction === modelData.path ? qsTr("Tap again to confirm") : qsTr("Deletes only the MIXXX/ANLZ folder of %1; rekordbox data and music are not touched. Not while a deck is playing.").arg(modelData.label)
                title: qsTr("Delete analyses on %1").arg(modelData.label)

                onClicked: {
                    if (root.confirm(modelData.path))
                        Mixxx.Analysis.deleteDriveAnalyses(modelData.path);
                }
            }
        }
        }
    }

    // ---- page "display" (built only when it is open)
    Loader {
        Layout.fillWidth: true
        active: root.page === "display"
        visible: active

        sourceComponent: ColumnLayout {
            spacing: 10
            width: parent ? parent.width : implicitWidth

        // --------------------------------------------------------------- Waveforms
        SectionTitle {
            text: qsTr("Waveforms")
        }
        Mixxx.ControlProxy {
            id: perfMode

            group: "[Skin]"
            key: "performance_mode"
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: perfMode.value > 0
            readonly property bool italian: Qt.locale().name.startsWith("it")

            subtitle: italian ? "Waveform ridisegnate a ogni frame anche a deck fermo (niente scatto al play), niente analisi in background né rifinitura stem, schermo sempre acceso. Più batteria; sempre spente all'avvio. Anche il bottone con il simbolo tachimetro/fuoco della toolbar" : qsTr("Waveforms redrawn at every frame also while stopped (no hitch when you press play), no background analysis or stem refinement, screen always on. Uses more battery; always off at start. Also the toolbar button with the speedometer/flame symbol")
            title: italian ? "Massime prestazioni" : qsTr("Full speed")

            onSwitched: value => perfMode.value = value ? 1 : 0
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            enabled: Mixxx.Config.waveformGpuSupported
            on: Mixxx.Config.waveformGpu
            subtitle: Mixxx.Config.waveformGpuSupported ? qsTr("The graphics chip draws the scrolling waveforms: smoother and lighter on the processor. Turn off if they look wrong. Applies from the next start of the app") : qsTr("Not available: this phone's graphics chip can't draw them (OpenGL ES 3 needed)")
            title: qsTr("Waveforms drawn by the GPU")

            onSwitched: value => Mixxx.Config.waveformGpu = value
        }

        // ------------------------------------------------------------------ Screen
        SectionTitle {
            text: qsTr("Screen (OLED)")
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: Mixxx.Config.burnInProtection
            subtitle: qsTr("Against burn-in on OLED screens: whites a bit dimmer, the view moves by 2 pixels every 3 minutes. No cost for the graphics chip")
            title: qsTr("Burn-in protection")

            onSwitched: value => Mixxx.Config.burnInProtection = value
        }
        Skin.DashboardAction {
            readonly property var choices: [0, 2, 5, 10, 15]

            Layout.fillWidth: true
            subtitle: qsTr("Black screen after this time without touching the controller or the screen; the music goes on. The controller wakes it (and works as usual), a touch only wakes it. Tap to change")
            title: Mixxx.Config.screenOffMinutes > 0 ? qsTr("Screen off when idle: after %1 min").arg(Mixxx.Config.screenOffMinutes) : qsTr("Screen off when idle: never")

            onClicked: {
                const index = choices.indexOf(Mixxx.Config.screenOffMinutes);
                Mixxx.Config.screenOffMinutes = choices[(index + 1) % choices.length];
            }
        }

        // ----------------------------------------------------------- Notifications
        SectionTitle {
            text: root.updIt ? "Notifiche" : qsTr("Notifications")
        }
        Mixxx.ControlProxy {
            id: doNotDisturb

            group: "[Config]"
            key: "android_dnd"
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: doNotDisturb.value > 0
            subtitle: root.updIt ? "Mentre usi l'app o un deck suona il telefono è in Non disturbare, così i suoni delle notifiche non finiscono nel mix. Quando esci torna com'era. Android chiede una volta il permesso" : qsTr("While you use the app or a deck plays the phone is in Do Not Disturb, so the notification sounds do not end up in the mix. When you leave it goes back as it was. Android asks for the permission once")
            title: root.updIt ? "Non disturbare" : qsTr("Do not disturb")

            onSwitched: value => doNotDisturb.value = value ? 1 : 0
        }
        }
    }

    // ---- page "stems" (built only when it is open)
    Loader {
        Layout.fillWidth: true
        active: root.page === "stems"
        visible: active

        sourceComponent: ColumnLayout {
            spacing: 10
            width: parent ? parent.width : implicitWidth

        // ------------------------------------------------------------------- Stems
        SectionTitle {
            text: qsTr("Stems")
        }
        Card {
            InfoLine {
                text: qsTr("%1 stem files in the library (%2)").arg(root.info.stemTracks || 0).arg(root.formatBytes(root.info.stemBytes))
            }
            InfoLine {
                color: Theme.midGray
                font.pixelSize: 12
                text: qsTr("Stem files (.stem.mp4) play with 4 separate parts: vocals, drums, bass, melody.")
            }
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            enabled: false
            opacity: 0.5
            subtitle: root.updIt ? "Non c'è ancora: per ora gli stem si fanno per i brani che sono sui deck" : qsTr("Not there yet: for now the stems are made for the tracks on the decks")
            title: root.updIt ? "Prepara gli stem di tanti brani" : qsTr("Prepare the stems of many tracks")
        }
        // Stems kept next to the tracks (StemStore) and the files left behind
        Mixxx.ControlProxy {
            id: keepStems

            group: "[Stems]"
            key: "keep_stems"
        }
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
            id: orphanBusy

            group: "[Stems]"
            key: "orphan_busy"
        }
        Mixxx.ControlProxy {
            id: orphanScan

            group: "[Stems]"
            key: "orphan_scan"
        }
        Mixxx.ControlProxy {
            id: orphanCleanup

            group: "[Stems]"
            key: "orphan_cleanup"
        }
        // Opening the page looks for them again (at most every 5 minutes)
        Component.onCompleted: orphanScan.value = 1
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: keepStems.value > 0
            subtitle: root.updIt ? "Quando un brano è separato tutto, gli stem si salvano accanto a lui (chiavetta o memoria del telefono, cartella MIXXX/STEMS; se non si può scrivere, nella memoria dell'app): la prossima volta che lo carichi sono già pronti. FLAC senza perdita, circa 10 MB al minuto. Se il brano cambia o non c'è più, gli stem non si usano e qui sotto compare la pulizia" : qsTr("When a track is fully separated its stems are saved next to it (USB drive or phone storage, folder MIXXX/STEMS; in the app's storage if that cannot be written): the next time you load it they are ready at once. Lossless FLAC, about 10 MB per minute. If the track changes or is gone the stems are not used and the cleanup appears below")
            title: root.updIt ? "Salva gli stem accanto al brano" : qsTr("Keep the stems next to the track")

            onSwitched: value => keepStems.value = value ? 1 : 0
        }
        Mixxx.ControlProxy {
            id: keepLimit

            group: "[Stems]"
            key: "keep_limit_gb"
        }
        Mixxx.ControlProxy {
            id: powerWarning

            group: "[Stems]"
            key: "power_warning"
        }
        Skin.DashboardChoice {
            Layout.fillWidth: true
            current: Math.round(keepLimit.value)
            model: [{
                    "label": "2 GB",
                    "value": 2
                }, {
                    "label": "5 GB",
                    "value": 5
                }, {
                    "label": "10 GB",
                    "value": 10
                }, {
                    "label": "20 GB",
                    "value": 20
                }, {
                    "label": "50 GB",
                    "value": 50
                }, {
                    "label": root.updIt ? "Nessuno" : qsTr("None"),
                    "value": 0
                }]
            subtitle: (root.updIt ? "Per ogni chiavetta e per la memoria del telefono. 10 GB sono circa 250 brani. Quando il limite è raggiunto fanno posto gli stem non usati da più tempo (si rifanno al prossimo caricamento). In ogni caso resta libero 1 GB sulla chiavetta e 2 GB sul telefono" : qsTr("For each USB drive and for the phone storage. 10 GB are about 250 tracks. When the limit is reached the stems not used for the longest time make room (they are made again at the next load). In any case 1 GB stays free on a drive and 2 GB on the phone"))
            title: root.updIt ? "Spazio massimo per gli stem salvati" : qsTr("Most room for the kept stems")
            visible: keepStems.value > 0

            onPicked: value => keepLimit.value = value
        }
        Skin.DashboardAction {
            readonly property int files: Math.round(orphanStems.value + orphanAnalyses.value)

            Layout.fillWidth: true
            enabled: orphanBusy.value === 0
            subtitle: {
                const it = root.updIt;
                if (orphanBusy.value === 2)
                    return it ? "Pulizia in corso…" : qsTr("Deleting…");
                if (root.armedAction === "orphans")
                    return it ? "Tocca di nuovo per confermare" : qsTr("Tap again to confirm");
                const parts = (it ? "%1 stem e %2 analisi" : qsTr("%1 stem files and %2 analyses")).arg(Math.round(orphanStems.value)).arg(Math.round(orphanAnalyses.value));
                return parts + (it ? " di brani che non ci sono più o sono cambiati (" : qsTr(" of tracks that are gone or changed (")) + root.formatBytes(orphanBytes.value) + (it ? "). Cancella solo questi file nelle cartelle MIXXX/STEMS e MIXXX/ANLZ, mai la musica. Non mentre un deck suona" : qsTr("). Deletes only these files in the MIXXX/STEMS and MIXXX/ANLZ folders, never music. Not while a deck is playing"));
            }
            title: root.updIt ? "Pulisci i file rimasti senza brano" : qsTr("Clean up the files left without their track")
            visible: files > 0 || orphanBusy.value === 2

            onClicked: {
                if (root.confirm("orphans"))
                    orphanCleanup.value = 1;
            }
        }
        Mixxx.ControlProxy {
            id: stemQuality

            group: "[Stems]"
            key: "quality"
        }
        Mixxx.ControlProxy {
            id: stemBestWhenIdle

            group: "[Stems]"
            key: "best_when_idle"
        }
        Mixxx.ControlProxy {
            id: stemSpeed

            group: "[Stems]"
            key: "speed"
        }
        Skin.DashboardAction {
            readonly property var names: [qsTr("automatic"), qsTr("light"), qsTr("balanced")]
            readonly property var descriptions: [
                qsTr("Chosen from the speed test of this phone (balanced, or light if the phone is slow); it also proposes the light quality if the stems arrive late or the audio drops out"),
                qsTr("For less powerful phones: fast, a bit less clean"),
                qsTr("Clean stems; needs a recent phone")]

            Layout.fillWidth: true
            subtitle: descriptions[Math.round(stemQuality.value)] + (stemSpeed.value > 0 ? qsTr(" (last separation %1× real time)").arg(stemSpeed.value.toFixed(1)) : "") + qsTr(". Tap to change")
            title: qsTr("Stem quality while playing: %1").arg(names[Math.round(stemQuality.value)] || names[0])

            onClicked: stemQuality.value = (Math.round(stemQuality.value) + 1) % 3
        }
        Mixxx.ControlProxy {
            id: stemSpeedLight

            group: "[Stems]"
            key: "speed_light"
        }
        Mixxx.ControlProxy {
            id: stemSpeedBalanced

            group: "[Stems]"
            key: "speed_balanced"
        }
        Mixxx.ControlProxy {
            id: stemSpeedBest

            group: "[Stems]"
            key: "speed_best"
        }
        Mixxx.ControlProxy {
            id: stemSpeedTest

            group: "[Stems]"
            key: "speed_test"
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            enabled: stemSpeedTest.value < 1
            subtitle: (stemSpeedBalanced.value > 0 || stemSpeedLight.value > 0
                    ? qsTr("Light %1×, balanced %2×, best %3× real time. ").arg(stemSpeedLight.value.toFixed(1)).arg(stemSpeedBalanced.value.toFixed(1)).arg(stemSpeedBest.value.toFixed(1))
                    : qsTr("Not measured yet. "))
                + qsTr("The automatic quality follows it: balanced if the phone does at least 1.6×, light otherwise. It runs by itself once, while no deck plays, and takes about a minute")
            title: stemSpeedTest.value > 0 ? qsTr("Measuring the stem speed of this phone…") : qsTr("Test the stem speed of this phone")

            onClicked: stemSpeedTest.value = 1
        }
        Mixxx.ControlProxy {
            id: stemLiveStems

            group: "[Stems]"
            key: "live_stems"
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: stemLiveStems.value > 0
            subtitle: qsTr("The stems of every track without stems are separated as soon as it is loaded, without waiting for SMART CFX. Also the \"Live Stems\" button of the toolbar")
            title: qsTr("Live stems")

            onSwitched: value => stemLiveStems.value = value ? 1 : 0
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: stemBestWhenIdle.value > 0
            subtitle: qsTr("While no deck is playing, the loaded tracks whose stems you asked for are separated again at the best quality. It stops as soon as a deck plays") + (powerWarning.value === 1 ? (root.updIt ? ". Attenzione: ora il telefono è caldo" : qsTr(". Note: the phone is hot now")) : (powerWarning.value === 2 ? (root.updIt ? ". Attenzione: batteria sotto il 30 % e non in carica" : qsTr(". Note: battery under 30 % and not charging")) : ""))
            title: qsTr("Best quality while not playing")

            onSwitched: value => stemBestWhenIdle.value = value ? 1 : 0
        }
        Option {
            option: "stemAutoReset"
            subtitle: qsTr("Volume and mute of each stem return to normal when a track is loaded")
            title: qsTr("Reset stem controls on load")
        }
        Option {
            option: "bpmFromDrums"
            subtitle: qsTr("Detect the BPM of stem files from the drums stem only")
            title: qsTr("BPM from the drums stem")
        }
        Option {
            option: "keyWithoutDrums"
            subtitle: qsTr("Detect the key of stem files without the drums stem")
            title: qsTr("Key without the drums stem")
        }
        }
    }

    // ---- page "updates" (built only when it is open)
    Loader {
        Layout.fillWidth: true
        active: root.page === "updates"
        visible: active

        sourceComponent: ColumnLayout {
            spacing: 10
            width: parent ? parent.width : implicitWidth

        // -------------------------------------------------------------------- Help
        SectionTitle {
            text: root.updIt ? "Aiuto" : qsTr("Help")
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: root.updIt ? "Mostra di nuovo il tour di benvenuto" : qsTr("Show the first-run tour again")
            title: qsTr("Tutorial")

            onClicked: {
                Mixxx.Config.tutorialDone = false;
                root.showTutorial();
            }
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: root.updIt ? "La licenza, il codice sorgente e il software di altri che c'è nell'app" : qsTr("The licence, the source code and the software of others inside the app")
            title: root.updIt ? "Informazioni e licenze" : qsTr("About and licences")

            onClicked: root.showAbout()
        }

        // ----------------------------------------------------------------- Updates
        // Over-the-air update from the website (Android builds with ENABLE_SELF_UPDATE)
        SectionTitle {
            text: root.updIt ? "Aggiornamenti" : qsTr("Updates")
            visible: Mixxx.AppUpdater.supported
        }
        Card {
            visible: Mixxx.AppUpdater.supported

            InfoLine {
                color: Theme.white
                font.weight: Theme.weightLabel
                font.pixelSize: 16
                text: (root.updIt ? "Versione installata: " : qsTr("Installed version: ")) + Mixxx.AppUpdater.installedVersion
            }
            InfoLine {
                text: root.updStatusText()
                visible: text.length > 0
            }
            ProgressBar {
                id: updateProgress
                Layout.fillWidth: true
                from: 0
                implicitHeight: 8
                to: 1
                value: Mixxx.AppUpdater.progress
                visible: Mixxx.AppUpdater.state === "downloading"

                background: Rectangle {
                    color: Theme.darkGray3
                    radius: 4
                }
                // An Item: the bar sizes its contentItem to its whole width
                // (the Rectangle showed full before the first progress)
                contentItem: Item {
                    Rectangle {
                        color: Theme.accentColor
                        height: parent.height
                        radius: 4
                        width: updateProgress.visualPosition * parent.width
                    }
                }
            }
            InfoLine {
                color: root.updErrorColor()
                text: root.updErrorText()
                visible: text.length > 0
            }
        }
        Skin.DashboardToggle {
            Layout.fillWidth: true
            on: Mixxx.AppUpdater.autoUpdate
            subtitle: root.updIt ? "Controlla il sito all'avvio (dopo circa un minuto) e poi ogni 24 ore di uso, e scarica la nuova versione da sola solo su una rete non a consumo (Wi-Fi o Ethernet), mai mentre un deck suona o con le massime prestazioni accese. Non installa mai da sola: chiede sempre conferma (l'installazione ferma l'audio e chiude l'app)" : qsTr("Checks the website at startup (after about a minute) and then every 24 hours of use, and downloads the new version by itself only on an unmetered network (Wi-Fi or Ethernet), never while a deck is playing or full speed is on. It never installs by itself: it always asks (installing stops the audio and closes the app)")
            title: root.updIt ? "Aggiornamenti automatici" : qsTr("Automatic updates")
            visible: Mixxx.AppUpdater.supported

            onSwitched: value => Mixxx.AppUpdater.autoUpdate = value
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            enabled: Mixxx.AppUpdater.state !== "checking" && Mixxx.AppUpdater.state !== "downloading" && Mixxx.AppUpdater.state !== "installing"
            subtitle: root.updIt ? "Chiede al sito se c'è una versione nuova" : qsTr("Asks the website if there is a new version")
            title: root.updIt ? "Controlla ora" : qsTr("Check now")
            visible: Mixxx.AppUpdater.supported

            onClicked: Mixxx.AppUpdater.checkNow()
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            subtitle: Mixxx.AppUpdater.meteredBlocked ? (root.updIt ? "Sei su una rete a consumo: il download automatico aspetta il Wi-Fi. Tocca per scaricare comunque" : qsTr("You are on a metered network: the automatic download waits for Wi-Fi. Tap to download anyway")) : ""
            title: root.updIt ? "Scarica l'aggiornamento" : qsTr("Download the update")
            visible: Mixxx.AppUpdater.supported && Mixxx.AppUpdater.state === "available"

            onClicked: Mixxx.AppUpdater.download()
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            title: root.updIt ? "Annulla il download" : qsTr("Cancel the download")
            visible: Mixxx.AppUpdater.supported && Mixxx.AppUpdater.state === "downloading"

            onClicked: Mixxx.AppUpdater.cancel()
        }
        Skin.DashboardAction {
            Layout.fillWidth: true
            enabled: Mixxx.AppUpdater.installBlockedBy === ""
            subtitle: Mixxx.AppUpdater.installBlockedBy === "playing" ? (root.updIt ? "Un deck sta suonando: ferma la musica per installare" : qsTr("A deck is playing: stop the music to install")) : Mixxx.AppUpdater.installBlockedBy === "performance" ? (root.updIt ? "Massime prestazioni accese: spegnile per installare" : qsTr("Full speed is on: turn it off to install")) : (root.updIt ? "Ferma l'audio e chiude l'app" : qsTr("Stops the audio and closes the app"))
            title: root.updIt ? "Installa l'aggiornamento" : qsTr("Install the update")
            visible: Mixxx.AppUpdater.supported && Mixxx.AppUpdater.state === "ready"

            onClicked: Mixxx.AppUpdater.install()
        }

        // --------------------------------------------------------------------- Logs
        // The log (mixxx.log in the app's data folder) is what helps to find a problem; these
        // limits keep it from taking the phone's space. Applied at the next start.
        SectionTitle {
            text: root.updIt ? "Log" : qsTr("Logs")
        }
        Skin.DashboardChoice {
            Layout.fillWidth: true
            current: Mixxx.Config.logMaxFileSizeMb
            model: [{
                    "label": "5 MB",
                    "value": 5
                }, {
                    "label": "20 MB",
                    "value": 20
                }, {
                    "label": "50 MB",
                    "value": 50
                }, {
                    "label": "100 MB",
                    "value": 100
                }, {
                    "label": "500 MB",
                    "value": 500
                }, {
                    "label": root.updIt ? "Nessun limite" : qsTr("No limit"),
                    "value": 0
                }]
            subtitle: root.updIt ? "Dimensione massima del file di log: oltre, smette di scrivere. Vale dal prossimo avvio" : qsTr("Largest size of the log file: beyond it nothing more is written. Applies from the next start")
            title: root.updIt ? "Dimensione massima del log" : qsTr("Largest log file")

            onPicked: value => Mixxx.Config.logMaxFileSizeMb = value
        }
        Skin.DashboardChoice {
            Layout.fillWidth: true
            current: Mixxx.Config.logMaxOldFiles
            model: [{
                    "label": "1",
                    "value": 1
                }, {
                    "label": "3",
                    "value": 3
                }, {
                    "label": "5",
                    "value": 5
                }, {
                    "label": "10",
                    "value": 10
                }, {
                    "label": "20",
                    "value": 20
                }]
            subtitle: root.updIt ? "Quanti log delle sessioni precedenti si tengono (uno per avvio). I più vecchi vengono cancellati al prossimo avvio" : qsTr("How many logs of earlier sessions are kept (one per start). The oldest are deleted at the next start")
            title: root.updIt ? "Log precedenti da conservare" : qsTr("Older logs to keep")

            onPicked: value => Mixxx.Config.logMaxOldFiles = value
        }
        }
    }
}
