# Credits and notices

Ubøros DJ is a derivative work of **Mixxx** (https://mixxx.org), licensed GPL-2.0-or-later, and builds on the Android/QML work of
its developers. All upstream copyright notices remain with their authors, as the GPL requires, and are kept in the source files.

Ubøros DJ is distributed under the GNU General Public License, version 2 or later, **without any warranty**: see [LICENSE](LICENSE).
Source code: https://github.com/scozzadroid-cpu/Uboros-DJ

## Stem separation models (Android)

The three models are converted to the MNN format. All three are under the MIT License.

| Model | From | Copyright |
| --- | --- | --- |
| HTDemucs (`htdemucs3.mnn`) | https://github.com/facebookresearch/demucs | © Meta Platforms, Inc. and affiliates |
| Spleeter, 4 stems (`spleeter4.mnn`) | https://github.com/deezer/spleeter | © 2019-present Deezer SA |
| SCNet small (`scnet_small.mnn`) | https://github.com/starrytong/SCNet | © 2024 starrytong |

## Third-party software

| Part | Licence |
| --- | --- |
| Qt 6 | LGPL-3.0 |
| Oboe, OpenSSL, Abseil, AndroidX, Kotlin standard library | Apache-2.0 |
| libaums | Apache-2.0 |
| MNN | Apache-2.0 |
| LLVM OpenMP runtime | Apache-2.0 WITH LLVM-exception |
| PortAudio | MIT |
| FFTW, Rubber Band, QM DSP, CAPS reverb, libmad, libid3tag | GPL-2.0-or-later |
| libKeyFinder | GPL-3.0-or-later |
| xwax (timecode decoder) | GPL-3.0 |
| FFmpeg, SoundTouch, TagLib, libsndfile, mpg123, Chromaprint, libusb, ReplayGain, fidlib, mp3guessenc | LGPL-2.1-or-later |
| LAME, libshout | LGPL-2.0-or-later |
| libdjinterop | LGPL-3.0-or-later |
| FLAC, Ogg, Vorbis, Opus, WavPack, libsamplerate, HIDAPI, QtKeychain, Protocol Buffers | BSD |
| libebur128, Kaitai Struct runtime, SPSCQueue, libdeflate, Guidelines Support Library | MIT |
| Lilv, Serd, Sord, Zix | ISC |
| SLEEF | BSL-1.0 |
| FDK AAC | Fraunhofer FDK AAC Codec Library licence |
| rekordbox file descriptions of crate-digger | EPL-1.0 |
| SQLite, libmodplug | public domain |
| Open Sans / Source Sans 3 / Ubuntu (fonts) | Apache-2.0 / OFL-1.1 / Ubuntu Font Licence 1.0 |

The same list is in the app ("About and licences"). The full texts and the copyright notices are in
[packaging/licenses](packaging/licenses), which is packed in the APK
(there also the libraries inside Qt), and in the folder of each part under `lib/`.

All product and company names mentioned anywhere in this project are trademarks of their respective owners and are used for identification only.
