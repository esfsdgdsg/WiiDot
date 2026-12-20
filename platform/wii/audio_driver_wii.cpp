/**************************************************************************/
/*  audio_driver_wii.cpp                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "audio_driver_wii.h"

#include "platform_config.h"

#include <cstring>
#include <malloc.h>

#ifdef WII_ENABLED
#include <asndlib.h>
#include <gccore.h>
#endif

AudioDriverWii::~AudioDriverWii() {
	finish();
}

Error AudioDriverWii::init() {
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] AudioDriverWii::init() start\n");
#endif
	mix_rate = 32000;
	speaker_mode = SPEAKER_MODE_STEREO;
	buffer_frames = 640;

	mix_buffer = memnew_arr(int32_t, buffer_frames * 2);
	pcm_buffers[0] = (int16_t *)memalign(WII_DMA_ALIGN, buffer_frames * 2 * sizeof(int16_t));
	pcm_buffers[1] = (int16_t *)memalign(WII_DMA_ALIGN, buffer_frames * 2 * sizeof(int16_t));
	memset(pcm_buffers[0], 0, buffer_frames * 2 * sizeof(int16_t));
	memset(pcm_buffers[1], 0, buffer_frames * 2 * sizeof(int16_t));

#ifdef WII_ENABLED
	ASND_Init();
	ASND_Pause(0);
	SYS_Report("[GODOT-WII] AudioDriverWii::init() OK\n");
#endif

	active = true;
	return OK;
}

void AudioDriverWii::start() {
	active = true;
}

void AudioDriverWii::poll_audio() {
	if (!active || !mix_buffer) {
		return;
	}

#ifdef WII_ENABLED
	// dont overwrite buffer while asnd is still using both slots
	int st = ASND_StatusVoice(0);
	if (st == SND_WORKING) {
		return;
	}
#endif

	audio_server_process(buffer_frames, mix_buffer);

	int16_t *dst = pcm_buffers[active_pcm];
	bool has_audio = false;
	for (int i = 0; i < buffer_frames * 2; i++) {
		int32_t sample = mix_buffer[i] >> 16;
		if (sample > 32767) {
			sample = 32767;
		} else if (sample < -32768) {
			sample = -32768;
		}
		if (sample != 0) {
			has_audio = true;
		}
		dst[i] = (int16_t)sample;
	}

#ifdef WII_ENABLED
	if (st == SND_UNUSED && !has_audio) {
		return;
	}
	DCFlushRange(dst, buffer_frames * 2 * sizeof(int16_t));
	if (st == SND_UNUSED) {
		ASND_SetVoice(0, VOICE_STEREO_16BIT, mix_rate, 0, dst, buffer_frames * 2 * sizeof(int16_t), 255, 255, nullptr);
	} else {
		ASND_AddVoice(0, dst, buffer_frames * 2 * sizeof(int16_t));
	}
#endif

	active_pcm ^= 1;
}

void AudioDriverWii::finish() {
	if (!active) {
		return;
	}
	active = false;
#ifdef WII_ENABLED
	ASND_End();
#endif
	if (mix_buffer) {
		memdelete_arr(mix_buffer);
		mix_buffer = nullptr;
	}
	for (int i = 0; i < 2; i++) {
		if (pcm_buffers[i]) {
			free(pcm_buffers[i]);
			pcm_buffers[i] = nullptr;
		}
	}
}
