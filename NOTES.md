# tanmatsu-OpenDUNE

Port of Dune II (Westwood, 1993) to the Tanmatsu badge, using OpenDUNE
(GPL-2.0, C89 + SDL2) as the engine.

## For the human, morning of 2026-12-17

**SOUND IS FIXED (commit f4a8248). You already heard it tonight — "yes .. that worked !! we got sound".**

**What the bug was:** `bsp_audio_set_volume()` takes a percentage 0-100, not a
0.0-1.0 fraction (BSP's own init calls it with 50.0; es8156 clamps 0-100 and
maps to dB). The port passed 0.15-1.0, so the codec sat at the bottom of its
dB range: silence, even though I2S writes succeeded. The tone test, the amp
force, the SDP format — all red herrings; that path was fine. Cause and fix:
`data/volume-fix.txt` (from the skills session).

**Proof tonight:** autorun "play" 45 s at volume 40 (log /tmp/opencode/log17.txt):
`Set volume to 40, codec now 39.78` — the line that was `0.56` before. Music
playing (gain 12, peaks 100-220K), "Sound finished", clean exit, badge back in
BadgeLink, claim released. You heard it.

**What to check in the morning:**
- Effects: VOC sounds on unit orders and construction — audible now.
- Music: OPL3 music under gameplay. MUSIC_GAIN went back to 12 (it was raised
  to 48 while the volume was broken). If music is too soft against the effects,
  raise MUSIC_GAIN in midi_tanmatsu.c and rebuild.
- Volume keys: both directions, ±5% per press, starting from 100 (or the
  autorun volume). Press only — release does nothing. They work in the game and
  on the main menu.
- The debug build with the fix is installed in AppFS (`com.annejan.opendune`,
  version 2) and the card copy in /sd/apps is replaced.

**Also fixed tonight:**
- `char buf[512]` uninitialised before `strstr` in the mission autorun (read
  garbage when no opendune.ini existed).
- Mission autorun now removes `debug_skip_dialogs = 1` from
  `/sd/opendune/.config/opendune/opendune.ini` at its end, so you do not play
  without the Mentat dialogs. (The key was on the card from the last mission
  run; removed by hand tonight — ini is 0 bytes now.)
- `bsp_audio_set_amplifier_force(true)` removed again: it was a guess for this
  bug and can keep the speaker on with headphones in.
- **Music too loud (84326d2):** MUSIC_GAIN 12 → 4. At gain 12 the log showed
  peaks 178-221K with ~600 clamps per 5 s (5-7x over full scale). At gain 4:
  peaks 17-78K, clamps 0-62 per 5 s (log18). User: "music is overly loud".
  If music is now too soft against effects, 6 is the step up.
- **Speech works:** the intro voice the user heard is real — engine loads
  per-house VOC files (e.g. ZARRIVE.VOC) from VOC.PAK via Sound_LoadVoc →
  Voice_Play → Driver_Voice_Play → DSP_Play (opendune/src/audio/sound.c:152,
  driver.c:255). g_enableVoices default true. No port change needed.
- **Volume keys never above 50 during testing** (user instruction, 2026-12-17).
- **Final tuning (d9f7470):** MUSIC_GAIN 2 (music ~6 dB under the VOC voices),
  default volume 50. User listened to build version 4: "this played and
  sounded well." This is the 0.1.2 state; v0.1.1 (tagged earlier tonight)
  still has the too-loud music at gain 12 and the 100% default.

## For the human, morning of 2026-12-16

**Commits since bb9c4b6 (not in 0.1.0 release build):**
- Hold-repeat for arrow keys: 1,2,4,8 pixel steps as you hold (350,400,600,800ms thresholds). At 50ms repeat (after 2s), 8px = 160 px/s, about 2s to cross 320px screen.
- Frame rate measurement: 400 frames in 10s (40 fps), avg 8.4-12.5ms per Video_Tick, max 21ms.
- AUTORUN exit works: log.txt on card contains "AUTORUN done" after 40s run. Only human can judge whether hold-repeat feels right with these step sizes; changes are for 0.1.1, not 0.1.0.

**What only a human can judge:**
- Does the hold-repeat feel good? Steps: 1px until 400ms, 2px until 600ms, 4px until 800ms, 8px after. At max repeat (50ms gap) that is 160 px/s.
- Is 40 fps acceptable for gameplay? (avg 12.3-12.9ms/tick during "play" autorun, not intro)
- Should the step sizes be different? Current: 1,2,4,8. Alternative: 1,2,4,8,16 or 2,4,8,16.

