/**************************************************************************/
/*  wii_main.cpp                                                          */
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

#include "gx_renderer_wii.h"
#include "os_wii.h"

#include "core/io/compression.h"
#include "main/main.h"

#include <cstdio>
#include <cstdlib>

#ifdef WII_ENABLED
#include <fat.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#endif

extern void wii_set_embedded_pck(const uint8_t *p_ptr, uint64_t p_len);
extern void wii_set_embedded_cfg(const char *p_ptr, uint32_t p_len);

#define WII_EMBEDDED_PCK_ADDR 0x92000000u

// check if export_plugin stuffed game.pck into MEM2, otherwise fall back to SD card
static const char *_detect_pck() {
#ifdef WII_ENABLED
	const uint8_t *hdr = (const uint8_t *)WII_EMBEDDED_PCK_ADDR;
	void *orig_hi = SYS_GetArena2Hi();
	if (hdr[0] == 'W' && hdr[1] == 'P' && hdr[2] == 'K' && hdr[3] == 'Z') {
		uint32_t raw_sz = ((uint32_t)hdr[4] << 24) | ((uint32_t)hdr[5] << 16) | ((uint32_t)hdr[6] << 8) | (uint32_t)hdr[7];
		uint32_t cmp_sz = ((uint32_t)hdr[8] << 24) | ((uint32_t)hdr[9] << 16) | ((uint32_t)hdr[10] << 8) | (uint32_t)hdr[11];
		if (raw_sz > 16 && raw_sz < 24 * 1024 * 1024 && cmp_sz > 0 && cmp_sz < 20 * 1024 * 1024) {
			SYS_SetArena2Hi((void *)WII_EMBEDDED_PCK_ADDR);
			uint8_t *out_buf = (uint8_t *)malloc(raw_sz);
			if (out_buf) {
				int dec = Compression::decompress(out_buf, raw_sz, hdr + 12, cmp_sz, Compression::MODE_DEFLATE);
				if (dec > 0) {
					const uint8_t *cfg = hdr + 12 + cmp_sz;
					if (cfg[0] == 'W' && cfg[1] == 'C' && cfg[2] == 'F' && cfg[3] == 'G') {
						uint32_t csz = ((uint32_t)cfg[4] << 24) | ((uint32_t)cfg[5] << 16) | ((uint32_t)cfg[6] << 8) | (uint32_t)cfg[7];
						if (csz > 0 && csz < 16384) {
							char *cbuf = (char *)malloc(csz + 1);
							if (cbuf) {
								memcpy(cbuf, cfg + 8, csz);
								cbuf[csz] = '\0';
								wii_set_embedded_cfg(cbuf, csz);
							}
						}
					}
					wii_set_embedded_pck(out_buf, raw_sz);
					SYS_SetArena2Hi(orig_hi);
					SYS_Report("[GODOT-WII] Decompressed WPKZ game.pck (%u -> %u bytes)\n", cmp_sz, raw_sz);
					return "wii_mem2.pck";
				}
				free(out_buf);
			}
		}
	}
	if (hdr[0] == 'W' && hdr[1] == 'P' && hdr[2] == 'C' && hdr[3] == 'K') {
		uint32_t sz = ((uint32_t)hdr[4] << 24) | ((uint32_t)hdr[5] << 16) | ((uint32_t)hdr[6] << 8) | (uint32_t)hdr[7];
		if (sz > 16 && sz < 20 * 1024 * 1024) {
			SYS_SetArena2Hi((void *)WII_EMBEDDED_PCK_ADDR);
			const uint8_t *cfg = hdr + 8 + sz;
			if (cfg[0] == 'W' && cfg[1] == 'C' && cfg[2] == 'F' && cfg[3] == 'G') {
				uint32_t csz = ((uint32_t)cfg[4] << 24) | ((uint32_t)cfg[5] << 16) | ((uint32_t)cfg[6] << 8) | (uint32_t)cfg[7];
				if (csz > 0 && csz < 16384) {
					char *cbuf = (char *)malloc(csz + 1);
					if (cbuf) {
						memcpy(cbuf, cfg + 8, csz);
						cbuf[csz] = '\0';
						wii_set_embedded_cfg(cbuf, csz);
					} else {
						wii_set_embedded_cfg((const char *)(cfg + 8), csz);
					}
				}
			}
			// Copy small/medium PCK into heap and restore Arena2Hi to reclaim ~20MB of MEM2.
			uint8_t *pck_copy = (sz <= 12 * 1024 * 1024) ? (uint8_t *)malloc(sz) : nullptr;
			if (pck_copy) {
				memcpy(pck_copy, hdr + 8, sz);
				wii_set_embedded_pck(pck_copy, sz);
				SYS_SetArena2Hi(orig_hi);
			} else {
				wii_set_embedded_pck(hdr + 8, sz);
			}
			SYS_Report("[GODOT-WII] Found embedded game.pck in MEM2 (%u bytes)\n", sz);
			return "wii_mem2.pck";
		}
	}
#endif
	static const char *candidates[] = {
		"game.pck",
		"sd:/apps/godot_wii/game.pck",
		"sd:/game.pck",
	};
	for (int i = 0; i < 3; i++) {
		FILE *f = fopen(candidates[i], "rb");
		if (f) {
			fclose(f);
			return candidates[i];
		}
	}
	return nullptr;
}

