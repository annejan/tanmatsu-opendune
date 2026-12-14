// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Music mixing hook between the MIDI driver (midi_tanmatsu.c, which feeds the
// OPL3) and the DSP audio task (dsp_tanmatsu.c, which writes the I2S).

#pragma once

#include <stdint.h>

// Add the OPL3's music for `frames` stereo frames to `out` (16-bit signed,
// interleaved), clamped. Called by the DSP audio task before each I2S write.
void music_tanmatsu_mix(int16_t* out, int frames);