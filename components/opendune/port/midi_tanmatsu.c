// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// MIDI music driver for the Tanmatsu badge: replaces midi_none.c (silent stub).
// OpenDUNE uses MIDI for background music during gameplay.

#include "types.h"
#include "../../opendune/src/audio/midi.h"

bool midi_init(void) {
    // No MIDI support; return false so engine knows music is unavailable.
    return false;
}

void midi_uninit(void) {
    // Nothing to clean up.
}

void midi_send(uint32 data) {
    VARIABLE_NOT_USED(data);
    // No music support.
}

uint16 midi_send_string(const uint8* data, uint16 len) {
    VARIABLE_NOT_USED(data);
    // No music support.
    return len;
}

void midi_reset(void) {
    // No music support.
}