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
#include <cstring>
#include <sys/stat.h>

#ifdef WII_ENABLED
#include <dirent.h>
#include <errno.h>
#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <sys/iosupport.h>
#include <unistd.h>
#include <wiiuse/wpad.h>

extern "C" void __exception_setreload(int t);
extern "C" void godot_wii_set_mem1_fifo(void *p_ptr);
extern "C" void godot_wii_init_large_pool(void *p_base, size_t p_bytes);
extern "C" size_t godot_wii_large_pool_free_bytes();

static void _xfb_fill_rect(u32 *p_xfb, int p_stride_u32, int p_x, int p_y, int p_w, int p_h, u32 p_ycbcr) {
	int x0 = p_x & ~1;
	int x1 = (p_x + p_w) & ~1;
	for (int y = p_y; y < p_y + p_h; y++) {
		if (y < 0 || y >= 480) continue;
		u32 *row = p_xfb + y * p_stride_u32;
		for (int x = x0; x < x1; x += 2) {
			if (x >= 0 && x < 640) {
				row[x >> 1] = p_ycbcr;
			}
		}
	}
}

static void _xfb_draw_glyph(u32 *p_xfb, int p_stride_u32, int p_x, int p_y, char p_ch, int p_scale, u32 p_ycbcr) {
	static const struct { char ch; u8 rows[7]; } k_font[] = {
		{ 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
		{ 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
		{ 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } },
		{ 'D', { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E } },
		{ 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } },
		{ 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
		{ 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } },
		{ 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
		{ 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
		{ 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
		{ 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } },
		{ 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
		{ 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
		{ 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
		{ 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
		{ 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } },
		{ 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
		{ 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
		{ 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 } },
		{ '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } },
		{ '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
		{ '/', { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 } },
	};
	const u8 *rows = nullptr;
	for (unsigned i = 0; i < sizeof(k_font) / sizeof(k_font[0]); i++) {
		if (k_font[i].ch == p_ch) {
			rows = k_font[i].rows;
			break;
		}
	}
	if (!rows) return;
	for (int r = 0; r < 7; r++) {
		for (int c = 0; c < 5; c++) {
			if (rows[r] & (1 << (4 - c))) {
				_xfb_fill_rect(p_xfb, p_stride_u32, p_x + c * p_scale, p_y + r * p_scale, p_scale, p_scale, p_ycbcr);
			}
		}
	}
}

static void _xfb_draw_text(u32 *p_xfb, int p_stride_u32, int p_x, int p_y, const char *p_str, int p_scale, u32 p_ycbcr) {
	for (int i = 0; p_str[i]; i++) {
		_xfb_draw_glyph(p_xfb, p_stride_u32, p_x + i * 6 * p_scale, p_y, p_str[i], p_scale, p_ycbcr);
	}
}

extern "C" int __real__stat_r(struct _reent *r, const char *path, struct stat *st);
extern "C" int __wrap__stat_r(struct _reent *r, const char *path, struct stat *st) {
	if (!path || path[0] == '\0') {
		if (r) {
			r->_errno = ENOENT;
		}
		return -1;
	}
	// Avoid libsysbase _stat_r null devoptab dereference (offset 0x20) on unmounted or default-less devices.
	int dev = FindDevice(path);
	if (dev < 0 || !devoptab_list[dev] || !devoptab_list[dev]->stat_r) {
		if (r) {
			r->_errno = ENODEV;
		}
		return -1;
	}
	return __real__stat_r(r, path, st);
}

static void _return_to_hbc() {
	AUDIO_StopDMA();
	GX_AbortFrame();
	// Check Homebrew Channel reload stub magic "STUBHAXX" at 0x80001804.
	volatile const u32 *stub = (volatile const u32 *)0x80001804;
	if (stub[0] == 0x53545542u && stub[1] == 0x48415858u) {
		void (*hbc_reload)(void) = (void (*)(void))0x80001800u;
		hbc_reload();
	}
	SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
}

extern "C" void __wrap___libogc_panic(u32 p_except, void *p_ctx) {
	(void)p_ctx;
	AUDIO_StopDMA();
	GX_AbortFrame();
	SYS_Report("[GODOT-WII] Calm error screen (code=%u). Returning to Homebrew Channel.\n", (unsigned)p_except);
SYS_Report("[GODOT-WII-SDFIX2] panic raw ctx=%p\n", p_ctx);
uintptr_t ca = (uintptr_t)p_ctx;
if (p_ctx && (ca & 3u) == 0u && ((ca >= 0x80000000u && ca < 0x817FF000u) || (ca >= 0xC0000000u && ca < 0xC17FF000u) || (ca >= 0x90000000u && ca < 0x93FFF000u))) {
const u32 *w = (const u32 *)p_ctx;
SYS_Report("[GODOT-WII-SDFIX2] ctx[0..7]: %08x %08x %08x %08x %08x %08x %08x %08x\n",
(unsigned)w[0], (unsigned)w[1], (unsigned)w[2], (unsigned)w[3],
(unsigned)w[4], (unsigned)w[5], (unsigned)w[6], (unsigned)w[7]);
SYS_Report("[GODOT-WII-SDFIX2] ctx[8..15] (r2..r9): %08x %08x %08x %08x %08x %08x %08x %08x\n",
(unsigned)w[8], (unsigned)w[9], (unsigned)w[10], (unsigned)w[11],
(unsigned)w[12], (unsigned)w[13], (unsigned)w[14], (unsigned)w[15]);
}

	void *fb = VIDEO_GetCurrentFramebuffer();
	if ((uintptr_t)fb >= 0xC0000000u && (uintptr_t)fb < 0xC1800000u) {
		u32 *xfb = (u32 *)fb;
		// Calm slate-blue background & clean card (no malloc, no CON_Init)
		_xfb_fill_rect(xfb, 320, 0, 0, 640, 480, 0x22802280);
		_xfb_fill_rect(xfb, 320, 64, 130, 512, 220, 0x3694366E);
		_xfb_fill_rect(xfb, 320, 64, 130, 512, 6, 0x90A09040);
		_xfb_draw_text(xfb, 320, 100, 165, "WIIDOT - GAME STOPPED", 3, 0xEB80EB80);
		_xfb_draw_text(xfb, 320, 100, 215, "AN ERROR OCCURRED.", 2, 0xD080D080);
		_xfb_draw_text(xfb, 320, 100, 265, "PRESS A / HOME TO EXIT", 2, 0xEB80EB80);
		_xfb_draw_text(xfb, 320, 100, 300, "TO HOMEBREW CHANNEL.", 2, 0xEB80EB80);
		DCFlushRange(xfb, 640 * 480 * 2);
		VIDEO_SetBlack(FALSE);
		VIDEO_Flush();
	}

	u64 start = gettime();
	while (ticks_to_millisecs(gettime() - start) < 3000) {
		PAD_ScanPads();
		u16 gb = PAD_ButtonsDown(0);
		if ((gb & (PAD_BUTTON_A | PAD_BUTTON_START)) || SYS_ResetButtonDown()) {
			break;
		}
		VIDEO_WaitVSync();
	}
	_return_to_hbc();
}
#endif

extern void wii_set_embedded_pck(const uint8_t *p_ptr, uint64_t p_len);
extern void wii_set_embedded_cfg(const char *p_ptr, uint32_t p_len);

#define WII_EMBEDDED_PCK_ADDR 0x92000000u

// check if export_plugin stuffed game.pck into MEM2, otherwise fall back to SD card
static const char *_detect_pck(const char *p_argv0) {
#ifdef WII_ENABLED
	const uint8_t *hdr = (const uint8_t *)WII_EMBEDDED_PCK_ADDR;
	if (hdr[0] == 'W' && hdr[1] == 'P' && hdr[2] == 'K' && hdr[3] == 'Z') {
		uint32_t raw_sz = ((uint32_t)hdr[4] << 24) | ((uint32_t)hdr[5] << 16) | ((uint32_t)hdr[6] << 8) | (uint32_t)hdr[7];
		uint32_t cmp_sz = ((uint32_t)hdr[8] << 24) | ((uint32_t)hdr[9] << 16) | ((uint32_t)hdr[10] << 8) | (uint32_t)hdr[11];
		if (raw_sz > 16 && raw_sz < 24 * 1024 * 1024 && cmp_sz > 0 && cmp_sz < 20 * 1024 * 1024) {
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
			// Copy small/medium PCK into heap so Arena2Hi stays intact (~20MB more MEM2).
			// Only cap Arena2Hi if we must read in-place at 0x92000000.
			uintptr_t a2hi = (uintptr_t)SYS_GetArena2Hi(); size_t reclaimable = (a2hi > (uintptr_t)WII_EMBEDDED_PCK_ADDR) ? (size_t)(a2hi - (uintptr_t)WII_EMBEDDED_PCK_ADDR) : 0; uint8_t *pck_copy = (sz <= 12 * 1024 * 1024 && reclaimable > (size_t)sz) ? (uint8_t *)malloc(sz) : nullptr;
			if (pck_copy) {
				memcpy(pck_copy, hdr + 8, sz);
				wii_set_embedded_pck(pck_copy, sz);
			} else {
				SYS_SetArena2Hi((void *)WII_EMBEDDED_PCK_ADDR);
				wii_set_embedded_pck(hdr + 8, sz);
			}
			SYS_Report("[GODOT-WII] Found embedded game.pck in MEM2 (%u bytes)\n", sz);
			return "wii_mem2.pck";
		}
	}
	fatInitDefault();
#endif
	// extract <gamename> from argv[0] (e.g. sd:/apps/GAME/boot.dol -> game)
	static char pck_paths[10][256];
	int num_cands = 0;
	char game_name[96] = {};
	char game_lower[96] = {};
	if (p_argv0 && p_argv0[0]) {
		const char *last_slash = strrchr(p_argv0, '/');
		if (!last_slash) last_slash = strrchr(p_argv0, '\\');
		if (last_slash && last_slash > p_argv0) {
			const char *prev = last_slash - 1;
			while (prev > p_argv0 && *prev != '/' && *prev != '\\') prev--;
			if (*prev == '/' || *prev == '\\') prev++;
			size_t len = (size_t)(last_slash - prev);
			if (len > 0 && len < sizeof(game_name) - 1) {
				memcpy(game_name, prev, len);
				game_name[len] = '\0';
				for (size_t k = 0; k < len; k++) {
					char c = game_name[k];
					game_lower[k] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
				}
				game_lower[len] = '\0';
			}
		}
	}
	if (game_lower[0]) {
		snprintf(pck_paths[num_cands++], 256, "sd:/pcks/%s/game.pck", game_lower);
		snprintf(pck_paths[num_cands++], 256, "usb:/pcks/%s/game.pck", game_lower);
		snprintf(pck_paths[num_cands++], 256, "sd:/apps/%s/game.pck", game_name);
		snprintf(pck_paths[num_cands++], 256, "usb:/apps/%s/game.pck", game_name);
	}
	snprintf(pck_paths[num_cands++], 256, "game.pck");
	snprintf(pck_paths[num_cands++], 256, "sd:/apps/godot_wii/game.pck");
	snprintf(pck_paths[num_cands++], 256, "sd:/game.pck");
	snprintf(pck_paths[num_cands++], 256, "usb:/game.pck");

	for (int i = 0; i < num_cands; i++) {
FILE *f = fopen(pck_paths[i], "rb");
if (f) {
fseek(f, 0, SEEK_END);
long sz = ftell(f);
fseek(f, 0, SEEK_SET);
#ifdef WII_ENABLED
SYS_Report("[GODOT-WII-SDFIX2] Opened %s (sz=%ld)\n", pck_paths[i], sz);
#endif
if (sz > 0 && sz <= 4 * 1024 * 1024) {
uint8_t *buf = (uint8_t *)malloc((size_t)sz);
if (buf) {
size_t got = 0;
while (got < (size_t)sz) {
size_t chunk = (size_t)sz - got;
if (chunk > 65536) chunk = 65536;
size_t n = fread(buf + got, 1, chunk, f);
if (n == 0) break;
got += n;
}
fclose(f);
if (got == (size_t)sz) {
wii_set_embedded_pck(buf, (uint64_t)sz);
#ifdef WII_ENABLED
SYS_Report("[GODOT-WII-SDFIX2] Preloaded %s to %p (%ld bytes)\n", pck_paths[i], buf, sz);
static const char *cfg_cands[] = {
"wii_config.ini",
"sd:/apps/godot_wii/wii_config.ini",
"sd:/wii_config.ini",
};
for (int ci = 0; ci < 3; ci++) {
FILE *cf = fopen(cfg_cands[ci], "rb");
if (cf) {
fseek(cf, 0, SEEK_END);
long csz = ftell(cf);
fseek(cf, 0, SEEK_SET);
if (csz > 0 && csz < 16384) {
char *cbuf = (char *)malloc((size_t)csz + 1);
if (cbuf) {
size_t cgot = fread(cbuf, 1, (size_t)csz, cf);
cbuf[cgot] = '\0';
wii_set_embedded_cfg(cbuf, (uint32_t)cgot);
SYS_Report("[GODOT-WII-SDFIX2] Preloaded %s (%u bytes)\n", cfg_cands[ci], (unsigned)cgot);
}
}
fclose(cf);
break;
}
}
// Keep FAT mounted so user:// saves and streamed assets remain accessible at runtime.
SYS_Report("[GODOT-WII-SDFIX2] Preloaded PCK into RAM; keeping FAT mounted for user:// and streaming\n");
#endif
return "wii_mem2.pck";
}
free(buf);
} else {
fclose(f);
}
} else {
fclose(f);
#ifdef WII_ENABLED
SYS_Report("[GODOT-WII] Streaming %s from SD/USB (sz=%ld)\n", pck_paths[i], sz);
#endif
}
return pck_paths[i];
}
}
#ifdef WII_ENABLED
	// Fallback: scan sd:/pcks/*, usb:/pcks/*, sd:/apps/*, usb:/apps/* for game.pck
	// (handles Dolphin / direct .dol launch where argv[0] has no parent folder).
	static char scanned_pck[256];
	static const char *scan_roots[] = { "sd:/pcks", "usb:/pcks", "sd:/apps", "usb:/apps" };
	for (int r = 0; r < 4; r++) {
		DIR *d = opendir(scan_roots[r]);
		if (!d) {
			continue;
		}
		struct dirent *ent = nullptr;
		while ((ent = readdir(d)) != nullptr) {
			if (ent->d_name[0] == '.') {
				continue;
			}
			snprintf(scanned_pck, sizeof(scanned_pck), "%s/%s/game.pck", scan_roots[r], ent->d_name);
			FILE *f = fopen(scanned_pck, "rb");
			if (f) {
				fseek(f, 0, SEEK_END);
				long sz = ftell(f);
				fclose(f);
				closedir(d);
				SYS_Report("[GODOT-WII] Found %s via directory scan, streaming from SD/USB (sz=%ld)\n", scanned_pck, sz);
				return scanned_pck;
			}
		}
		closedir(d);
	}
#endif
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
	__exception_setreload(5);
	SYS_Report("[GODOT-WII] main() entered A1=%p..%p A2=%p..%p\n",
			SYS_GetArena1Lo(), SYS_GetArena1Hi(), SYS_GetArena2Lo(), SYS_GetArena2Hi());
	// Reserve GX FIFO in MEM1 before heap fills it (real Wii PI FIFO needs MEM1).
	{
		uintptr_t a1hi = (uintptr_t)SYS_GetArena1Hi() & ~(uintptr_t)31u;
		uintptr_t a1lo = ((uintptr_t)SYS_GetArena1Lo() + 31u) & ~(uintptr_t)31u;
		if (a1hi > a1lo + WII_DEFAULT_FIFO_SIZE + 512u * 1024u) {
			uintptr_t fifo_addr = (a1hi - WII_DEFAULT_FIFO_SIZE) & ~(uintptr_t)31u;
			SYS_SetArena1Hi((void *)fifo_addr);
			godot_wii_set_mem1_fifo((void *)fifo_addr);
			SYS_Report("[GODOT-WII] Reserved MEM1 GX FIFO at %p\n", (void *)fifo_addr);
		}
	}
#endif
	OS_Wii os;

	// Detect PCK BEFORE carving the MEM2 large-alloc pool so an embedded
	// WPCK/WPKZ/WCFG at 0x92000000 is never clobbered by Arena2Hi reallocation.
	const char *pck = _detect_pck((argc > 0 && argv) ? argv[0] : nullptr);

#ifdef WII_ENABLED
	// Carve dedicated 8MB MEM2 pool exclusively for >=128KB allocations.
	{
		uintptr_t a2hi = (uintptr_t)SYS_GetArena2Hi() & ~(uintptr_t)31u;
		uintptr_t a2lo = ((uintptr_t)SYS_GetArena2Lo() + 31u) & ~(uintptr_t)31u;
		size_t want_pool = 8u * 1024u * 1024u;
		if (a2hi > a2lo + want_pool + 20u * 1024u * 1024u) {
			uintptr_t pool_addr = (a2hi - want_pool) & ~(uintptr_t)31u;
			SYS_SetArena2Hi((void *)pool_addr);
			godot_wii_init_large_pool((void *)pool_addr, a2hi - pool_addr);
			SYS_Report("[GODOT-WII] Reserved %.2fMB MEM2 large-alloc pool at %p\n",
					(double)(a2hi - pool_addr) / 1048576.0, (void *)pool_addr);
		}
	}
#endif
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

	int start_ret = Main::start();
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] Main::start() returned %d (pool_free=%u)\n", start_ret, (unsigned)godot_wii_large_pool_free_bytes());
#endif
	if (start_ret == EXIT_SUCCESS) {
#ifdef WII_ENABLED
		SYS_Report("[GODOT-WII] Main::start() OK, entering os.run()\n");
#endif
		os.run();
	}

	Main::cleanup();
#ifdef WII_ENABLED
	WPAD_Shutdown();
	_return_to_hbc();
#endif
	return 0;
}