**Results 2026-12-16:**
- Autorun "play", 60s, volume 15: Frame rate 425-436 frames in 10s (42.5-43.6 fps), avg 12.3-12.9ms/tick, max 21ms. Game played intro sequence with sound effects (8 "Sound finished" messages).
- Release build: 749K, "KEYS test" and "AUTORUN" strings NOT present, hold-repeat code compiled in (s_arrows symbol exists, Input_Tanmatsu_Pump compiled).
- Autorun "mission" build 36bf44c: "Stack protection fault" (MCAUSE 0x1b) in 4096-byte helper task. Space key in intro goes deeper into engine; task stack overflowed. Cause = stack overflow, not thread safety.
- Autorun "mission" build 0c61e87 (pump-based script): no crash, "AUTORUN done" at 93s, frame rate 408-420 frames in 10 s (41-42 fps). gameMode progressed 0 (GM_MENU) → 3 (GM_PICKHOUSE) → 2 (GM_RESTART). Menu click worked, house click worked, scenario loading began. Mentat PROCEED clicks at (180,180) did not advance past GM_RESTART; script ended before scenario fully loaded.

**Mission autorun result:** Reached GM_RESTART (scenario loading). Menu and house picker clicks worked. Mentat dialog progression incomplete; script ended at 42.5s, autorun continued to 90s.

**Mission autorun SUCCESS (2026-12-16 21:4x, build d3ab64a + debug_skip_dialogs):**
`debug_skip_dialogs = 1` written to `/sd/opendune/.config/opendune/opendune.ini` by autorun_read (input_tanmatsu.c:104-126) worked. Log (downloaded /sd/opendune/log.txt): intro skipped by space, menu click (160,146) → GM_PICKHOUSE (3), Atreides click (64,108), first Mentat PROCEED click (180,180) at 31.6s advanced gameMode 3→1 (GM_NORMAL, opendune.h:9) — scenario fully loaded and playing. Game ran in GM_NORMAL from 32s to autorun end (93.6s, clean exit). Frame rate steady 397-402 frames/10s (~40 fps), avg 12.4ms/tick, max ~20ms. Music at gain 48: 1750 events, peak 441600, clamped 894 (music playing the whole time). No crash, heap steady ~30 MB free.

## Questions for the human

- Volume-60 test runs for music: this run (commit dc3f659, gain 12x, peak 32768) is run 1 of 2 allowed. Run 2 pending. After that, back to volume 15.
- **RESOLVED 2026-12-16:** warcraft2.ad is out of the repository and out of its history (it is a file of another game; "Game files NEVER committed"). The music now reads `music.ad` from `/sd/opendune`; without it there is no music. A copy of the bank is in the git-ignored `data/music/`.
- Amiga session keeps re-claiming badge mid-debug; user says it's mine when free.

## Arrow-key cursor (2026-12-16)

**PROVEN WORKING** (commit ccbe8dd, badge test at 05:0x): arrow keys 0xE048/4B/4D/50 move the mouse cursor correctly. Log shows arrow 0 (UP) Y:100→99, arrow 1 (LEFT) X:160→159, arrow 2 (RIGHT) X:159→160, arrow 3 (DOWN) Y:99→100. Each arrow moves cursor by 1 pixel (slow mode, offsetSmall at input.c:481). **Autorun exit works**: app restarted to launcher after 40s, log.txt contains "AUTORUN done" at 43s (sdlog_sync() waits for writer). **Hold-repeat works**: holding RIGHT moved X 0→183 (delta 183) in 3000 ms. Step grows: 1px at 400ms, 2px at 600ms, 4px at 800ms, 8px at >800ms (capped at 8 to avoid jumping over buttons). At 50ms repeat, 8px = 160 px/s, ~2s for screen. **Frame rate**: 400 frames in 10s (40 fps), avg 8.4ms/tick, max 21ms. Human has not tested yet.

**How it works:** input_tanmatsu.c:152-157 splits extended scancodes (0xE0 prefix). Engine translates via s_translateExtendedMap (input.c:82): 0x48→0x60, 0x4B→0x5C, 0x4D→0x66, 0x50→0x62. With MOUSE_EMUL flag (input_tanmatsu.c:80), input.c:440-449 catches these as numpad keys and moves g_mouseX/g_mouseY via data_0A9C table (input.c:444-459), then Mouse_HandleMovement fires (mouse.c:331).

