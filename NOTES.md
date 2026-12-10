# tanmatsu-OpenDUNE

Port of Dune II (Westwood, 1993) to the Tanmatsu badge, using OpenDUNE
(GPL-2.0, C89 + SDL2) as the engine.

## Human's answers

- (pending opening message)

## Decisions

- Engine: OpenDUNE, pinned as submodule `opendune/` (upstream unmodified).
- Game data: `~/Downloads/dune-2-mr-abandonware.zip` → `data/src/DUNE2`
  (freeware release: DUNE.PAK, ENGLISH.PAK, SCENARIO.PAK, …). Data never
  committed; human owns it.
- Closest sibling port: tanmatsu-redalert (Vanilla Conquer, Westwood-era
  SDL2 engine). Scaffold taken from it: components/<engine>/ shim + port,
  main/ with crash log, sdlog, usb mouse.

## Badge protocol

- (pending: who shares the badge?)

## Build list

- (pending)

## Lessons for the skill

- (pending)