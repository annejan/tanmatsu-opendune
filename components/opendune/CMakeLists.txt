# OpenDUNE engine component.
#
# Build 1 (eyes only): just the port's logging and crash record. Build 2 adds
# the engine sources, read from upstream's opendune/source.list (upstream stays
# unmodified; the port's shims live in shim/, see NOTES.md).
idf_component_register(
	SRCS
		port/sdlog.c
		port/crashlog.c
	INCLUDE_DIRS
		port
	PRIV_REQUIRES
		bootloader_support
)

# After a crash, restart into the launcher, and in debug builds keep a crash
# report for the next run (port/crashlog.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