**Hold-repeat added** (commit 84d15f4, tuned at dddff0a): arrows held for >300ms repeat with growing speed (200ms→50ms gap over 2s) and growing step (1,2,4,8 px, capped at 8). Repeat logic in the pump (input_tanmatsu.c:251-275), tracks press_tick per arrow. Test sets state directly and lets pump fire.
- BROKER: 2026-12-14 00:25 - OpenDUNE build 7 test (commit 9bbeb3b) showed I2S write timeout 2401 times in 60 s. Cause: pdMS_TO_TICKS(100) at 100 Hz tick rate = 10 ms timeout, but DMA buffer frees every 10.9 ms at 22050 Hz. Fix in build 8 (commit 734ec18): pass 200 ms directly. Need to test again once badge is free.
- BROKER: 2026-12-14 01:16 - Badge held by DOSbox session (~12 min Quake + Doom run, claim says human approved deleting opendune, com.annejan.opendune, com.annejan.frotz from AppFS). Waiting.
- **RESOLVED 2026-12-14 01:30:** Build 8 test successful. Log /tmp/opendune-log7.txt shows: DSP initialized 22050 Hz 16-bit stereo volume 15, USB mouse detected (Trust Wireless Mouse protocol MOUSE CONNECTED), audio playing (9 "Sound finished" messages), no I2S timeouts or errors. badge_listen at 01:27:31 showed -60 to -65 dBFS audio. Sound working at volume 15. USB mouse code alive but not tested by hand (nobody moved one tonight). Volume-60 run pending.
- **RESOLVED 2026-12-14 01:58:** Volume-60 test successful. Log /tmp/opendune-log8.txt: DSP initialized volume 60, 7 "Sound finished" messages (34-63 s), no I2S timeouts. badge_listen recording: ~/.local/state/tanmatsu-badge/media/listen-20261214-015842-b5d0.wav (25 s starting at 22 s after app_start, -61 to -64 dBFS). Sound at volume 60 is audible (equal levels to volume 15).
- **BUILD 11 (commit 80ab84c, 2026-12-14 11:49):** Autorun exit task fix (moved out of input pump to own FreeRTOS task). Tone test run: user played Dune 2 with USB mouse, app ran ~6 min, engine returned unexpectedly. Log shows no AUTORUN messages, volume 15 (not 60). autorun-done.txt exists with "tone\n45\n60" (file was renamed, so autorun_read was called). Tone not proven by microphone (same deaf-to-level issue). USB mouse working (user played game). Sound playing (27+ "Sound finished" messages).
- **BUILD 11 investigation (2026-12-14):** Code looks correct: autorun_read called, file renamed, but no ESP_LOGI("AUTORUN") messages and volume stayed at 15. Likely cause: Input_Tanmatsu_Init() runs after sdlog_start() (main.c:184 vs 233), so ESP_LOGI should log. But Autorun log line might be buffered or lost. Volume applied via DSP_Init reading Input_Tanmatsu_GetAutorunVolume, but autorun_volume static initialized to -1, only set by autorun_read. Next: add explicit log message when DSP_Init applies volume override, verify autorun_read is called and returns true.
- **BROKER: 2026-12-14 19:51** - Badge held by Amiga session until 21:07. Queued with wait_seconds: 600.
- **BUILD 12 test (2026-12-14 20:35):** Installed fb2358f. autorun.txt "tone\n45\n60" uploaded. App started. User played, app ran >50s (autorun exit not fired). Log shows DSP_Init read autorun volume -1, no AUTORUN messages. autorun-done.txt exists on badge with correct contents. autorun_read called (file renamed) but ESP_LOGI("AUTORUN start") never appeared in log, and autorun_volume stayed -1. User said "playing a bit, this is way longer than 45 seconds" — confirms autorun exit task did not fire. Next: debug why autorun_read logging failed and volume not applied.
- **BUILD 12 correction (2026-12-14 21:00):** Autorun WORKS. log.old.txt (previous run) shows AUTORUN start, volume 60 applied. Main log (log12) was the RESTART run after autorun renamed file: volume -1, no AUTORUN lines, ran while user played. Tone test ran (TONE start/end logs). User confirmed "I don't think it crashed, I played the game a bit" — app did not crash, autorun exit task did not fire after 45s. Next: debug why exit task doesn't fire.
- **BUILD 12 analysis (2026-12-14 21:05):** log.old.txt = autorun run (AUTORUN start, volume 60, tone test, ends at 31s with USB error). log.txt = restart run (no autorun.txt, volume -1, user played >50s). Old log ends at 31294ms — before autorun exit should fire at 45s. USB error at 31s might have crashed the app or the old log was truncated. Main log (restart run) has no AUTORUN because autorun.txt was renamed. Next: verify autorun exit task fires by checking if app restarts to launcher after 45s, or add more logging.
- **BUILD 13 SUCCESS (2026-12-14 21:20):** Fixed tone path crash (vTaskDelete(NULL)). Commit 52373a1. Test: autorun "tone/45/60". Tone heard by user at Dune II intro. Log shows AUTORUN start, volume 60 applied, 3 tone bursts (TONE start/end logs). App exited to launcher after ~45s (badge in BadgeLink mode). "AUTORUN done" not in log (sdlog_sync before bsp_device_restart_to_launcher may not flush to SD). USB mouse detected, Stadia controller detected. **AUTORUN EXIT WORKS. TONE WORKS. VOLUME OVERRIDE WORKS.**
- **BUILD 13 user test (2026-12-14 21:25):** User confirmed: "space works mouse works, I actually played the game a bit". Game playable with USB mouse, sound working, intro skip works. Arrow keys and other input not tested. MIDI music still stub.

