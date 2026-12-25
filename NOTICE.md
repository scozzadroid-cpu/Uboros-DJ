# Credits and notices

Ubøros DJ is a derivative work of **Mixxx** (https://mixxx.org), licensed GPL-2.0-or-later, and builds on the Android/QML work of
its developers. All upstream copyright notices remain with their authors, as the GPL requires, and are kept in the source files.
Ubøros DJ comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law: see [LICENSE](LICENSE).

## Stem networks in the Android package

The networks are the original ones, converted for the phone (bass and melody in one part) and not trained again. All three are under the MIT License, whose text is at the end of this page.

| File in the app | From | Copyright |
|---|---|---|
| `htdemucs3.mnn` | [Demucs](https://github.com/facebookresearch/demucs) (htdemucs) | Copyright (c) Meta Platforms, Inc. and affiliates. |
| `spleeter4.mnn` | [Spleeter](https://github.com/deezer/spleeter) (4 stems) | Copyright (c) 2019-present, Deezer SA. |
| `scnet_small.mnn` | [SCNet](https://github.com/starrytong/SCNet) (small), with the weights published in [Music-Source-Separation-Training](https://github.com/ZFTurbo/Music-Source-Separation-Training) | Copyright (c) 2024 starrytong; Copyright (c) 2024 Roman Solovyev (ZFTurbo) |

## Libraries added for Android

| Library | Licence |
|---|---|
| [MNN](https://github.com/alibaba/MNN) (runs the networks) | Apache-2.0 |
| [Oboe](https://github.com/google/oboe) (sound) | Apache-2.0 |
| [libaums](https://github.com/magnusja/libaums) (USB sticks) | Apache-2.0 |
| AndroidX Core | Apache-2.0 |
| LLVM OpenMP and C++ runtimes | Apache-2.0 with LLVM exceptions |

## Libraries of Mixxx in the packages

| Library | Licence |
|---|---|
| [Qt 6](https://www.qt.io) | LGPL-3.0 / GPL |
| FFTW, Rubber Band, libmad, libid3tag | GPL-2.0-or-later |
| libkeyfinder | GPL-3.0-or-later |
| FFmpeg, SoundTouch, TagLib, libsndfile, mpg123, LAME, libshout, libusb, JACK, alsa-lib | LGPL |
| libdjinterop | LGPL-3.0-or-later |
| Chromaprint, libebur128, PortAudio, libdeflate | MIT |
| FLAC, Ogg, Vorbis, Opus, WavPack, libsamplerate, HIDAPI, Protocol Buffers, QtKeychain | BSD |
| Lilv, Serd, Sord, Zix | ISC |
| SLEEF | Boost Software License 1.0 |
| Abseil, OpenSSL | Apache-2.0 |
| FDK AAC | [its own licence](https://github.com/mstorsjo/fdk-aac/blob/master/NOTICE) |
| SQLite, libmodplug | public domain |
| Open Sans, Source Sans 3, Ubuntu (fonts) | Apache-2.0, SIL OFL 1.1, Ubuntu Font Licence 1.0 (texts in `res/fonts`) |

The sources of these libraries are the ones packaged by the [Mixxx project](https://github.com/mixxxdj/vcpkg); the one we change is PortAudio, with the patch in [`tools/uboros/portaudio-oboe`](tools/uboros/portaudio-oboe).
Because of the GPL-3.0 and Apache-2.0 parts, the Android package as a whole is under GPLv3 terms.

All product and company names mentioned anywhere in this project are trademarks of their respective owners and are used for identification only.

## MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
