<p align="center"><img src="docs/logo.png" alt="Ubøros DJ logo" width="160"></p>

# Ubøros DJ

Free, open-source DJ software that turns an Android phone and a DJ controller into a full setup, no laptop needed.
It's a fork of [Mixxx](https://mixxx.org) with a new touch interface and an Android MIDI backend.

**[Website and download](https://uroboros-web-nine.vercel.app)** · [Releases](../../releases) · [Report how it runs on your device](../../issues/new?template=device-report.yaml)

![A phone running Ubøros DJ on a two-deck DJ controller (3D render)](docs/flx4-hero.webp)

## What it does

- **Runs a real controller from the phone.** Developed and tested on a Pioneer DJ DDJ-FLX4: jogs, pads, lights, the lot. The other Mixxx mappings are included, but I haven't been able to try them all.
- **Stems, offline.** The phone splits a track into vocals, drums, and bass with melody. You mute, solo or mix them from the pads or the EQ knobs. Nothing is uploaded.
- **Reads rekordbox USB sticks.** Playlists, cues, hot cues, loops, beat grids and phrases. The files on the stick stay as they were.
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
| **Android** (arm64, phones and tablets) | [Version 1.18](../../releases/tag/v0.1-android). This is the main one: signed APK, checks for updates by itself. |
| **Linux** (Ubuntu 26.04 and 24.04), **Windows** and **macOS** (13 or later, Apple silicon and Intel) | [Version 1.18, early builds](../../releases/tag/v0.1-desktop). Same interface, installed next to Mixxx with their own library. They play ready-made stem files; splitting a track is Android only for now. The Mac app isn't signed by Apple: [how to open it the first time](https://uroboros-web-nine.vercel.app/install#macos). |

## Source

The code of the released Android version is in the branch [`feat/android-amidi`](../../tree/feat/android-amidi).
The Linux, Windows and macOS builds come from [`desktop-1.18`](../../tree/desktop-1.18).
`main` holds the documentation and an older snapshot. How to build it: [docs/BUILDING.md](docs/BUILDING.md).
What changed compared with Mixxx: [docs/IMPROVEMENTS.md](docs/IMPROVEMENTS.md). What comes next: [docs/ROADMAP.md](docs/ROADMAP.md).

## Help

The most useful thing you can do is try it and send a [short report](../../issues/new?template=device-report.yaml), even if everything works.
So far it has run on very few phones, and I'd like to know about yours: model, Android version, controller.

## Credits and license

Ubøros DJ stands on the work of the [Mixxx](https://github.com/mixxxdj/mixxx) developers. It isn't affiliated with them, or with any maker of DJ gear or software.
It's released under the **GNU GPL, version 2 or later** ([LICENSE](LICENSE), credits in [NOTICE.md](NOTICE.md)).
Some bundled parts are Apache-2.0, so the Android package as a whole is under GPLv3 terms.