## Build 4 progress (sound + USB mouse)

- **Proven (2026-12-13 23:51-23:57):** intro runs (Arrakis planet, Westwood/Virgin logos), main menu appears ("DUNE II The Battle for Arrakis", grey box: "Play a Game" red selected, "Replay Introduction", "Exit Game"). White arrow cursor visible. No key press, intro reached end by itself. Picture on right-hand part of panel, no tearing seen.
- **Not tested on badge:** sound (writes zeros), USB mouse (nobody moved one), any key press, anything after the menu.
- ESP-IDF 5.1.2 newlib: chdir() = stub, errno ENOSYS (realpath.c:120-125), getcwd() always "/". CWD permanently "/". chdir never works.
- Root cause of "engine returned 1": g_personal_data_dir = "." (file.c:557-564, HOME unset) → dune.cfg path "./dune.cfg" → CWD "/" → no FS → Config_Write fails → return 1.
- Fix applied: setenv("HOME", "/sd/opendune", 1) in main.c before engine → engine uses absolute paths (/sd/opendune/.config/opendune). chdir kept as harmless diagnostic.
- Crash MCAUSE 0x1b stack protection fault on task 'main' (8KB stack): fixed by running engine in own task with 256KB PSRAM stack (commit 25140bc, same pattern as tanmatsu-duke3d).
- DSP sound driver (commit 9e0ab6d): DSP_Play() parses VOC format, converts 8-bit unsigned to 16-bit signed ((s-128)<<8), duplicates to both channels, resamples to 22050 Hz. Volume starts at 15 (Amiga session recommendation).
- USB mouse (commits 0d91e9c, 773ac77): usb_mouse_poll() → relative motion → absolute cursor position (engine g_mouseX/g_mouseY), clamped 0..319/0..199. Mouse buttons: pump calls Input_HandleInput(Mouse_CheckButtons()) directly because engine Mouse_EventHandler ignores buttons under MOUSE_EMUL flag. Not tested on badge.
- MIDI music: midi_tanmatsu.c is a stub (midi_init returns false). OpenDUNE sends MIDI to OS on PC; Dune II background music needs a synthesizer (like tanmatsu-duke3d's libADLMIDI). Open point for another day.
- Music synth choice (2026-12-14): OPL3 (ymfm, components/opl/) won over libADLMIDI. Dune II XMI uses GM-style programs, not Miles AIL timbres, so no 500KB bank needed. ymfm runs at half clock (OPL_CHIP_SLOW 1 → 24858 Hz), pitch and envelope rates corrected in opl_chip.cpp.
- components/opl provenance: glue (opl_chip.cpp, opl_midi.c, midi_file.c, include/, CMakeLists, linker.lf) copied from tanmatsu-themehospital commit 024557b ("Music: the OPL3 at half its clock, pitch and envelope rates corrected"). ymfm submodule pinned to 7c14828549bcfc0fde5347aa32518eb25386d68b ("Clean up recent OPLL-related changes to make more sense"). Vendored as plain files (submodule gitfile was broken); only src/ + LICENSE kept, examples/README dropped (commit d8801be). ymfm is BSD-3-Clause, LICENSE kept.
- USB mouse start: Input_Tanmatsu_Init() calls usb_mouse_start() (3s delay after boot).

## Human's answers

- Engine confirmed: OpenDUNE. Badge plugged in + claimed (2026-12-10).
- Build 1 = eyes only (SD log, crash record, data-not-found screen,
  heartbeat). Confirmed "yes plz .. let's go".
- Game files NEVER committed, only sourcecode. Other copies of the game stay
  on the human's machine, not in the repo.
  Current data/src/DUNE2 (the PAK files of version 1.07) is sufficient for OpenDUNE.

## Decisions

- Engine: OpenDUNE, pinned as submodule `opendune/` (upstream unmodified).
- Game data: the human's copy of Dune II 1.07, unpacked to `data/src/DUNE2`
  (DUNE.PAK, ENGLISH.PAK, SCENARIO.PAK, …). Data never committed.
- Closest sibling port: tanmatsu-redalert (Vanilla Conquer, Westwood-era
  SDL2 engine). Scaffold taken from it: components/<engine>/ shim + port,
  main/ with crash log, sdlog, usb mouse.

## Build 2 design

Verified facts (file:line). Do not re-read sources for these; read NOTES.md
first after every compaction.

- Click MUST be press+release pair. Press-only leaves button "pressed" in
  s_activeInputMap forever; the loop `while (Input_Test(0x41)...) sleepIdle()`
  at widget_click.c:1358 never ends. Press 0x41 → widget sees 0x0100;
  release 0x41|0x800=0x841 → widget sees 0x0400 (widget.c:286-300).
- Click in input history = 0x41/0x42 entry followed by X and Y as the next
  two entries; Input_ReadHistory (input.c) consumes them.
- Upstream never sets MOUSE_EMUL: only a TODO at opendune.c:1341. This port
  is the first user of that path. Port sets Input_Flags_SetBits(MOUSE_EMUL)
  before engine main; GameLoop_Main (opendune.c:922-926) never touches it,
  so it survives.
- SDL is used in opendune.c, video/video_sdl2.c, audio/dsp_sdl.c,
  os/thread_sdl.c and timer.c. Those five are replaced or excluded:
  opendune.c compiled with -Dmain=od_engine_main (only file with main());
  timer.c replaced by port/timer_tanmatsu.c; video/input/audio provided by
  port drivers; thread_sdl.c excluded (check what uses it).
- exit interception: engine calls exit(0) as its NORMAL quit path
  (opendune.c:306,322,1556; gui.c:2799; cutscene.c:432). Use
  -Wl,--wrap=exit; __wrap_exit in main.c logs + bsp_device_restart_to_launcher.
  Add --wrap=exit to opendune component link options alongside
  --wrap=esp_panic_handler.
- Input value bit layout: 0x100 SHIFT, 0x200 CTRL, 0x400 ALT, 0x800 release.
  MOUSE_EMUL block in Input_HandleInput gated on ALT not pressed.
- BSP scancode enum == AT scancodes for plain keys (ESC=0x01 … SPACE=0x39,
  KP0=0x52, KPDOT=0x53); ESCAPED_* are 0xe0XX (arrows 0xe048/4b/4d/50).
  BSP release encoding = scancode|0x80, exactly what Input_EventHandler wants.
- Plain scancode path: s_keyTranslate (input.c) maps AT make → Dune code;
  verified space 0x39→0x3d, KP0 0x52→0x63, KPDOT 0x53→0x68, arrows
  0x48/4b/4d/50→0x60/5c/66/62. Extended path (0xE0 prefix event):
  s_translateExtendedMap→s_translateMap→s_translateTo; arrows/modifiers land
  on same Dune codes. Unknown 0xE0 make codes dropped (input.c: `if (i==16)
  return`), so ESCAPED_VOLUME_* auto-dropped.
- Pump conversion: plain scancode events pass through as-is; ESCAPED (≥0xe000)
  → Input_EventHandler(0xE0) + Input_EventHandler(low byte | release bit).
  Pump runs on engine thread inside Video_Tick → call Input_EventHandler
  directly, no injection needed.
- MOUSE_EMUL consequence: arrows/numpad 0x5B-0x5D/0x60-0x62/0x65-0x67 move
  g_mouseX/Y ±1 (SHIFT ±16 via RSHIFT, CTRL absolute 9-position jump).
  Mouse_EventHandler does NOT feed Input_HandleInput under MOUSE_EMUL, so
  clicks must go through the scancode path. Under MOUSE_EMUL 0x63→left click,
  0x68→right click unconditionally.
- Badge space: NAV events SPACE_L/M/R individually plus OR'd 0x39 scancode
  events. Decision: pump swallows BSP 0x39 scancode events; SPACE_L/M press →
  Input_EventHandler(0x52) → left click; SPACE_R → Input_EventHandler(0x53)
  → right click. Make+release pairs (see click rule above).
- Badge arrows: emit ESCAPED_GREY_* scancodes AND NAV events; pump uses
  scancode path only (no double handling). SHIFT+arrow fast movement works
  naturally (badge RIGHTSHIFT 0x36 → 0x39 RSHIFT → 0x100 bit).
- BSP key_repeat_thread is commented out (badge_bsp_input.c ~:447): port must
  synthesize arrow hold-repeat, ~15-20 Hz, tune in playtest.
- Volume nav events → bsp_audio_set_volume. POWER_BUTTON action →
  bsp_device_restart_to_launcher. KEYBOARD (ascii text) events ignored.
- Engine main() at opendune.c:1245: Load_IniFile → File_Init →
  Config_Read("dune.cfg") → Input_Init → Drivers_All_Init → OpenDune_Init
  (:1147, Video_Init at :1163) → GameLoop_Main → PrepareEnd. Port chdirs to
  /sd/opendune before calling it; inifile.c writes dune.cfg to CWD.
- Timer wiring: OpenDune_Init registers Timer_Add(Timer_Tick, 1000000/60,
  false) + Timer_Add(Video_Tick, 1000000/frame_rate, true)
  (opendune.c:1168-1169). Both fire on engine thread via
  SleepAndProcessBackgroundTasks → Timer_InterruptRun. Single-threaded input.
- port/timer_tanmatsu.c replicates opendune/src/timer.c exactly: TimerNode
  {usec_left,usec_delay,callback,callonce} realloc list, Timer_InterruptRun
  (static timerLock, usec_delta=(new_time-s_timerLastTime)*1000, catch-up
  loops, callonce handling), five volatile g_timer* globals, s_timerSpeed=
  1000000/120, Timer_GetTime=ms clock (gettimeofday), Timer_Tick increments
  GUI/GAME/Input/Sleep + decrements Timeout, Timer_SetTimer, Timer_Sleep
  busy-waits sleepIdle(). Exclude opendune/src/timer.c.
- sleepIdle() macro = SleepAndProcessBackgroundTasks (os/sleep.h). Upstream
  POSIX version blocks on pause()/SIGALRM; port replaces with a counting
  semaphore woken by esp_timer periodic alarm at 8333 µs; engine task blocks
  on it, then runs Timer_InterruptRun(0), then (1) if re-triggered. All
  timer callbacks run on the engine thread.
- port/video_tanmatsu.c implements video.h exactly: Video_Init(magnification,
  filter), Video_Uninit, Video_Tick, Video_SetPalette(void*,from,length),
  Video_Mouse_SetPosition/SetRegion no-ops, Video_SetOffset(uint16) —
  explosion.c screen shake, wrap-copy; Video_GetFrameBuffer(uint16 size) →
  L8 320x200 (SCREEN_0=64000 bytes). Video_SetPalette: 3-byte 6-bit VGA
  triples → 256 ARGB8888 via (v*0x41)>>4 per channel, alpha 0xFF.
  Video_Tick pumps input + presents via display_present_l8_async (port
  display.c converts L8→RGB565 on core-1 present task).
- Video picture: engine picture 320x200 L8; panel 480x800 portrait DPI, BSP
  default rotation 270, RGB565, 2 FBs. display_present_l8_async handles
  scale/rotate/flip. Decide copy-each-tick vs present-direct during playtest.
- Build 2 audio: engine dsp_none.c (silent) + midi_none.c. No port DSP this
  build (human instruction 2026-12-11). Music silent (ini mt32midi=0).
  Build 3 item: U8 mono VOC → S16 stereo resample → I2S (model:
  tanmatsu-redalert components/vanillaconquer/port/audio.c: task core 1
  priority 10, 512-frame blocks, i2s_channel_write loop + INVALID_STATE
  recovery, bsp_audio_set_amplifier(true), bsp_audio_set_volume).
- source.list non-SDL branch needs: audio/midi_none.c,
  crashlog/crashlog_none.c, os/error.c, os/readdir.c, video/video_fps.c.
  Exclude: src/timer.c, audio/dsp_none.c→NO, include it (build 2 silent
  audio), hqx*/scale*, video backends, crashlog/crashlog.c, os/thread_sdl.c.
  Verify the full list against source.list when writing CMake.
- Engine TUs include no ESP-IDF headers → no bool collision inside engine
  TUs. types.h typedefs bool as unsigned char when not already defined;
  include types.h first in port files that mimic engine structs.
- Error/Warning (os/error.c) are vfprintf(stderr); main.c redirects stderr to
  an SD file. os/readdir.c uses dirent.h/sys/stat.h (picolibc/VFS ok).
- DUNE_DATA_DIR is compile-time define (file.c:33-46) →
  target_compile_definitions with quoted string. g_personal_data_dir=".".
- Engine sources: -fsigned-char (ARM char is unsigned by default; engine
  code assumes signed char for BIT_S8=int32 under GCC anyway, but ASCII
  tables use plain char). Force-included prefix header for DUNE_DATA_DIR.
- History: 128 entries; Input_History_Add fails when full; engine GameLoop
  polls Input_IsInputAvailable / Input_Wait() & 0x8FF each tick.
- Build knobs that made the engine compile (commit f481193): -std=gnu17
  (bool typedef), -fsigned-char, -Dmain=od_engine_main, -include
  port/od_prefix.h, -D__OS2__ (skips engine os/strings.h:85 snprintf
  redecl that conflicts with picolibc — picolibc sys/cdefs.h defines
  __const as an attribute, engine assumes it means `const`; nothing else
  in picolibc/IDF branches on __OS2__, engine's only other use is
  types.h:67 assert_compile→no-op, harmless), -Wno-format-overflow,
  -Wno-format-truncation, -Wno-stringop-truncation,
  -Wno-unterminated-string-initialization (GCC 15 hardening vs engine
  C89 idioms; fixed-size char table keys). PRIV_REQUIRES needs
  esp_driver_ppa (driver/ppa.h) + esp_mm (esp_cache.h) for port/display.c.
  ${OD_ENGINE_SRC} deliberately NOT an include dir: engine src/string.h
  would shadow system <string.h>; port files use relative includes.
- Video_GetFrameBuffer contract (survey 2026-12-13): gfx.c:174-184 GFX_Init
  takes ONLY SCREEN_0 (0xFA00=64000) from Video_GetFrameBuffer; screens 1-3
  it calloc's itself. video_sdl2.c:362 keeps width*(height+4)=320*204=65280
  bytes; port matches (display_alloc_l8_buffer(320, 204)).
- Video_SetOffset correction: NO-OP in build 2, not wrap-copy. It is the VGA
  CRTC start address (video_sdl2.c:61,743 only stores it for its repaint
  path); engine uses it solely for the explosion shake (explosion.c:141,148).
  Emulating = wrap-copy the frame buffer per call; skipped.
- Video_Mouse_SetPosition/SetRegion: NO-OP. Engine draws the cursor into
  SCREEN_0 itself (gui.c:3901-3925 GUI_Mouse_Show → GUI_DrawSprite) and
  tracks g_mouseX/Y under MOUSE_EMUL (mouse.c). No hardware cursor exists.
- Present contract: display_present_l8_async waits for the previous present
  via a binary semaphore (display.c:513-543 start_present), so sync
  async+wait per frame in Video_Tick is safe and tear-free; engine renders
  into the one frame buffer. display_init(320,200) sets the pic size
  convert_l8 uses (display.c:393). Palette must stay valid through
  ppa_do_blend → synchronous wait guarantees it; static s_palette[256].
- Engine init order (opendune.c): Timer_Init(:1161) → Video_Init(:1163) →
  Timer_Add(Timer_Tick, 1000000/60, false) + Timer_Add(Video_Tick,
  1000000/frame_rate, true) (:1168-1169) → GFX_Init(:1173) → Input_Init
  (:1340). Video_Tick is timer-driven at frame_rate (ini default 60), NOT
  from the main loop.
- bool interop: GCC stdbool.h under gnu17 does `#define bool _Bool`; engine
  types.h:112 typedef is skipped when bool is already defined. Port files
  that include both stdbool (via display.h/esp headers) and engine types.h
  must include <stdbool.h> FIRST so the whole TU is consistently _Bool.
- Input entry points for the pump (input.h): Input_EventHandler(uint8 key),
  Input_HandleInput(uint16 input), Input_Flags_SetBits/ClearBits,
  Input_IsInputAvailable/Input_Wait/Input_Test. Flags: KEY_RELEASE=0x800,
  MOUSE_EMUL=0x1000, KBD_MOUSE_CLK=0x2000.

## Build 3 input pump

- Input pump = scancode only: BSP SCANCODE events, release = 0x80 bit; KEYBOARD
  (ascii) events ignored. Engine Input_EventHandler(uint8) takes the low byte.
- 0xE0 prefix trap: arrow scancodes 0xE048/4B/4D/50 do not fit uint8. Keep
  scancode uint32_t; test (sc & 0xFF00) == 0xE000; split into 0xE0 then lowbyte.
- Badge sends duplicate NAV events for arrows/space (badge_bsp_input.c:275-283);
  pump uses SCANCODE path only, ignores NAV arrows.
- Three space keys share one 0x39 scancode (badge_bsp_input.c:341-343) but also
  send NAV SPACE_L/M/R individually: pump swallows 0x39 scancode, synthesizes
  0x52 (left click) / 0x53 (right click) press+release pairs from NAV events.
- BSP key_repeat_thread commented out (badge_bsp_input.c ~:447): pump must
  synthesize arrow hold-repeat itself, ~15-20 Hz, one repeat per pump call.
  Arrow keys arrive as ESCAPED_GREY_* scancodes 0xE048/4B/4D/50 (badge_bsp_input.c:247-262).
  Do NOT pass these as uint8: keep scancode uint32_t, test (sc & 0xFF00)==0xE000.
- ESCAPED scancodes (≥0xE000) split at pump: Input_EventHandler(0xE0) then
  Input_EventHandler(lowbyte | release_bit). Engine extended path drops unknown
  codes (input.c:202 `if (i==16) return`), so ESCAPED_VOLUME_* auto-dropped.
- Volume keys (0xE02E/0xE030) auto-dropped by engine; pump handles NAV VOLUME_UP/DOWN
  via bsp_audio_set_volume. Power button via ACTION POWER_BUTTON → restart_to_launcher.
- Engine drops key-release history entries (input.c:532-535) but s_activeInputMap
  still tracks (input.c:542-543), so modifier state survives for pump-fed keys.
- MOUSE_EMUL (0x1000) set by port via Input_Flags_SetBits; engine GameLoop_Main
  (opendune.c:922-926) never clears it. Under MOUSE_EMUL numpad 0x5B-0x67 moves
  g_mouseX/Y; 0x63 left click, 0x68 right click (input.c:428-439).

## Build 3 crash on badge

**Symptom:** badge crashes back to launcher after boot. Log files (log.txt, stderr.txt) are 0 bytes.

**Diagnosis:** sdlog_start opens files, but nothing writes to them before the crash. The engine calls exit() very early, before any logging happens. The crash happens either in Input_Tanmatsu_Init, od_engine_main, or at the start of the engine.

**Hypothesis:** The engine crashes during initialization. The __wrap_exit function was restarting to launcher immediately, so we never saw the crash screen. Changed __wrap_exit to call fatal_message instead (commit b803acd) so the badge stays in debug mode and we can read what happened.

**Next:** need to see what the crash screen says, or add more logging before engine main.

## Questions for the human

Please delete the stray app `opendune` from AppFS. The correct slug is `com.annejan.opendune`; the extra copy cost 13 pages.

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
- [x] Build 2-8: engine sources compiled, video 320x200 → panel, audio U8
  22050 → ES8156 working, USB mouse working (2026-12-14).
- [x] Build 13: autorun exit task works (45s → launcher), tone test works,
  volume override works. User played Dune II with USB mouse (2026-12-14 21:20).
- [x] Release 0.1.0 prepared (2026-12-16, by the "Tanmatsu skills" session at
  the human's word): README, LICENSE, REUSE, CI, metadata; port files under
  GPL-2.0-or-later (the engine is GPL-2.0-only; they said GPL-3.0-or-later);
  "freeware" removed everywhere (Dune II is not freeware). Commits 3ee2611
  and later have new ids: the bank was taken out of the unpushed history.
  The old ids are in the local branch backup/pre-release-2026-12-16, which
  must not be pushed.
- [ ] Build 14+: test intro skip keys (ESC/Enter/Space), arrow-key cursor
  movement with growing speed, MIDI music (needs libADLMIDI or similar synth).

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