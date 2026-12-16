// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Where the port finds things on the badge. Upstream OpenDUNE takes its data
// directory from DUNE_DATA_DIR (src/file.c:36, default "DATA" or "./data");
// the build defines it as OD_DATA_DIR so the engine reads the SD card.

#pragma once

#define OD_SD_MOUNT "/sd"
#define OD_DATA_DIR OD_SD_MOUNT "/opendune"
// What the player sees on the card: the launcher mounts the card at /sd, so
// the data folder is /opendune from the launcher's point of view.
#define OD_CARD_DIR "/opendune"
