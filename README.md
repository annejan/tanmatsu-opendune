# OpenDUNE for Tanmatsu

Dune II (Westwood Studios, 1992) on the [Tanmatsu](https://tanmatsu.cloud)
and the Konsool, the ESP32-P4 badges of badge.team: the game's 320x200
picture, scaled up to the 800x480 panel, with the sound effects.

The engine is [OpenDUNE](https://github.com/OpenDUNE/OpenDUNE), an open
source re-creation of Dune II, as an unchanged git submodule. This
repository adds the badge's platform layer in `components/opendune/port/`.
The scaffold is from
[tanmatsu-redalert](https://github.com/annejan/tanmatsu-redalert).

Status: version 0.1.0, the first release. On the Tanmatsu the intro runs,
the menu works and the game plays with a USB mouse, with sound effects.
Not tested: the arrow keys as a cursor, save games, a full mission. There
is no music yet (see below).

## Game data

Bring your own: the app has no game data. Copy the PAK files of Dune II
version 1.07 to the folder `/opendune` on the SD card:

```
ATRE.PAK  DUNE.PAK  ENGLISH.PAK  FINALE.PAK  HARK.PAK  INTRO.PAK
INTROVOC.PAK  MENTAT.PAK  MERC.PAK  ORDOS.PAK  SCENARIO.PAK  SOUND.PAK
VOC.PAK
```

`FRENCH.PAK` and `GERMAN.PAK` go there too when your copy has them. Without
`DUNE.PAK` the app shows a message and waits for a key.

The game writes its settings and save games in `/opendune` too.

## Controls

| Control | In the game |
|---|---|
| USB mouse, in the USB-A port | The cursor and its two buttons |
| Left space | Left click |
| Right space | Right click |
| The keyboard | The keys of the DOS game (Esc, Enter, the letters) |
| Volume keys | Speaker volume |
| Power button | Back to the launcher |

## Music

There is no music in this release. Dune II's music files were written for
the Roland MT-32. The port has an OPL3 (AdLib) player, with
[ymfm](https://github.com/aaronsgiles/ymfm), that needs an instrument bank:
a Miles Sound System "Global Timbre Library" (an `.AD` file). No bank is in
the app. As an experiment, put one in `/opendune` as `music.ad`: the app
then plays the music with that bank's instruments, which are not the ones
the music was written for.

## Building

```
git submodule update --init --recursive
make build DEVICE=tanmatsu           # debug build: log in /opendune/log.txt
make build DEVICE=tanmatsu RELEASE=1 # release build
make install DEVICE=tanmatsu         # upload over badgelink
make run DEVICE=tanmatsu
```

A debug build can run without anyone at the badge: put `autorun.txt` in
`/opendune` on the card. The app renames it to `autorun-done.txt` before
the run, and goes back to the launcher when the time in it is up.

## Licence

| Part | Licence |
|---|---|
| OpenDUNE, the engine (`opendune/`) | GPL-2.0-only |
| The port (`components/opendune/port/`, `main/`, `components/usb_mouse/`) | GPL-2.0-or-later |
| ymfm, the OPL3 emulation (`components/opl/ymfm/`) | BSD-3-Clause |
| The display code and the OPL3 MIDI player | MIT |
| The SD log | BSD-2-Clause |
| badge_hid (`components/tpk_badge_hid/`) | MIT, and Unlicense or CC0-1.0 |
| ESP-IDF and its PPA driver (`components/esp_driver_ppa/`) | Apache-2.0 |
| The icons | CC0-1.0 |

The app as a whole is under the GPL version 2. See `LICENSE` and
`REUSE.toml`. Dune II is a trademark of its owners; this is not an official
product.

Install it from the Tanmatsu app repository (pull request
[Nicolai-Electronics/app-repository#322](https://github.com/Nicolai-Electronics/app-repository/pull/322),
OpenDUNE 0.1.2).
