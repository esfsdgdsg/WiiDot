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
#include <gccore.h>

static constexpr uint32_t WII_RING_FRAMES = 8192;
static constexpr uint32_t WII_RING_MASK = WII_RING_FRAMES - 1;
static constexpr uint32_t WII_DMA_FRAMES = 1024;
static constexpr uint32_t WII_DMA_BYTES = WII_DMA_FRAMES * 2 * sizeof(int16_t);

static int16_t *g_dma_buf[2] = { nullptr, nullptr };
static int16_t *g_ring_buf = nullptr;
static volatile uint32_t g_ring_rd = 0;
static volatile uint32_t g_ring_wr = 0;
static int g_dma_idx = 0;

// direct hardware AI DMA callback (no ASND ucode, zero ticking)
static void _wii_ai_dma_cb() {
	if (!g_dma_buf[0] || !g_dma_buf[1] || !g_ring_buf) {
		return;
	}
	g_dma_idx ^= 1;
	int16_t *dst = g_dma_buf[g_dma_idx];
	uint32_t rd = g_ring_rd;
	uint32_t wr = g_ring_wr;
	uint32_t avail = wr - rd;
	uint32_t take = (avail < WII_DMA_FRAMES) ? avail : WII_DMA_FRAMES;

	for (uint32_t i = 0; i < take; i++) {
		uint32_t si = ((rd + i) & WII_RING_MASK) * 2;
		dst[i * 2] = g_ring_buf[si];
		dst[i * 2 + 1] = g_ring_buf[si + 1];
	}
	if (take < WII_DMA_FRAMES) {
		memset(dst + take * 2, 0, (WII_DMA_FRAMES - take) * 2 * sizeof(int16_t));
	}
	__asm__ volatile("" ::: "memory");
	g_ring_rd = rd + take;

	DCFlushRange(dst, WII_DMA_BYTES);
	AUDIO_InitDMA((u32)dst, WII_DMA_BYTES);
}
#endif

AudioDriverWii::~AudioDriverWii() {
	finish();
}

Error AudioDriverWii::init() {
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] AudioDriverWii::init() start\n");
#endif
	mix_rate = 48000;
	speaker_mode = SPEAKER_MODE_STEREO;
	buffer_frames = 512;

	mix_buffer = memnew_arr(int32_t, buffer_frames * 2);

#ifdef WII_ENABLED
	g_ring_rd = 0;
	g_ring_wr = 0;
	g_dma_idx = 0;
	g_ring_buf = (int16_t *)memalign(WII_DMA_ALIGN, WII_RING_FRAMES * 2 * sizeof(int16_t));
	memset(g_ring_buf, 0, WII_RING_FRAMES * 2 * sizeof(int16_t));
	for (int i = 0; i < 2; i++) {
		g_dma_buf[i] = (int16_t *)memalign(WII_DMA_ALIGN, WII_DMA_BYTES);
		memset(g_dma_buf[i], 0, WII_DMA_BYTES);
		DCFlushRange(g_dma_buf[i], WII_DMA_BYTES);
	}

	AUDIO_Init(nullptr);
	AUDIO_SetDSPSampleRate(AI_SAMPLERATE_48KHZ);
	AUDIO_RegisterDMACallback(_wii_ai_dma_cb);
	AUDIO_InitDMA((u32)g_dma_buf[0], WII_DMA_BYTES);
	AUDIO_StartDMA();
	SYS_Report("[GODOT-WII] AudioDriverWii::init() OK (AI DMA 48kHz)\n");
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
	if (!g_ring_buf) {
		return;
	}
	// keep ~53ms buffered so frame dips never underrun
	int chunks = 0;
	while ((g_ring_wr - g_ring_rd) < 2560u && (WII_RING_FRAMES - (g_ring_wr - g_ring_rd)) >= (uint32_t)buffer_frames && chunks < 4) {
		audio_server_process(buffer_frames, mix_buffer);
		uint32_t wr = g_ring_wr;
		for (int i = 0; i < buffer_frames; i++) {
			int32_t l = mix_buffer[i * 2] >> 16;
			int32_t r = mix_buffer[i * 2 + 1] >> 16;
			if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
			if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
			uint32_t di = ((wr + (uint32_t)i) & WII_RING_MASK) * 2;
			g_ring_buf[di] = (int16_t)l;
			g_ring_buf[di + 1] = (int16_t)r;
		}
		__asm__ volatile("" ::: "memory");
		g_ring_wr = wr + (uint32_t)buffer_frames;
		chunks++;
	}
#else
	audio_server_process(buffer_frames, mix_buffer);
#endif
}

void AudioDriverWii::finish() {
	if (!active) {
		return;
	}
	active = false;
#ifdef WII_ENABLED
	AUDIO_StopDMA();
	AUDIO_RegisterDMACallback(nullptr);
	for (int i = 0; i < 2; i++) {
		if (g_dma_buf[i]) {
			free(g_dma_buf[i]);
			g_dma_buf[i] = nullptr;
		}
	}
	if (g_ring_buf) {
		free(g_ring_buf);
		g_ring_buf = nullptr;
	}
#endif
	if (mix_buffer) {
		memdelete_arr(mix_buffer);
		mix_buffer = nullptr;
	}
}
