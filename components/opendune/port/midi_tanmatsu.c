// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// MIDI music driver for the Tanmatsu badge: replaces midi_none.c (silent stub).
// OpenDUNE's mt32mpu.c parses the Dune II XMI music files into raw MIDI
// channel messages and sends them here, packed as status | (data1 << 8) |
// (data2 << 16). We forward them to the OPL3 (components/opl, ymfm) through
// opl_midi_event(); the chip renders at the DSP's 22050 Hz and the audio task
// mixes the result into each output block (dsp_tanmatsu.c calls
// music_tanmatsu_mix()).
//
// The OPL3 needs instruments: a Miles Sound System (AIL) "Global Timbre
// Library" (an .AD file, the format of components/opl/opl_midi.c). No bank is
// in this repository or in the binary. The player may put one on the SD card
// as music.ad in the game's folder; without that file there is no music and
// the engine runs as it does with its own silent MIDI stub. Experimental:
// Dune II's XMI files were written for the MT-32, so the instruments of a
// General MIDI bank do not match them.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "types.h"
#include "../../opendune/src/audio/midi.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "opl_chip.h"
#include "opl_midi.h"
#include "music_tanmatsu.h"

static bool s_midi_ready;
static uint32 s_midi_events;

// The OPL3 renders samples around (s-128)<<8 on the ymfm side, and the render
// wrapper scales by gain>>7: with gain 128 the music peaks far below the VOC
// effects (measured ~-861, about 31 dB down). Scale the music by this factor;
// render_i16 clamps to int16. 12 was too loud once the volume was fixed: at
// volume 40 peaks reached 178-221K with ~600 clamps per 5 s. 4 still read
// louder than the VOC voices (VOC peaks at 32768, music 17-78K); 2 puts the
// music ~6 dB under them. 3 or 4 if the voices are ever too soft.
#define MUSIC_GAIN 2

// The largest bank file that is read: an AIL bank with all 128 melodic
// programs and the drums is under 4 KB.
#define BANK_MAX 65536

// Read music.ad from the game's folder ($HOME, set in main.c) into the OPL
// MIDI player. False when the file is absent or is not a bank.
static bool load_bank_from_card(void) {
    const char* home = getenv("HOME");
    if (!home) return false;
    char path[128];
    snprintf(path, sizeof(path), "%s/music.ad", home);
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t* bank = malloc(BANK_MAX);
    size_t   size = bank ? fread(bank, 1, BANK_MAX, f) : 0;
    fclose(f);
    // opl_midi_load_bank() copies the timbres, so the file's bytes can go.
    bool ok = size > 0 && opl_midi_load_bank(bank, size);
    free(bank);
    ESP_LOGI("music", "%s: %s (%d bytes)", path, ok ? "bank loaded" : "not a bank", (int)size);
    return ok;
}

bool midi_init(void) {
    // The engine calls this once per game session, from MPU_Init()
    // (mt32mpu.c:898). Without a bank opl_midi's note_on() drops every note,
    // so report "no MIDI" and let the engine play without music.
    if (!load_bank_from_card()) {
        ESP_LOGI("music", "no music.ad on the card: no music");
        return false;
    }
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
    s_midi_events++;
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
    // The OPL3 renders samples around (s-128)<<8 on the ymfm side, and the render
    // wrapper scales by gain>>7: with gain 128 the music peaks far below the VOC
    // effects (measured ~-861, about 31 dB down). Scale the music by this factor;
    // render_i16 clamps to int16.
    opl_chip_render_i16(stereo, frames, MUSIC_GAIN * 128);
    // Every 5 s: MIDI events, music peak (before the mix), clamped count.
    static uint32 last_report = 0;
    uint32 now = xTaskGetTickCount() * portTICK_PERIOD_MS;
    if (now - last_report > 5000) {
        last_report = now;
        int music_peak = 0, clamped = 0;
        opl_chip_get_peaks(&music_peak, &clamped);
        ESP_LOGI("music", "events=%u gain=%d music_peak=%d clamped=%d",
                 (unsigned)s_midi_events, MUSIC_GAIN, music_peak, clamped);
    }
}
