// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Force-included (-include) into every engine source file. Upstream stays
// unmodified; platform knobs enter through here. See NOTES.md "Build 2 design".

#ifndef OD_PREFIX_H
#define OD_PREFIX_H

// Where the engine looks for the game data (opendune/src/file.c:33-46, the
// #ifndef DUNE_DATA_DIR default is "./data"). The launcher mounts the card at
// /sd, so the data folder is /sd/opendune.
#define DUNE_DATA_DIR "/sd/opendune"

#endif // OD_PREFIX_H