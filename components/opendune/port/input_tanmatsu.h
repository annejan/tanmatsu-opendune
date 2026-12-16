// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Input pump API: drain the BSP queue into the engine. See input_tanmatsu.c.

#pragma once

void Input_Tanmatsu_Init(void);
void Input_Tanmatsu_Pump(void);
int Input_Tanmatsu_GetAutorunVolume(void);
int Input_Tanmatsu_GetAutorunTone(void);
int DSP_GetVolume(void);  // Percent 0-100 last applied by DSP_Init; input_tanmatsu.c keys off it.