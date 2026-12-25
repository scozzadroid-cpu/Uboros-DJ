<p align="center"><img src="docs/logo.png" alt="Ubøros DJ logo" width="160"></p>

# Ubøros DJ

Free, open-source DJ software that turns an Android phone and a DJ controller into a full setup, no laptop needed.
It's a fork of [Mixxx](https://mixxx.org), which has an experimental Android build of its own. What this fork adds: an interface made for the phone, native MIDI, stems on the device and rekordbox sticks without root.

**[Website and download](https://uroboros-web-nine.vercel.app)** · [Releases](../../releases) · [Report how it runs on your device](../../issues/new?template=device-report.yaml)

![A phone running Ubøros DJ on a two-deck DJ controller (3D render)](docs/flx4-hero.webp)

## What it does

- **Runs a real controller from the phone.** Developed and tested on a Pioneer DJ DDJ-FLX4: jogs, pads, lights, the lot. The other Mixxx mappings are included, but I haven't been able to try them all.
- **Stems, offline.** The phone splits a track into vocals, drums, and bass with melody. You mute, solo or mix them from the pads or the EQ knobs. Nothing is uploaded.
- **Reads rekordbox USB sticks.** Playlists, cues, hot cues, loops, beat grids and phrases. The rekordbox files are never changed: the app keeps its analysis, and the stems it makes, in its own `MIXXX` folder on the stick. The stems never take the last GB, and a switch in the Dashboard ("Keep the stems next to the track") turns them off there.
- **Key Sync.** Moves a track to the nearest key that fits the other one, then checks it on the audio.
- **Four interfaces** with the same functions: pick the look you're used to.
- **Records your set** to MP3 at 320 kbps.

No account, no subscription, no ads.

![Two decks and the library on a phone](docs/screenshots/android-uboros.webp)

![The Stage interface on a phone](docs/screenshots/android-stage.webp)

![Two decks, mixer and library on Ubuntu](docs/screenshots/linux.webp)

## Download

| System | State |
|---|---|
| **Android 14 or later**, 64-bit ARM (arm64), phones and tablets | [Version 1.18](../../releases/tag/v0.1-android). This is the main one: signed APK, checks for updates by itself. |
| **Linux** (Ubuntu 26.04 and 24.04), **Windows** and **macOS** (13 or later, Apple silicon and Intel) | [Version 1.18, early builds](../../releases/tag/v0.1-desktop). Same interface, installed next to Mixxx with their own library. They play ready-made stem files; splitting a track is Android only for now. Tried so far only on virtual machines (macOS 15 for the Mac ones), never with a real sound card or a controller. The Mac app isn't signed by Apple: [how to open it the first time](https://uroboros-web-nine.vercel.app/install#macos). |

## Source

The code of the released Android version is in the branch [`feat/android-amidi`](../../tree/feat/android-amidi); 1.18 is commit [`3e535767d9`](../../commit/3e535767d9).
The Linux, Windows and macOS builds come from [`desktop-1.18`](../../tree/desktop-1.18).
`main` holds the documentation, the build scripts and an older snapshot. How to build it: [docs/BUILDING.md](docs/BUILDING.md).
What changed compared with Mixxx: [docs/IMPROVEMENTS.md](docs/IMPROVEMENTS.md). What is still missing: [docs/ROADMAP.md](docs/ROADMAP.md).

## Help

The most useful thing you can do is try it and send a [short report](../../issues/new?template=device-report.yaml), even if everything works.
So far it has run on very few phones (it's developed on a POCO F4 GT with Android 16), and I'd like to know about yours: model, Android version, controller.

## Credits and license

Ubøros DJ stands on the work of the [Mixxx](https://github.com/mixxxdj/mixxx) developers. It isn't affiliated with them, or with any maker of DJ gear or software.
It's released under the **GNU GPL, version 2 or later** ([LICENSE](LICENSE), credits in [NOTICE.md](NOTICE.md)).
Some bundled parts are Apache-2.0, so the Android package as a whole is under GPLv3 terms.
