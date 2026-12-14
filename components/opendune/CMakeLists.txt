# OpenDUNE engine component.
#
# Builds the engine from the pinned submodule opendune/ (upstream unmodified,
# changed from outside through the port/ shims and the compile-time knobs below:
# DUNE_DATA_DIR via port/od_prefix.h force-included into every engine source,
# main() renamed to od_engine_main(), exit() wrapped, timer.c replaced by
# port/timer_tanmatsu.c, video/input provided by the port). The engine source
# list mirrors opendune/source.list's non-Win32/non-SDL branch; see NOTES.md
# "Build 2 design" for what is excluded and why.
set(OD_ENGINE_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../opendune)
set(OD_ENGINE_SRC ${OD_ENGINE_ROOT}/src)

# Mirrors source.list with WIN32/TOS/DOS/OSX/HAIKU/SDL/SDL2/etc. undefined:
# audio falls through to dsp_none.c + midi_none.c, os/error.c (vfprintf),
# os/readdir.c (dirent), no video backend (the port provides Video_*), no
# hqx/scale2x scalers (only video_sdl2.c referenced them), and timer.c is
# replaced by port/timer_tanmatsu.c.
set(OD_ENGINE_SRCS
	${OD_ENGINE_SRC}/animation.c
	${OD_ENGINE_SRC}/config.c
	${OD_ENGINE_SRC}/cutscene.c
	${OD_ENGINE_SRC}/explosion.c
	${OD_ENGINE_SRC}/file.c
	${OD_ENGINE_SRC}/gfx.c
	${OD_ENGINE_SRC}/house.c
	${OD_ENGINE_SRC}/ini.c
	${OD_ENGINE_SRC}/inifile.c
	${OD_ENGINE_SRC}/load.c
	${OD_ENGINE_SRC}/map.c
	${OD_ENGINE_SRC}/object.c
	${OD_ENGINE_SRC}/opendune.c
	${OD_ENGINE_SRC}/save.c
	${OD_ENGINE_SRC}/scenario.c
	${OD_ENGINE_SRC}/sprites.c
	${OD_ENGINE_SRC}/string.c
	${OD_ENGINE_SRC}/structure.c
	${OD_ENGINE_SRC}/team.c
	${OD_ENGINE_SRC}/tile.c
	${OD_ENGINE_SRC}/tools.c
	${OD_ENGINE_SRC}/unit.c
	${OD_ENGINE_SRC}/wsa.c
	${OD_ENGINE_SRC}/audio/driver.c
	${CMAKE_CURRENT_LIST_DIR}/port/dsp_tanmatsu.c
	${CMAKE_CURRENT_LIST_DIR}/port/midi_tanmatsu.c
	${OD_ENGINE_SRC}/input/mouse.c
	${OD_ENGINE_SRC}/audio/mt32mpu.c
	${OD_ENGINE_SRC}/audio/sound.c
	${OD_ENGINE_SRC}/codec/format40.c
	${OD_ENGINE_SRC}/codec/format80.c
	${OD_ENGINE_SRC}/crashlog/crashlog.c
	${OD_ENGINE_SRC}/crashlog/crashlog_none.c
	${OD_ENGINE_SRC}/gui/editbox.c
	${OD_ENGINE_SRC}/gui/font.c
	${OD_ENGINE_SRC}/gui/gui.c
	${OD_ENGINE_SRC}/gui/mentat.c
	${OD_ENGINE_SRC}/gui/security.c
	${OD_ENGINE_SRC}/gui/viewport.c
	${OD_ENGINE_SRC}/gui/widget.c
	${OD_ENGINE_SRC}/gui/widget_click.c
	${OD_ENGINE_SRC}/gui/widget_draw.c
	${OD_ENGINE_SRC}/input/input.c
	${OD_ENGINE_SRC}/input/mouse.c
	${OD_ENGINE_SRC}/os/endian.c
	${OD_ENGINE_SRC}/os/error.c
	${OD_ENGINE_SRC}/os/readdir.c
	${OD_ENGINE_SRC}/pool/house.c
	${OD_ENGINE_SRC}/pool/structure.c
	${OD_ENGINE_SRC}/pool/team.c
	${OD_ENGINE_SRC}/pool/unit.c
	${OD_ENGINE_SRC}/saveload/house.c
	${OD_ENGINE_SRC}/saveload/info.c
	${OD_ENGINE_SRC}/saveload/map.c
	${OD_ENGINE_SRC}/saveload/object.c
	${OD_ENGINE_SRC}/saveload/saveload.c
	${OD_ENGINE_SRC}/saveload/scenario.c
	${OD_ENGINE_SRC}/saveload/scriptengine.c
	${OD_ENGINE_SRC}/saveload/structure.c
	${OD_ENGINE_SRC}/saveload/team.c
	${OD_ENGINE_SRC}/saveload/unit.c
	${OD_ENGINE_SRC}/script/general.c
	${OD_ENGINE_SRC}/script/script.c
	${OD_ENGINE_SRC}/script/structure.c
	${OD_ENGINE_SRC}/script/team.c
	${OD_ENGINE_SRC}/script/unit.c
	${OD_ENGINE_SRC}/table/actioninfo.c
	${OD_ENGINE_SRC}/table/animation.c
	${OD_ENGINE_SRC}/table/explosion.c
	${OD_ENGINE_SRC}/table/houseanimation.c
	${OD_ENGINE_SRC}/table/houseinfo.c
	${OD_ENGINE_SRC}/table/landscapeinfo.c
	${OD_ENGINE_SRC}/table/movementtype.c
	${OD_ENGINE_SRC}/table/selectiontype.c
	${OD_ENGINE_SRC}/table/sound.c
	${OD_ENGINE_SRC}/table/structureinfo.c
	${OD_ENGINE_SRC}/table/teamaction.c
	${OD_ENGINE_SRC}/table/tilediff.c
	${OD_ENGINE_SRC}/table/unitinfo.c
	${OD_ENGINE_SRC}/table/widget.c
	${OD_ENGINE_SRC}/table/widgetinfo.c
	${OD_ENGINE_SRC}/table/windowdesc.c
	${OD_ENGINE_SRC}/video/video_fps.c
)

