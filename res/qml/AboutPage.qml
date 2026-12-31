import QtQuick
import QtQuick.Layouts
import Mixxx 1.0 as Mixxx
import "Theme"

// "About and licences" page of the Android hub (PortraitDashboard.qml): the GPL notice, the
// source code and the software of others inside the app. The same list is in NOTICE.md; the
// full texts of the licences are packed in the APK (packaging/licenses, assets/licenses in the APK).
ColumnLayout {
    id: root

    readonly property bool italian: Qt.locale().name.startsWith("it")

    // [name, licence]
    readonly property var models: [
        ["HTDemucs (Demucs) © Meta Platforms, Inc. and affiliates", "MIT"],
        ["Spleeter © 2019-present Deezer SA", "MIT"],
        ["SCNet © 2024 starrytong", "MIT"]
    ]
    readonly property var parts: [
        ["Qt 6", "LGPL 3"],
        ["Oboe, OpenSSL, Abseil, AndroidX, Kotlin", "Apache 2.0"],
        ["libaums", "Apache 2.0"],
        ["MNN", "Apache 2.0"],
        ["LLVM OpenMP", "Apache 2.0 + LLVM"],
        ["PortAudio", "MIT"],
        ["FFTW, Rubber Band, QM DSP", "GPL 2+"],
        ["libKeyFinder", "GPL 3+"],
        ["xwax", "GPL 3"],
        ["CAPS reverb, libmad, libid3tag", "GPL 2+"],
        ["FFmpeg, SoundTouch, TagLib", "LGPL 2.1+"],
        ["libsndfile, mpg123, Chromaprint, libusb", "LGPL 2.1+"],
        ["LAME, libshout", "LGPL 2+"],
        ["ReplayGain, fidlib, mp3guessenc", "LGPL 2.1+"],
        ["libdjinterop", "LGPL 3+"],
        ["FLAC, Ogg, Vorbis, Opus, WavPack", "BSD"],
        ["libsamplerate, HIDAPI, QtKeychain, Protocol Buffers", "BSD"],
        ["libebur128, Kaitai Struct, SPSCQueue, libdeflate, GSL", "MIT"],
        ["Lilv, Serd, Sord, Zix", "ISC"],
        ["SLEEF", "Boost 1.0"],
        ["FDK AAC", "Fraunhofer FDK AAC"],
        ["crate-digger", "EPL 1.0"],
        ["SQLite, libmodplug", root.tr("public domain", "pubblico dominio")],
        ["Open Sans", "Apache 2.0"],
        ["Source Sans 3", "OFL 1.1"],
        ["Ubuntu", "Ubuntu Font Licence 1.0"]
    ]

    function tr(en, it) {
        return root.italian ? it : en;
    }

    spacing: 10

    component SectionTitle: Text {
        Layout.topMargin: 10
        color: Theme.midGray
        font.capitalization: Font.AllUppercase
        font.family: Theme.fontFamily
        font.letterSpacing: 1.2
        font.pixelSize: Theme.fontSizeSmall
        font.weight: Theme.weightLabel
    }
    component Card: Rectangle {
        default property alias content: cardColumn.data

        Layout.fillWidth: true
        border.color: Theme.deckLineColor
        border.width: 1
        color: Theme.darkGray2
        implicitHeight: cardColumn.implicitHeight + 2 * Theme.spacingL
        radius: Theme.radiusLarge

        ColumnLayout {
            id: cardColumn

            anchors.left: parent.left
            anchors.margins: Theme.spacingXL
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.spacingM
        }
    }
    component Paragraph: Text {
        Layout.fillWidth: true
        color: Theme.textSecondaryColor
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeBody
        wrapMode: Text.WordWrap
    }
    component PartList: Repeater {
        delegate: RowLayout {
            id: part

            required property var modelData

            Layout.fillWidth: true
            spacing: Theme.spacingL

            Text {
                Layout.alignment: Qt.AlignTop
                Layout.fillWidth: true
                color: Theme.white
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBody
                text: part.modelData[0]
                wrapMode: Text.WordWrap
            }
            Text {
                Layout.alignment: Qt.AlignTop
                color: Theme.textMutedColor
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSizeBody
                text: part.modelData[1]
            }
        }
    }

    Card {
        Text {
            Layout.fillWidth: true
            color: Theme.white
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSizeTitle
            font.weight: Theme.weightLabel
            text: ("Ubøros DJ " + Mixxx.AppUpdater.installedVersion).trim()
            wrapMode: Text.WordWrap
        }
        Paragraph {
            text: root.tr("Ubøros DJ is a modified version of Mixxx (mixxx.org), copyright © 2001-2025 Mixxx Development Team.", "Ubøros DJ è una versione modificata di Mixxx (mixxx.org), copyright © 2001-2025 Mixxx Development Team.")
        }
        Paragraph {
            text: root.tr("It is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 2 of the License, or (at your option) any later version.", "È software libero: puoi ridistribuirlo e/o modificarlo secondo i termini della GNU General Public License pubblicata dalla Free Software Foundation, versione 2 o (a tua scelta) una versione successiva.")
        }
        Paragraph {
            text: root.tr("It is distributed in the hope that it will be useful, but without any warranty; without even the implied warranty of merchantability or fitness for a particular purpose.", "È distribuito nella speranza che sia utile, ma senza alcuna garanzia, nemmeno quella implicita di commerciabilità o di idoneità a uno scopo particolare.")
        }
    }
    DashboardAction {
        Layout.fillWidth: true
        subtitle: "github.com/scozzadroid-cpu/Uboros-DJ"
        title: root.tr("Source code", "Codice sorgente")

        onClicked: Qt.openUrlExternally("https://github.com/scozzadroid-cpu/Uboros-DJ")
    }
    DashboardAction {
        Layout.fillWidth: true
        subtitle: "gnu.org"
        title: root.tr("The licence (GNU GPL, version 2)", "La licenza (GNU GPL, versione 2, in inglese)")

        onClicked: Qt.openUrlExternally("https://www.gnu.org/licenses/old-licenses/gpl-2.0.html")
    }

    SectionTitle {
        text: root.tr("Stem separation models", "Modelli per la separazione degli stem")
    }
    Card {
        PartList {
            model: root.models
        }
        Paragraph {
            color: Theme.textMutedColor
            font.pixelSize: Theme.fontSizeSmall
            // The notice of the MIT licence goes with every copy, in the original language
            text: "MIT License\n\nPermission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the \"Software\"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:\n\nThe above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.\n\nTHE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE."
        }
    }

    SectionTitle {
        text: root.tr("Software of others in the app", "Software di altri nell'app")
    }
    Card {
        PartList {
            model: root.parts
        }
        Paragraph {
            color: Theme.textMutedColor
            font.pixelSize: Theme.fontSizeSmall
            text: root.tr("The full texts of the licences are in the installation file of the app (assets/licenses) and in the source code. All product and company names are trademarks of their owners.", "I testi completi delle licenze sono nel file di installazione dell'app (assets/licenses) e nel codice sorgente. Tutti i nomi di prodotti e aziende sono marchi dei rispettivi proprietari.")
        }
    }
}
