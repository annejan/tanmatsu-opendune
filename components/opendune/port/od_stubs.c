// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Temporary stand-ins for the platform side of the engine, so the engine
// sources link while the real port drivers are written one at a time
// (NOTES.md, build order a-d). Each definition moves to its real file and
// disappears from here:
//   video_tanmatsu.c -> Video_* (build step b, DONE)
//   timer_tanmatsu.c -> Timer_*, SleepAndProcessBackgroundTasks (c, DONE)
//   main.c            -> __wrap_exit (d)

void __wrap_exit(int status) { (void)status; for (;;) {} }