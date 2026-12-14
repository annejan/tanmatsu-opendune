// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// MIDI music driver for the Tanmatsu badge: replaces midi_none.c (silent stub).
// OpenDUNE's mt32mpu.c parses the Dune II XMI music files into raw MIDI
// channel messages and sends them here, packed as status | (data1 << 8) |
// (data2 << 16). We forward them to the OPL3 (components/opl, ymfm) through
// opl_midi_event(); the chip renders at the DSP's 22050 Hz and the audio task
// mixes the result into each output block (dsp_tanmatsu.c calls
// music_tanmatsu_mix()).
//
// Dune II's XMI music uses General MIDI programs (the engine sends program
// changes on channels 1-8), not a Miles AIL timbre bank, so the OPL3's own
// 2-op patches stand in for the instruments.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "types.h"
#include "../../opendune/src/audio/midi.h"

#include "opl_chip.h"
#include "opl_midi.h"
#include "music_tanmatsu.h"

static bool s_midi_ready;

bool midi_init(void) {
    // The engine calls this once per game session, from MPU_Init()
    // (mt32mpu.c:898). Reset the chip for the DSP's output rate.
    opl_midi_reset(22050);
    s_midi_ready = true;
    return true;
}

void midi_uninit(void) {
    opl_midi_all_off();
    s_midi_ready = false;
}

void midi_send(uint32 data) {
    if (!s_midi_ready) return;
    // Packed by MPU_Send() (mt32mpu.c:94): status, data1, data2.
    opl_midi_event((uint8_t)(data & 0xFF),
                   (uint8_t)((data >> 8) & 0xFF),
                   (uint8_t)((data >> 16) & 0xFF));
}

uint16 midi_send_string(const uint8* data, uint16 len) {
    VARIABLE_NOT_USED(data);
    VARIABLE_NOT_USED(len);
    // System-exclusive dumps: the OPL3 has nothing for them. Consume and count
    // them as handled, exactly like the engine's midi_none.c stub does.
    return len;
}

void midi_reset(void) {
    if (!s_midi_ready) return;
    opl_midi_all_off();
}

// Called from the DSP audio task: add the OPL3's music for `frames` stereo
// frames to `stereo` (16-bit signed, interleaved), times gain/128.
void music_tanmatsu_mix(int16_t* stereo, int frames) {
    if (!s_midi_ready) return;
    opl_chip_render_i16(stereo, frames, 128);
}