static void _show_no_pck_screen() {
#ifdef WII_ENABLED
	GXRendererWii gx;
	GXRendererWii::Config cfg;
	gx.initialize(cfg);
	gx.set_clear_color(Color(0.10f, 0.16f, 0.28f, 1.0f));
	WPAD_Init();
	WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
	WPAD_SetVRes(WPAD_CHAN_ALL, 640, 480);
	float pulse = 0.0f;
	while (true) {
		WPAD_ScanPads();
		if (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME) break;
		pulse += 0.05f;
		gx.begin_frame();
		gx.begin_2d();
		gx.draw_rect_2d(Rect2(120, 180, 400, 120), Color(0.18f, 0.34f, 0.58f, 1.0f));
		gx.draw_rect_2d(Rect2(140, 220, 180 + (int)(60.0f * (0.5f + 0.5f * sinf(pulse))), 24), Color(0.35f, 0.72f, 1.0f, 1.0f));
		gx.end_2d();
		gx.end_frame();
	}
	WPAD_Shutdown();
	gx.shutdown();
#endif
}

int main(int argc, char *argv[]) {
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] main() entered A1=%p..%p A2=%p..%p\n",
			SYS_GetArena1Lo(), SYS_GetArena1Hi(), SYS_GetArena2Lo(), SYS_GetArena2Hi());
	fatInitDefault();
#endif
	OS_Wii os;

	const char *pck = _detect_pck();
	if (!pck) {
#ifdef WII_ENABLED
		SYS_Report("[GODOT-WII] No game.pck found (export a Godot project to boot.dol). Showing status screen.\n");
#endif
		_show_no_pck_screen();
		return 0;
	}

	const char *args[] = {
		"--display-driver", "wii",
		"--rendering-driver", "wii_gx",
		"--main-pack", pck,
	};

#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] Calling Main::setup() with --main-pack %s\n", pck);
#endif
	Error err = Main::setup(argv && argc > 0 ? argv[0] : "godot_wii", 6, (char **)args, true);
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] Main::setup() returned %d\n", (int)err);
#endif
	if (err != OK) {
		_show_no_pck_screen();
		return 1;
	}

	if (Main::start() == EXIT_SUCCESS) {
#ifdef WII_ENABLED
		SYS_Report("[GODOT-WII] Main::start() OK, entering os.run()\n");
#endif
		os.run();
	}

	Main::cleanup();
	return 0;
}