idf_component_register(
	SRCS
		port/sdlog.c
		port/od_crashlog.c
		port/od_rev.c
		port/display.c
		port/video_tanmatsu.c
		port/input_tanmatsu.c
		port/timer_tanmatsu.c
		${OD_ENGINE_SRCS}
	INCLUDE_DIRS
		port
		${OD_ENGINE_ROOT}/include
	PRIV_REQUIRES
		bootloader_support
		badge-bsp
		esp_driver_ppa
		esp_mm
		opl
		tpk_badge_hid
		usb_mouse
)

# The engine assumes a desktop C environment: signed plain char (ARM defaults
# to unsigned), DUNE_DATA_DIR from the force-included prefix header, and its
# main() must not collide with the BSP's app_main (renamed od_engine_main;
# only opendune.c defines main, so applying it component-wide is safe).
# The engine's types.h typedefs bool/uninitialized-false when they are not
# keywords; ESP-IDF's gnu23 makes them keywords, so drop back to gnu17.
target_compile_options(${COMPONENT_LIB} PRIVATE
	-std=gnu17
	-fsigned-char
	-include ${CMAKE_CURRENT_LIST_DIR}/port/od_prefix.h
	-Dmain=od_engine_main
	# The engine's os/strings.h redeclares snprintf/vsnprintf with a
	# non-const __const format param; picolibc's sys/cdefs.h defines __const
	# as __attribute__((__const__)) so the redecl conflicts. Defining __OS2__
	# makes the engine skip its redecl (strings.h:85) and use the libc's.
	# Only other __OS2__ use in the engine is types.h:67 (assert_compile ->
	# no-op), which is harmless.
	-D__OS2__
	# GCC 15 hardening warnings fire on the engine's old C89 idioms; the
	# behavior is the upstream-intended one, so silence rather than patch.
	-Wno-format-overflow
	-Wno-format-truncation
	-Wno-stringop-truncation
	# Table data uses fixed-size char arrays with 8-char string literals
	# (no NUL, compared with memcmp); upstream intends that.
	-Wno-unterminated-string-initialization
)

# After a crash, restart into the launcher, and in debug builds keep a crash
# report for the next run (port/od_crashlog.c). The engine calls exit() as its
# normal quit-game path (opendune.c:306,322,1556; gui.c:2799; cutscene.c:432):
# __wrap_exit in main.c logs and restarts into the launcher instead.
target_link_libraries(${COMPONENT_LIB} INTERFACE
	"-Wl,--wrap=esp_panic_handler"
	"-Wl,--wrap=exit"
)