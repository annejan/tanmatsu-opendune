# tanmatsu-OpenDUNE

Port of Dune II (Westwood, 1993) to the Tanmatsu badge, using OpenDUNE
(GPL-2.0, C89 + SDL2) as the engine.

## Questions for the human

- (none yet)

## Human's answers

- Engine confirmed: OpenDUNE. Badge plugged in + claimed (2026-12-10).
- Build 1 = eyes only (SD log, crash record, data-not-found screen,
  heartbeat). Confirmed "yes plz .. let's go".
- Game files NEVER committed, only sourcecode. Extra data downloads on
  human's machine (not in repo): Dune-II-Building-of-a-Dynasty DOS EN-FR-DE,
  DOS EN, DOS EN-ES-IT disc image, DOS EN ISO, Amiga EN — all in ~/Downloads.
  Current data/src/DUNE2 (freeware PAKs) is sufficient for OpenDUNE.

## Decisions

- Engine: OpenDUNE, pinned as submodule `opendune/` (upstream unmodified).
- Game data: `~/Downloads/dune-2-mr-abandonware.zip` → `data/src/DUNE2`
  (freeware release: DUNE.PAK, ENGLISH.PAK, SCENARIO.PAK, …). Data never
  committed; human owns it.
- Closest sibling port: tanmatsu-redalert (Vanilla Conquer, Westwood-era
  SDL2 engine). Scaffold taken from it: components/<engine>/ shim + port,
  main/ with crash log, sdlog, usb mouse.

## Badge protocol

- Badge plugged in + claimed (2026-12-10). No other session shares it yet.
- Never flash/erase over serial (`/dev/ttyACM*`): badgelink uploads only.
- Ask the human before every badgelink command.
- Build → `make install-sd` (uploads metadata + icons + bin to
  `/sd/apps/com.annejan.opendune`) → `make run` (badgelink start).

## Build list

- [x] Build 1 (eyes only): scaffold + SD log, crash record, data-not-found
  screen, heartbeat. Debug + release both compile (2026-12-10).
- [x] Build 1 playtest (2026-12-10): boots, screen as predicted, key returns
  to launcher, log.txt on SD has boot + data-found + fatal lines. Heartbeat
  line not yet seen (key pressed before the 10 s tick) — confirm next run.
- [ ] Build 2: engine sources (opendune/source.list non-SDL branches) behind
  shims; video 320×200 → panel, audio U8 22050 → ES8156, MT-32 via
  mt32mpu.c, cores 0/1 split. DUNE_DATA_DIR="/sd/opendune".
- [ ] Build 3+: input (touchscreen/keyboard → SDL-less input.c), music,
  network play, polish.

## Lessons for the skill

- `badgelink start <slug>` only finds apps registered in AppFS, not apps
  sitting in `/sd/apps/<slug>` on the SD card: a fresh install-sd app is
  invisible to `make run` until the player taps its launcher icon once, which
  copies the bin into AppFS. Source: this port, 2026-12-10 (badgelink.py
  start_app → badge StatusNotFound). Badge: no — host tooling behaviour.
  Target skill file: port-game (badge protocol section).
- badgelink's `install.sh` calls bare `python`; on systems with only
  `python3` it fails (line 10). Workaround: create the venv with
  `python3 -m venv .venv && .venv/bin/pip install -r requirements.txt`
  before first badgelink use. Source: badgelink/tools/install.sh:10.
  Badge: no. Target skill file: port-game (setup section).