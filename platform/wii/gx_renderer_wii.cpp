/**************************************************************************/
/*  gx_renderer_wii.cpp                                                   */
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

#ifdef WII_ENABLED
#include <ogc/lwp_watchdog.h>
#include <unistd.h>
#endif

#include "platform_config.h"

#include <cmath>
#include <cstring>
#include <malloc.h>

GXRendererWii::~GXRendererWii() {
	shutdown();
}

void GXRendererWii::_apply_quality_preset() {
	switch (config.preset) {
		case QUALITY_PERFORMANCE:
			config.max_texture_size = 256;
			config.enable_dither = false;
			config.nearest_filtering = false;
			break;
		case QUALITY_BALANCED:
			config.max_texture_size = 256;
			config.enable_dither = false;
			config.nearest_filtering = false;
			break;
		case QUALITY_RETRO:
			config.max_texture_size = 256;
			config.enable_dither = false;
			config.nearest_filtering = false;
			break;
	}
}

Color GXRendererWii::_apply_tonemap_srgb(const Color &p_hdr) const {
	// Match Godot's tonemap_inc.glsl curves + exposure
	float e = MAX(0.01f, tonemap.exposure);
	float r = MAX(0.0f, p_hdr.r * e);
	float g = MAX(0.0f, p_hdr.g * e);
	float b = MAX(0.0f, p_hdr.b * e);

	auto map_ch = [&](float x) -> float {
		switch (tonemap.mode) {
			case 1: { // REINHARDT
				float w2 = MAX(0.1f, tonemap.white * tonemap.white);
				return (x * (1.0f + x / w2)) / (1.0f + x);
			}
			case 2: { // FILMIC
				auto f = [](float v) {
					v *= 2.0f;
					return ((v * (0.22f * v + 0.03f) + 0.002f) / (v * (0.22f * v + 0.30f) + 0.06f)) - (0.01f / 0.30f);
				};
				float ws = MAX(0.001f, f(MAX(1.0f, tonemap.white)));
				return CLAMP(f(x) / ws, 0.0f, 1.0f);
			}
			case 3: { // ACES
				float v = x * 1.6f;
				return CLAMP((v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f), 0.0f, 1.0f);
			}
			case 4: { // AGX
				float v = x * 1.15f;
				return CLAMP(v / (v + 0.35f) * 1.25f, 0.0f, 1.0f);
			}
			default: // LINEAR
				return CLAMP(x, 0.0f, 1.0f);
		}
	};

	Color out(map_ch(r), map_ch(g), map_ch(b), p_hdr.a);
	return _adjust_color(out);
}

Color GXRendererWii::_adjust_color(const Color &p_c) const {
	if (!tonemap.adj_enabled) {
		return p_c;
	}
	float r = p_c.r * tonemap.brightness;
	float g = p_c.g * tonemap.brightness;
	float b = p_c.b * tonemap.brightness;
	r = (r - 0.5f) * tonemap.contrast + 0.5f;
	g = (g - 0.5f) * tonemap.contrast + 0.5f;
	b = (b - 0.5f) * tonemap.contrast + 0.5f;
	float lum = r * 0.2126f + g * 0.7152f + b * 0.0722f;
	r = lum + (r - lum) * tonemap.saturation;
	g = lum + (g - lum) * tonemap.saturation;
	b = lum + (b - lum) * tonemap.saturation;
	return Color(CLAMP(r, 0.0f, 1.0f), CLAMP(g, 0.0f, 1.0f), CLAMP(b, 0.0f, 1.0f), p_c.a);
}

#ifdef WII_ENABLED
struct WiiGpuPool {
	struct Block {
		uint32_t size;
		uint32_t is_free;
		Block *prev;
		Block *next;
		uint32_t pad[4];
	};
	static_assert(sizeof(Block) == 32, "WiiGpuPool::Block must be 32 bytes for GX DMA alignment");

	uint8_t *base = nullptr;
	size_t capacity = 0;
	size_t used_bytes = 0;
	Block *head = nullptr;

	void init(void *p_mem, size_t p_bytes) {
		uintptr_t addr = ((uintptr_t)p_mem + 31u) & ~(uintptr_t)31u;
		uintptr_t end = ((uintptr_t)p_mem + p_bytes) & ~(uintptr_t)31u;
		if (end <= addr + sizeof(Block) * 2u) {
			base = nullptr;
			capacity = 0;
			used_bytes = 0;
			head = nullptr;
			return;
		}
		base = (uint8_t *)addr;
		capacity = (size_t)(end - addr);
		used_bytes = 0;
		head = (Block *)base;
		head->size = (uint32_t)(capacity - sizeof(Block));
		head->is_free = 1;
		head->prev = nullptr;
		head->next = nullptr;
	}

	bool owns(const void *p_ptr) const {
		return base && (const uint8_t *)p_ptr >= base && (const uint8_t *)p_ptr < (base + capacity);
	}

	void *alloc(size_t p_bytes) {
		if (!head || p_bytes == 0) {
			return nullptr;
		}
		size_t need = (p_bytes + 31u) & ~(size_t)31u;
		Block *best = nullptr;
		for (Block *b = head; b; b = b->next) {
			if (b->is_free && b->size >= need) {
				if (!best || b->size < best->size) {
					best = b;
					if (b->size == need) {
						break;
					}
				}
			}
		}
		if (!best) {
			return nullptr;
		}
		if (best->size >= need + sizeof(Block) + 32u) {
			Block *rem = (Block *)((uint8_t *)best + sizeof(Block) + need);
			rem->size = best->size - (uint32_t)need - (uint32_t)sizeof(Block);
			rem->is_free = 1;
			rem->prev = best;
			rem->next = best->next;
			if (rem->next) {
				rem->next->prev = rem;
			}
			best->next = rem;
			best->size = (uint32_t)need;
		}
		best->is_free = 0;
		used_bytes += best->size;
		return (uint8_t *)best + sizeof(Block);
	}

	void free_ptr(void *p_ptr) {
		if (!owns(p_ptr)) {
			return;
		}
		Block *b = (Block *)((uint8_t *)p_ptr - sizeof(Block));
		if (b->is_free) {
			return;
		}
		b->is_free = 1;
		used_bytes = (used_bytes >= b->size) ? (used_bytes - b->size) : 0;
		if (b->next && b->next->is_free) {
			Block *n = b->next;
			b->size += (uint32_t)sizeof(Block) + n->size;
			b->next = n->next;
			if (b->next) {
				b->next->prev = b;
			}
		}
		if (b->prev && b->prev->is_free) {
			Block *p = b->prev;
			p->size += (uint32_t)sizeof(Block) + b->size;
			p->next = b->next;
			if (p->next) {
				p->next->prev = p;
			}
		}
	}
};

static WiiGpuPool g_tex_pool;
static WiiGpuPool g_mesh_pool;

static inline void _wii_free_tex_buf(void *p_buf) {
	if (!p_buf) return;
	if (g_tex_pool.owns(p_buf)) {
		g_tex_pool.free_ptr(p_buf);
	} else if (g_mesh_pool.owns(p_buf)) {
		g_mesh_pool.free_ptr(p_buf);
	} else {
		free(p_buf);
	}
}

static volatile u32 g_vi_retrace_count = 0;
static void _wii_vi_retrace_cb(u32 p_count) {
	g_vi_retrace_count = p_count;
}
static void *g_reserved_mem1_fifo = nullptr;
static bool g_fifo_is_mem1 = false;
static int g_overscan_pad_x = 16;
static int g_overscan_pad_y = 14;
extern "C" void godot_wii_set_mem1_fifo(void *p_ptr) {
	g_reserved_mem1_fifo = p_ptr;
}
#endif

bool GXRendererWii::initialize(const Config &p_config) {
	if (initialized) {
		return true;
	}

	config = p_config;
	_apply_quality_preset();

#ifdef WII_ENABLED
	VIDEO_Init();
	rmode = VIDEO_GetPreferredMode(nullptr);
	if (rmode == nullptr) {
		return false;
	}

	// fill 16:9 monitor edge-to-edge on real wii
	if (CONF_GetAspectRatio() == CONF_ASPECT_16_9) {
		config.widescreen_16_9 = true;
	}
	if (config.widescreen_16_9) {
		rmode->viWidth = 720;
		rmode->viXOrigin = 0;
	}

	config.width = rmode->fbWidth;
	config.height = rmode->efbHeight;

	xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	// Carve dedicated MEM1 texture pool (1T-SRAM) leaving 256KB headroom in MEM1.
	if (!g_tex_pool.base) {
		uintptr_t a1lo = ((uintptr_t)SYS_GetArena1Lo() + 31u) & ~(uintptr_t)31u;
		uintptr_t a1hi = (uintptr_t)SYS_GetArena1Hi() & ~(uintptr_t)31u;
		if (a1hi > a1lo + 512u * 1024u) {
			size_t take = (size_t)(a1hi - a1lo) - 256u * 1024u;
			SYS_SetArena1Lo((void *)(a1lo + take));
			g_tex_pool.init((void *)a1lo, take);
		}
	}
	// Carve dedicated 7.5MB GPU mesh pool from the TOP of MEM2 so GPU meshes never fragment newlib's malloc heap.
	if (!g_mesh_pool.base) {
		uintptr_t a2lo = ((uintptr_t)SYS_GetArena2Lo() + 31u) & ~(uintptr_t)31u;
		uintptr_t a2hi = (uintptr_t)SYS_GetArena2Hi() & ~(uintptr_t)31u;
		size_t want = 2560u * 1024u;
		if (a2hi > a2lo + want + 8u * 1024u * 1024u) {
			uintptr_t pool_start = (a2hi - want) & ~(uintptr_t)31u;
			SYS_SetArena2Hi((void *)pool_start);
			g_mesh_pool.init((void *)pool_start, a2hi - pool_start);
		}
	}
	SYS_Report("[WII-GPU-POOL] tex_mem1=%.2fMB mesh_mem2=%.2fMB\n",
			(double)g_tex_pool.capacity / 1048576.0, (double)g_mesh_pool.capacity / 1048576.0);
	VIDEO_Configure(rmode);
	VIDEO_SetPostRetraceCallback(_wii_vi_retrace_cb);
	VIDEO_SetNextFramebuffer(xfb[active_fb]);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (rmode->viTVMode & VI_NON_INTERLACE) {
		VIDEO_WaitVSync();
	}

	if (g_reserved_mem1_fifo) {
		gp_fifo = g_reserved_mem1_fifo;
		g_fifo_is_mem1 = true;
	} else {
		gp_fifo = memalign(WII_DMA_ALIGN, WII_DEFAULT_FIFO_SIZE);
		g_fifo_is_mem1 = false;
	}
	memset(gp_fifo, 0, WII_DEFAULT_FIFO_SIZE);
	// evict fifo from L1 cache before GX_Init so write-gather pipe never corrupts it
	DCFlushRange(gp_fifo, WII_DEFAULT_FIFO_SIZE);
	DCInvalidateRange(gp_fifo, WII_DEFAULT_FIFO_SIZE);
	GX_Init(gp_fifo, WII_DEFAULT_FIFO_SIZE);

	GXColor bg = {
		(u8)(CLAMP(clear_color.r, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(clear_color.g, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(clear_color.b, 0.0f, 1.0f) * 255.0f),
		0xff
	};
	GX_SetCopyClear(bg, GX_MAX_Z24);

	GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
	f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
	u32 xfb_height = GX_SetDispCopyYScale(yscale);
	GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
	GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
	GX_SetDispCopyDst(rmode->fbWidth, xfb_height);
	// 480p sharp (no blur), 480i clean 3-tap deflicker (no 7-tap vaseline blur)
	static u8 vf_480i[7] = { 0, 0, 12, 40, 12, 0, 0 };
	bool is_prog = (rmode->viTVMode & VI_NON_INTERLACE) != 0;
	GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, is_prog ? GX_FALSE : GX_TRUE, is_prog ? rmode->vfilter : vf_480i);
	GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));

	// 24-bit color + Z in EFB with hardware dither
	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetDither(GX_TRUE);
	GX_SetCullMode(GX_CULL_BACK);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	GX_SetDispCopyGamma(GX_GM_1_0);

	guOrtho(projection_2d, 0.0f, (f32)config.height, 0.0f, (f32)config.width, 0.0f, 300.0f);

const size_t sh_bytes = (size_t)SHADOW_MAP_SIZE * (size_t)SHADOW_MAP_SIZE;
shadow_tex_buf = (uint8_t *)memalign(WII_DMA_ALIGN, sh_bytes);
if (shadow_tex_buf) {
memset(shadow_tex_buf, 0xFF, sh_bytes); DCFlushRange(shadow_tex_buf, sh_bytes);
GX_InitTexObj(&shadow_tex_obj, shadow_tex_buf, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
GX_InitTexObjLOD(&shadow_tex_obj, GX_NEAR, GX_NEAR, 0.f, 0.f, 0.f, GX_FALSE, GX_FALSE, GX_ANISO_1);
}
	shadow_ramp_buf = (uint8_t *)memalign(WII_DMA_ALIGN, 256 * 4);
	if (shadow_ramp_buf) {
		for (int y = 0; y < 4; y++) {
			for (int x = 0; x < 256; x++) {
				int tx = x >> 3;
				int bx = x & 7;
				shadow_ramp_buf[tx * 32 + y * 8 + bx] = (u8)x;
			}
		}
		DCFlushRange(shadow_ramp_buf, 256 * 4);
		GX_InitTexObj(&shadow_ramp_obj, shadow_ramp_buf, 256, 4, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
		GX_InitTexObjLOD(&shadow_ramp_obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
	}
	normal_light_buf = (uint8_t *)memalign(WII_DMA_ALIGN, 64 * 64);
	if (normal_light_buf) {
		for (int y = 0; y < 64; y++) {
			float ny = ((float)y / 63.0f) * 2.0f - 1.0f;
			for (int x = 0; x < 64; x++) {
				float nx = ((float)x / 63.0f) * 2.0f - 1.0f;
				float nz = Math::sqrt(MAX(0.0f, 1.0f - MIN(1.0f, nx * nx + ny * ny)));
				// Directional hemisphere + highlight response for GX indirect bump mapping
				float val = CLAMP(0.45f + 0.55f * (nz * 0.85f + (-ny) * 0.35f + nx * 0.25f), 0.20f, 1.0f);
				int tx = x >> 3;
				int ty = y >> 2;
				int bx = x & 7;
				int by = y & 3;
				normal_light_buf[(ty * 8 + tx) * 32 + by * 8 + bx] = (u8)(val * 255.0f);
			}
		}
		DCFlushRange(normal_light_buf, 64 * 64);
		GX_InitTexObj(&normal_light_obj, normal_light_buf, 64, 64, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
	}

	_setup_gx_vertex_formats();
	_setup_gx_fog();
#endif

	initialized = true;
	return true;
}

static uint64_t g_last_bound_tex_key = 0;
static bool g_gpu_frame_pending = false;
static GXRendererWii::GpuMesh g_trash_a[128], g_trash_b[128];
static int g_trash_prev_n = 0, g_trash_cur_n = 0, g_trash_flip = 0;

static inline void _drain_trash_buf(GXRendererWii::GpuMesh *p_buf, int &r_n) {
#ifdef WII_ENABLED
if (r_n > 0) GX_InvVtxCache();
#endif
for (int i = 0; i < r_n; i++) {
GXRendererWii::free_gpu_mesh(p_buf[i]);
}
r_n = 0;
}
static bool g_last_bound_tex_nearest = false;
static int g_last_cull_mode = -1, g_last_fog_disabled = -1, g_vtx_layout = -1;
static bool g_idx_state_valid = false; static uint64_t g_idx_tex = 0; static u8 g_idx_flags = 0;
static const void *g_arr_pos = nullptr, *g_arr_nrm = nullptr, *g_arr_uv = nullptr; static u32 g_last_mat_rgba = 0xFFFFFFFFu;
static uint32_t g_uploads_since_mallinfo = 0;
static size_t g_cached_free_mem2 = 64 * 1024 * 1024;
#ifdef WII_ENABLED
static inline void _set_vtx_layout(int p_l) {
if (p_l == g_vtx_layout) return;
g_vtx_layout = p_l; GX_ClearVtxDesc(); GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
if (p_l == 1) return;
if (p_l == 0) GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT); GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
}
#endif
void GXRendererWii::_setup_gx_vertex_formats() {
#ifdef WII_ENABLED
g_vtx_layout = -1; _set_vtx_layout(0);
GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_POS, GX_POS_XY, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT2, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_POS, GX_POS_XYZ, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_POS, GX_POS_XYZ, GX_S16, 15); GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6); GX_SetVtxAttrFmt(GX_VTXFMT4, GX_VA_TEX0, GX_TEX_ST, GX_S16, 9);
GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_POS, GX_POS_XYZ, GX_S16, 15); GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6); GX_SetVtxAttrFmt(GX_VTXFMT5, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_POS, GX_POS_XYZ, GX_F32, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 6); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0); GX_SetVtxAttrFmt(GX_VTXFMT6, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
GX_SetNumChans(1); GX_SetNumTexGens(1);
GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0); GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
#endif
}
void GXRendererWii::_setup_gx_fog() {
#ifdef WII_ENABLED
if (!config.enable_fog) {
GXColor z = { 0, 0, 0, 0 }; GX_SetFog(GX_FOG_NONE, 0.f, 1.f, cam_near, cam_far, z);
cached_fog_valid = true; cached_fog_type = GX_FOG_NONE; cached_fog_color = z; g_last_fog_disabled = 1; return;
}
if (!cached_fog_valid) {
Color fc = _apply_tonemap_srgb(config.fog_color.srgb_to_linear());
cached_fog_color = { (u8)(CLAMP(fc.r,0.f,1.f)*255.f), (u8)(CLAMP(fc.g,0.f,1.f)*255.f), (u8)(CLAMP(fc.b,0.f,1.f)*255.f), 255 };
cached_fog_type = config.fog_exponential ? GX_FOG_PERSP_EXP : GX_FOG_PERSP_LIN;
cached_fog_start = MAX(cam_near, config.fog_start); cached_fog_end = MAX(config.fog_start + 1.f, config.fog_end);
cached_fog_valid = true;
}
GX_SetFog(cached_fog_type, cached_fog_start, cached_fog_end, cam_near, cam_far, cached_fog_color); g_last_fog_disabled = 0;
#endif
}

#ifdef WII_ENABLED
static inline void _load_fast_nrm_mtx(Mtx p_mv, const Basis &p_b) {
	// Fast path for rigid / uniformly-scaled transforms (99%+ of game meshes):
	// avoids full 3x3 cofactor inverse-transpose on the Broadway PPC 750CL CPU.
	float l0 = p_b.rows[0][0] * p_b.rows[0][0] + p_b.rows[1][0] * p_b.rows[1][0] + p_b.rows[2][0] * p_b.rows[2][0];
	float l1 = p_b.rows[0][1] * p_b.rows[0][1] + p_b.rows[1][1] * p_b.rows[1][1] + p_b.rows[2][1] * p_b.rows[2][1];
	float l2 = p_b.rows[0][2] * p_b.rows[0][2] + p_b.rows[1][2] * p_b.rows[1][2] + p_b.rows[2][2] * p_b.rows[2][2];
	float d01 = Math::abs(l0 - l1);
	float d02 = Math::abs(l0 - l2);
	if (l0 > 1e-6f && d01 <= l0 * 0.02f && d02 <= l0 * 0.02f) {
		GX_LoadNrmMtxImm(p_mv, GX_PNMTX0);
	} else {
		Mtx nrm;
		if (guMtxInvXpose(p_mv, nrm)) {
			GX_LoadNrmMtxImm(nrm, GX_PNMTX0);
		} else {
			GX_LoadNrmMtxImm(p_mv, GX_PNMTX0);
		}
	}
}
#endif

bool GXRendererWii::upload_texture(uint64_t p_key, const Ref<Image> &p_image) {
if (p_key == 0 || p_image.is_null() || p_image->is_empty()) return false;
if (TexEntry *ex = texture_cache.getptr(p_key)) { ex->last_used_frame = frame_counter; return true; }
const uint32_t max_entries = 48;
bool is_font = (p_key & 0xF000000000000000ULL) == 0xF000000000000000ULL;
#ifdef WII_ENABLED
uintptr_t a2hi = (uintptr_t)SYS_GetArena2Hi(), a2lo = (uintptr_t)SYS_GetArena2Lo();
size_t a2av = (a2hi > a2lo) ? (size_t)(a2hi - a2lo) : 0;
if (a2av >= 2 * 1024 * 1024) {
g_cached_free_mem2 = a2av;
} else if (g_uploads_since_mallinfo == 0 || g_uploads_since_mallinfo >= 128) {
struct mallinfo mi = mallinfo();
g_cached_free_mem2 = a2av + ((mi.fordblks > 0) ? (size_t)mi.fordblks : 0);
g_uploads_since_mallinfo = 1;
} else { g_uploads_since_mallinfo++; }
size_t free_m = g_cached_free_mem2;
bool low_m = (free_m < 8*1024*1024), crit_m = (free_m < 4*1024*1024);
#else
bool low_m = false, crit_m = false;
#endif
uint32_t tgt = crit_m ? 16 : (low_m ? 32 : max_entries);
while (texture_cache.size() >= max_entries || ((low_m || crit_m) && texture_cache.size() > tgt)) {
auto best = texture_cache.end(); uint32_t best_f = 0xFFFFFFFFu;
for (auto it = texture_cache.begin(); it != texture_cache.end(); ++it) {
if ((it->key & 0xF000000000000000ULL) == 0xF000000000000000ULL) continue;
if (it->value.last_used_frame == frame_counter) continue;
if (best == texture_cache.end() || it->value.last_used_frame < best_f) { best = it; best_f = it->value.last_used_frame; }
}
if (best == texture_cache.end()) break;
if (best->key == g_last_bound_tex_key) g_last_bound_tex_key = 0;
#ifdef WII_ENABLED
free_m += best->value.bytes; g_cached_free_mem2 = free_m;
#endif
if (best->value.buffer) {
#ifdef WII_ENABLED
_wii_free_tex_buf(best->value.buffer);
#else
free(best->value.buffer);
#endif
}
texture_cache.remove(best);
if (!(low_m || crit_m)) break;
#ifdef WII_ENABLED
low_m = (free_m < 8*1024*1024); crit_m = (free_m < 4*1024*1024);
if (!low_m && !crit_m && texture_cache.size() < max_entries) break;
tgt = crit_m ? 16 : (low_m ? 32 : max_entries);
#endif
}
bool was_cmp = p_image->is_compressed(), needs_mod = was_cmp || p_image->get_format() != Image::FORMAT_RGBA8;
int bmax = config.max_texture_size > 0 ? config.max_texture_size : 256;
int max_dim = is_font ? 256 : (crit_m ? MIN(bmax, 128) : bmax);
int ow = p_image->get_width(), oh = p_image->get_height();
if (ow > max_dim || oh > max_dim || (ow & 3) || (oh & 3)) needs_mod = true;
#ifdef WII_ENABLED
if (needs_mod) {
size_t minf = is_font ? (256*1024) : (1024*1024);
if (g_cached_free_mem2 < minf) { struct mallinfo mi = mallinfo(); g_cached_free_mem2 = a2av + ((mi.fordblks > 0) ? (size_t)mi.fordblks : 0); if (g_cached_free_mem2 < minf) return false; }
}
#endif
Ref<Image> img;
if ((ow > max_dim || oh > max_dim) && p_image->has_mipmaps()) {
int mw = ow, mh = oh, mip = 0, mm = p_image->get_mipmap_count();
while (mip < mm && (mw > max_dim || mh > max_dim)) { mw = MAX(4, mw >> 1); mh = MAX(4, mh >> 1); mip++; }
int64_t ofs = 0, sz = 0; int tw = mw, th = mh; p_image->get_mipmap_offset_size_and_dimensions(mip, ofs, sz, tw, th);
Vector<uint8_t> raw = p_image->get_data(), mb;
if (ofs < 0 || sz <= 0 || ofs + sz > raw.size() || mb.resize(sz) != OK) return false;
memcpy(mb.ptrw(), raw.ptr() + ofs, sz); img = Image::create_from_data(tw, th, false, p_image->get_format(), mb);
} else if (was_cmp && (int64_t)ow * (int64_t)oh > 512LL * 512LL) { return false; }
else { img = needs_mod ? Ref<Image>(p_image->duplicate()) : p_image; }
if (img.is_null() || img->is_empty() || (was_cmp && img->decompress() != OK)) return false;
int w = img->get_width(), h = img->get_height();
if (w > max_dim || h > max_dim) { if (w >= h) { h = MAX(4, (h*max_dim)/w); w = max_dim; } else { w = MAX(4, (w*max_dim)/h); h = max_dim; } }
w = MAX(4, (w + 3) & ~3); h = MAX(4, (h + 3) & ~3);
if (w != img->get_width() || h != img->get_height()) {
if (img->has_mipmaps()) img->clear_mipmaps();
img->resize(w, h, Image::INTERPOLATE_BILINEAR);
if (img->get_width() != w || img->get_height() != h) return false;
}
if (img->get_format() != Image::FORMAT_RGBA8) {
if (img->has_mipmaps()) img->clear_mipmaps();
img->convert(Image::FORMAT_RGBA8);
if (img->get_format() != Image::FORMAT_RGBA8) return false;
}
if (img->get_data().is_empty()) return false;
const uint8_t *src = img->get_data().ptr();
if (!src || img->get_data().size() < w * h * 4) return false;
bool is_op = !is_font, smooth_a = false;
if (is_op) { size_t n = (size_t)w * (size_t)h; for (size_t pi = 0; pi < n; pi++) { uint8_t a = src[pi*4+3]; if (a < 250) { is_op = false; if (a > 24 && a < 230) { smooth_a = true; break; } } } }
bool use_5a3 = (!is_font && !is_op && (!smooth_a || is_performance_preset() || low_m || crit_m));
bool use_mips = (!is_font && !config.nearest_filtering && w >= 8 && h >= 8 && ((w & (w - 1)) == 0) && ((h & (h - 1)) == 0));
int mip_levels = 1;
size_t bpp = (is_op || is_font || use_5a3) ? 2u : 4u;
size_t bsz = (size_t)w * (size_t)h * bpp;
if (use_mips) {
	int mw = w, mh = h;
	while (mw >= 8 && mh >= 8) {
		mw >>= 1; mh >>= 1;
		bsz += (size_t)mw * (size_t)mh * bpp;
		mip_levels++;
	}
}
uint8_t *dst = nullptr;
#ifdef WII_ENABLED
WiiGpuPool *tpool = g_tex_pool.base ? &g_tex_pool : (g_mesh_pool.base ? &g_mesh_pool : nullptr);
if (tpool) {
	dst = (uint8_t *)tpool->alloc(bsz);
	while (!dst && !texture_cache.is_empty()) {
		auto best = texture_cache.end(); uint32_t best_f = 0xFFFFFFFFu;
		for (auto it = texture_cache.begin(); it != texture_cache.end(); ++it) {
			if ((it->key & 0xF000000000000000ULL) == 0xF000000000000000ULL) continue;
			if (it->value.last_used_frame == frame_counter) continue;
			if (best == texture_cache.end() || it->value.last_used_frame < best_f) { best = it; best_f = it->value.last_used_frame; }
		}
		if (best == texture_cache.end()) break;
		if (best->key == g_last_bound_tex_key) g_last_bound_tex_key = 0;
		_wii_free_tex_buf(best->value.buffer);
		texture_cache.remove(best);
		dst = (uint8_t *)tpool->alloc(bsz);
	}
}
if (!dst) {
	dst = (uint8_t *)memalign(WII_DMA_ALIGN, bsz);
	if (dst) g_cached_free_mem2 = (g_cached_free_mem2 > bsz) ? (g_cached_free_mem2 - bsz) : 0;
}
if (!dst) return false;
#else
dst = (uint8_t *)memalign(WII_DMA_ALIGN, bsz); if (!dst) return false;
#endif
uint8_t *out = dst;
auto swizzle_lvl = [&](const uint8_t *p_src, int p_w, int p_h) {
for (int by = 0; by < p_h; by += 4) for (int bx = 0; bx < p_w; bx += 4) {
if (is_font) { for (int y=0;y<4;y++){ const uint8_t *r=p_src+(((by+y)*p_w+bx)*4); for(int x=0;x<4;x++,r+=4){ *out++=r[3]; *out++=(uint8_t)(((unsigned)r[0]*77u+(unsigned)r[1]*150u+(unsigned)r[2]*29u)>>8); } } }
else if (is_op) { for (int y=0;y<4;y++){ const uint8_t *r=p_src+(((by+y)*p_w+bx)*4); for(int x=0;x<4;x++,r+=4){ uint16_t c=(uint16_t)(((r[0]&0xF8u)<<8)|((r[1]&0xFCu)<<3)|(r[2]>>3)); *out++=(uint8_t)(c>>8); *out++=(uint8_t)(c&0xFF); } } }
else if (use_5a3) { for (int y=0;y<4;y++){ const uint8_t *r=p_src+(((by+y)*p_w+bx)*4); for(int x=0;x<4;x++,r+=4){ uint16_t c=(r[3]>=224)?(uint16_t)(0x8000u|((r[0]&0xF8u)<<7)|((r[1]&0xF8u)<<2)|(r[2]>>3)):(uint16_t)(((r[3]>>5)<<12)|((r[0]&0xF0u)<<4)|(r[1]&0xF0u)|(r[2]>>4)); *out++=(uint8_t)(c>>8); *out++=(uint8_t)(c&0xFF); } } }
else { for (int y=0;y<4;y++){ const uint8_t *r=p_src+(((by+y)*p_w+bx)*4); for(int x=0;x<4;x++,r+=4){ *out++=r[3]; *out++=r[0]; } } for (int y=0;y<4;y++){ const uint8_t *r=p_src+(((by+y)*p_w+bx)*4); for(int x=0;x<4;x++,r+=4){ *out++=r[1]; *out++=r[2]; } } }
}
};
swizzle_lvl(src, w, h);
if (use_mips && mip_levels > 1) {
	// build hardware mipmaps with 2x2 box filter for trilinear + 4x aniso
	Vector<uint8_t> cur_buf, nxt_buf;
	int cw = w, ch = h;
	const uint8_t *csrc = src;
	for (int ml = 1; ml < mip_levels; ml++) {
		int nw = cw >> 1, nh = ch >> 1;
		if (nxt_buf.resize(nw * nh * 4) != OK) { use_mips = false; break; }
		uint8_t *nd = nxt_buf.ptrw();
		for (int y = 0; y < nh; y++) {
			const uint8_t *r0 = csrc + (size_t)(y * 2) * (size_t)cw * 4u;
			const uint8_t *r1 = r0 + (size_t)cw * 4u;
			uint8_t *row = nd + (size_t)y * (size_t)nw * 4u;
			for (int x = 0; x < nw; x++) {
				const uint8_t *p00 = r0 + x * 8, *p01 = p00 + 4;
				const uint8_t *p10 = r1 + x * 8, *p11 = p10 + 4;
				for (int c = 0; c < 4; c++) {
					row[x * 4 + c] = (uint8_t)(((unsigned)p00[c] + p01[c] + p10[c] + p11[c] + 2u) >> 2);
				}
			}
		}
		swizzle_lvl(nd, nw, nh);
		cur_buf = nxt_buf;
		csrc = cur_buf.ptr();
		cw = nw; ch = nh;
	}
}
TexEntry e; e.buffer = dst; e.width = w; e.height = h; e.bytes = (uint32_t)bsz; e.last_used_frame = frame_counter;
#ifdef WII_ENABLED
DCFlushRange(dst, bsz);
u8 wrap = is_font ? GX_CLAMP : GX_REPEAT, fmt = is_font ? GX_TF_IA8 : (is_op ? GX_TF_RGB565 : (use_5a3 ? GX_TF_RGB5A3 : GX_TF_RGBA8));
if (use_mips && mip_levels > 1) {
	GX_InitTexObj(&e.tex_obj, dst, (u16)w, (u16)h, fmt, wrap, wrap, GX_TRUE);
	GX_InitTexObjLOD(&e.tex_obj, GX_LIN_MIP_LIN, GX_LINEAR, 0.0f, (f32)(mip_levels - 1), -0.5f, GX_FALSE, GX_TRUE, GX_ANISO_4);
} else {
	GX_InitTexObj(&e.tex_obj, dst, (u16)w, (u16)h, fmt, wrap, wrap, GX_FALSE);
	GX_InitTexObjFilterMode(&e.tex_obj, (!is_font && config.nearest_filtering) ? GX_NEAR : GX_LINEAR, (!is_font && config.nearest_filtering) ? GX_NEAR : GX_LINEAR);
	GX_InitTexObjMaxAniso(&e.tex_obj, GX_ANISO_1);
}
GX_InitTexObj(&e.tex_obj_near, dst, (u16)w, (u16)h, fmt, wrap, wrap, GX_FALSE);
GX_InitTexObjFilterMode(&e.tex_obj_near, GX_NEAR, GX_NEAR);
GX_InitTexObjMaxAniso(&e.tex_obj_near, GX_ANISO_1);
#endif
texture_cache[p_key] = e; return true;
}

void GXRendererWii::clear_textures() {
	for (KeyValue<uint64_t, TexEntry> &E : texture_cache) {
		if (E.value.buffer) {
#ifdef WII_ENABLED
			_wii_free_tex_buf(E.value.buffer);
#else
			free(E.value.buffer);
#endif
			E.value.buffer = nullptr;
		}
	}
	texture_cache.clear();
	g_last_bound_tex_key = 0;
	g_uploads_since_mallinfo = 0;
}

size_t GXRendererWii::purge_textures_for_oom(size_t p_target_bytes) {
	size_t freed = 0;
	while (!texture_cache.is_empty() && (p_target_bytes == 0 || freed < p_target_bytes)) {
		auto best = texture_cache.end();
		uint32_t best_f = 0xFFFFFFFFu;
		for (auto it = texture_cache.begin(); it != texture_cache.end(); ++it) {
			if ((it->key & 0xF000000000000000ULL) == 0xF000000000000000ULL) {
				continue;
			}
			if (best == texture_cache.end() || it->value.last_used_frame < best_f) {
				best = it;
				best_f = it->value.last_used_frame;
			}
		}
		if (best == texture_cache.end()) {
			break;
		}
		if (best->key == g_last_bound_tex_key) {
			g_last_bound_tex_key = 0;
		}
		freed += best->value.bytes;
		if (best->value.buffer) {
#ifdef WII_ENABLED
			_wii_free_tex_buf(best->value.buffer);
#else
			free(best->value.buffer);
#endif
		}
		texture_cache.remove(best);
	}
#ifdef WII_ENABLED
	g_cached_free_mem2 += freed;
#endif
	return freed;
}

void GXRendererWii::_bind_texture(uint64_t p_key, bool p_nearest) {
#ifdef WII_ENABLED
	if (p_key != 0) {
		TexEntry *te = texture_cache.getptr(p_key);
		if (te) {
			te->last_used_frame = frame_counter;
			if (p_key != g_last_bound_tex_key || p_nearest != g_last_bound_tex_nearest) {
				GX_LoadTexObj(p_nearest ? &te->tex_obj_near : &te->tex_obj, GX_TEXMAP0);
				g_last_bound_tex_key = p_key;
				g_last_bound_tex_nearest = p_nearest;
			}
			GX_SetNumTexGens(1);
			GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
			GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
			GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
			return;
		}
	}
	g_last_bound_tex_key = 0;
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
#endif
}

void GXRendererWii::_upload_spec_shininess(float p_sh) {
#ifdef WII_ENABLED
if (Math::abs(p_sh - last_spec_shininess) < 1.5f) return;
last_spec_shininess = p_sh; float sh = CLAMP(p_sh, 4.f, 128.f);
const u8 ids[4] = { GX_LIGHT4, GX_LIGHT5, GX_LIGHT6, GX_LIGHT7 };
for (int i = 0; i < 4; i++) { if (!spec_cache[i].valid) continue; GXLightObj sp = {}; GX_InitLightColor(&sp, spec_cache[i].color); GX_InitSpecularDir(&sp, spec_cache[i].dir_v.x, spec_cache[i].dir_v.y, spec_cache[i].dir_v.z); GX_InitLightShininess(&sp, sh); GX_LoadLightObj(&sp, ids[i]); }
#endif
}
void GXRendererWii::_upload_gx_lights() {
#ifdef WII_ENABLED
active_light_mask = 0; active_spec_mask = 0; last_spec_shininess = -1.f; frame_has_local_light = false;
for (int i = 0; i < 4; i++) spec_cache[i].valid = false;
int count = MIN((int)frame_lights.size(), 4);
const u8 lids[4] = { GX_LIGHT0, GX_LIGHT1, GX_LIGHT2, GX_LIGHT3 }, sids[4] = { GX_LIGHT4, GX_LIGHT5, GX_LIGHT6, GX_LIGHT7 };
if (count == 0) {
GXLightObj l = {}; guVector pin = { 250.f, 800.f, 450.f }, lp; guVecMultiplySR(view_matrix, &pin, &lp);
GX_InitLightPos(&l, lp.x, lp.y, lp.z); GX_InitLightDir(&l, 0.f, 0.f, -1.f);
GX_InitLightColor(&l, (GXColor){ 130, 130, 135, 255 }); GX_InitLightAttn(&l, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f);
GX_LoadLightObj(&l, GX_LIGHT0); active_light_mask = GX_LIGHT0; return;
}
for (int i = 0; i < count; i++) {
const LightInfo &li = frame_lights[i]; GXLightObj l = {};
Color lf = _apply_tonemap_srgb(li.color * CLAMP(li.energy, 0.f, 8.f) * 0.42f);
GX_InitLightColor(&l, (GXColor){ (u8)(CLAMP(lf.r,0.f,1.f)*255.f), (u8)(CLAMP(lf.g,0.f,1.f)*255.f), (u8)(CLAMP(lf.b,0.f,1.f)*255.f), 255 });
if (li.type == LIGHT_DIRECTIONAL) {
guVector pin = { -li.direction.x*10000.f, -li.direction.y*10000.f, -li.direction.z*10000.f }, lp; guVecMultiplySR(view_matrix, &pin, &lp);
GX_InitLightPos(&l, lp.x, lp.y, lp.z); GX_InitLightDir(&l, 0.f, 0.f, -1.f); GX_InitLightAttn(&l, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f);
} else if (li.type == LIGHT_OMNI) {
frame_has_local_light = true; guVector pin = { li.position.x, li.position.y, li.position.z }, lp; guVecMultiply(view_matrix, &pin, &lp);
GX_InitLightPos(&l, lp.x, lp.y, lp.z); GX_InitLightDir(&l, 0.f, 0.f, -1.f); GX_InitLightAttnA(&l, 1.f, 0.f, 0.f); GX_InitLightDistAttn(&l, MAX(0.5f, li.range), 0.5f, GX_DA_MEDIUM);
} else {
frame_has_local_light = true; guVector pin = { li.position.x, li.position.y, li.position.z }, lp, din = { li.direction.x, li.direction.y, li.direction.z }, ld;
guVecMultiply(view_matrix, &pin, &lp); guVecMultiplySR(view_matrix, &din, &ld); guVecNormalize(&ld);
GX_InitLightPos(&l, lp.x, lp.y, lp.z); GX_InitLightDir(&l, ld.x, ld.y, ld.z);
GX_InitLightSpot(&l, CLAMP(li.spot_angle_deg, 5.f, 89.f), GX_SP_COS); GX_InitLightDistAttn(&l, MAX(0.5f, li.range), 0.5f, GX_DA_MEDIUM);
}
GX_LoadLightObj(&l, lids[i]); active_light_mask |= lids[i];
if (li.specular > 0.01f && !is_performance_preset()) {
active_spec_mask |= sids[i]; Color sc = _apply_tonemap_srgb(li.color * CLAMP(li.energy, 0.f, 4.f));
spec_cache[i].color = { (u8)(CLAMP(sc.r,0.f,1.f)*255.f), (u8)(CLAMP(sc.g,0.f,1.f)*255.f), (u8)(CLAMP(sc.b,0.f,1.f)*255.f), 255 };
guVector di = { li.direction.x, li.direction.y, li.direction.z };
if (li.type == LIGHT_OMNI) { Vector3 d = (camera_world_pos - li.position).normalized(); di = { -d.x, -d.y, -d.z }; }
guVecMultiplySR(view_matrix, &di, &spec_cache[i].dir_v); guVecNormalize(&spec_cache[i].dir_v); spec_cache[i].valid = true;
}
}

	// Hardware hemisphere sky fill on a free light slot so top/sides/bottom shading matches Godot's sky ambient
	if (count < 4) {
		GXLightObj hemi = {};
		guVector hpos_in = { 0.0f, 10000.0f, 2500.0f };
		guVector hpos;
		guVecMultiplySR(view_matrix, &hpos_in, &hpos);
		Color hc = _apply_tonemap_srgb(ambient_color * 0.44f);
		GX_InitLightColor(&hemi, (GXColor){ (u8)(CLAMP(hc.r, 0.0f, 1.0f) * 255.0f), (u8)(CLAMP(hc.g, 0.0f, 1.0f) * 255.0f), (u8)(CLAMP(hc.b, 0.0f, 1.0f) * 255.0f), 255 });
		GX_InitLightPos(&hemi, hpos.x, hpos.y, hpos.z);
		GX_InitLightDir(&hemi, 0.0f, 0.0f, -1.0f);
		GX_InitLightAttn(&hemi, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
		GX_LoadLightObj(&hemi, lids[count]);
		active_light_mask |= lids[count];
	}
#endif
}

void GXRendererWii::shutdown() {
	if (!initialized) {
		return;
	}
	clear_textures();
#ifdef WII_ENABLED
GX_DrawDone();
g_gpu_frame_pending = false;
_drain_trash_buf(g_trash_flip ? g_trash_b : g_trash_a, g_trash_prev_n);
_drain_trash_buf(g_trash_flip ? g_trash_a : g_trash_b, g_trash_cur_n);
if (shadow_tex_buf) { free(shadow_tex_buf); shadow_tex_buf = nullptr; }
	if (shadow_ramp_buf) { free(shadow_ramp_buf); shadow_ramp_buf = nullptr; }
	if (normal_light_buf) { free(normal_light_buf); normal_light_buf = nullptr; }
	if (gp_fifo) {
		if (!g_fifo_is_mem1) {
			free(gp_fifo);
		}
		gp_fifo = nullptr;
	}
#endif
	initialized = false;
}

void GXRendererWii::set_quality_preset(QualityPreset p_preset) {
	config.preset = p_preset;
	_apply_quality_preset();
	if (initialized) {
		_setup_gx_fog();
	}
}

void GXRendererWii::set_widescreen(bool p_enabled) {
	config.widescreen_16_9 = p_enabled;
#ifdef WII_ENABLED
	if (initialized && rmode) {
		if (p_enabled) {
			rmode->viWidth = 720;
			rmode->viXOrigin = 0;
		} else {
			rmode->viWidth = 640;
			u16 max_w = ((rmode->viTVMode >> 2) == VI_PAL) ? VI_MAX_WIDTH_PAL : VI_MAX_WIDTH_NTSC;
			rmode->viXOrigin = (max_w - rmode->viWidth) / 2;
		}
		VIDEO_Configure(rmode);
		VIDEO_Flush();
	}
#endif
}

void GXRendererWii::set_2d_overscan_padding(int p_pad_x, int p_pad_y) {
#ifdef WII_ENABLED
	g_overscan_pad_x = CLAMP(p_pad_x, 0, 80);
	g_overscan_pad_y = CLAMP(p_pad_y, 0, 60);
#endif
}

Vector2i GXRendererWii::get_2d_overscan_padding() const {
#ifdef WII_ENABLED
	return Vector2i(g_overscan_pad_x, g_overscan_pad_y);
#else
	return Vector2i(16, 14);
#endif
}

void GXRendererWii::set_vfilter_enabled(bool p_enabled) {
#ifdef WII_ENABLED
	if (initialized && rmode) {
		static u8 vf_3tap[7] = { 0, 0, 12, 40, 12, 0, 0 };
		GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, p_enabled ? GX_TRUE : GX_FALSE, vf_3tap);
	}
#endif
}

void GXRendererWii::set_dither_enabled(bool p_enabled) {
#ifdef WII_ENABLED
	if (initialized) {
		GX_SetDither(p_enabled ? GX_TRUE : GX_FALSE);
	}
#endif
}

void GXRendererWii::set_clear_color(const Color &p_color) {
	clear_color = p_color;
#ifdef WII_ENABLED
	if (initialized) {
		Color c = _apply_tonemap_srgb(clear_color);
		GXColor bg = {
			(u8)(CLAMP(c.r, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(c.g, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(c.b, 0.0f, 1.0f) * 255.0f),
			0xff
		};
		GX_SetCopyClear(bg, GX_MAX_Z24);
	}
#endif
}

void GXRendererWii::set_fog(bool p_enabled, float p_start, float p_end, const Color &p_color, bool p_exponential) {
	config.enable_fog = p_enabled;
	config.fog_exponential = p_exponential;
	config.fog_start = p_start;
	config.fog_end = p_end;
	config.fog_color = p_color;
	if (initialized) {
		_setup_gx_fog();
	}
}

void GXRendererWii::begin_frame() {
frame_counter++; simple_material_valid = false;
g_last_bound_tex_key = 0; g_last_cull_mode = -1; g_last_fog_disabled = -1; g_vtx_layout = -1; g_idx_state_valid = false; g_arr_pos = g_arr_nrm = g_arr_uv = nullptr; g_last_mat_rgba = 0xFFFFFFFFu;
#ifdef WII_ENABLED
if (g_gpu_frame_pending) { GX_WaitDrawDone(); g_gpu_frame_pending = false; }
{
GXRendererWii::GpuMesh *prev = g_trash_flip ? g_trash_b : g_trash_a;
if (g_trash_prev_n > 0) {
_drain_trash_buf(prev, g_trash_prev_n);
g_arr_pos = g_arr_nrm = g_arr_uv = nullptr;
}
g_trash_prev_n = g_trash_cur_n;
g_trash_cur_n = 0;
g_trash_flip ^= 1;
}
	GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1); GX_SetScissor(0, 0, (u32)rmode->fbWidth, (u32)rmode->efbHeight);
#endif
}

void GXRendererWii::end_frame() {
#ifdef WII_ENABLED
	static u32 last_retrace = 0;
	active_fb ^= 1;
	GX_SetColorUpdate(GX_TRUE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	// wait for copy before flipping xfb, only wait vsync if retrace didnt already tick
	GX_DrawDone();
	g_gpu_frame_pending = false;
	VIDEO_SetNextFramebuffer(xfb[active_fb]);
	VIDEO_Flush();
	u32 cur_retrace = g_vi_retrace_count;
	if (cur_retrace == last_retrace) {
		VIDEO_WaitVSync();
		cur_retrace = g_vi_retrace_count;
	}
	last_retrace = cur_retrace;
#endif
}

void GXRendererWii::begin_shadow_pass(const Transform3D &p_cam, const Vector3 &p_ldir, float p_ext) {
shadow_active = false; shadow_pass_open = false; shadow_caster_count = 0;
if (!config.enable_3d || is_performance_preset() || !shadow_tex_buf || !shadow_ramp_buf) return;
#ifdef WII_ENABLED
shadow_half_extent = MAX(4.f, p_ext); shadow_near = 1.f; shadow_far = 65.f;
Vector3 ld = p_ldir.length_squared() > 0.0001f ? p_ldir.normalized() : Vector3(0.f,-1.f,0.f);
Vector3 focus = p_cam.origin - p_cam.basis.get_column(2) * (shadow_half_extent * 0.45f);
Vector3 up = (Math::abs(ld.y) > 0.98f) ? Vector3(0.f,0.f,1.f) : Vector3(0.f,1.f,0.f);
shadow_light_view = Transform3D(Basis::looking_at(ld, up), focus - ld * 30.f).affine_inverse();
Mtx44 sp; guOrtho(sp, shadow_half_extent, -shadow_half_extent, -shadow_half_extent, shadow_half_extent, shadow_near, shadow_far);
GX_LoadProjectionMtx(sp, GX_ORTHOGRAPHIC); GX_SetViewport(0.f, 0.f, (f32)SHADOW_MAP_SIZE, (f32)SHADOW_MAP_SIZE, 0.f, 1.f); GX_SetScissor(0, 0, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);
GX_SetColorUpdate(GX_FALSE); GX_SetAlphaUpdate(GX_FALSE); GX_SetZCompLoc(GX_TRUE); GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE); GX_SetCullMode(GX_CULL_FRONT); g_last_cull_mode = GX_CULL_FRONT;
GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR); GX_SetNumChans(1); GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
GX_SetNumTexGens(0); GX_SetNumIndStages(0); GX_SetNumTevStages(1); GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR); GX_SetCurrentMtx(GX_PNMTX0); _set_vtx_layout(1); shadow_pass_open = true;
#endif
}
void GXRendererWii::draw_shadow_caster_3d(const Transform3D &p_m, const Vector<Vertex3D> &p_v) {
if (!shadow_pass_open || !config.enable_3d || p_v.is_empty()) return;
#ifdef WII_ENABLED
shadow_caster_count++; Transform3D x = shadow_light_view * p_m; const Basis &b = x.basis; const Vector3 &o = x.origin;
Mtx mv = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } };
GX_LoadPosMtxImm(mv, GX_PNMTX0); _set_vtx_layout(1); const Vertex3D *vp = p_v.ptr(); int tot = p_v.size();
for (int off = 0; off < tot; off += 12000) { int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, GX_VTXFMT1, (u16)cnt); for (int i=off;i<off+cnt;i++) GX_Position3f32(vp[i].position.x,vp[i].position.y,vp[i].position.z); GX_End(); }
#endif
}
void GXRendererWii::draw_shadow_caster_indexed_3d(const Transform3D &p_m, const Vector<Vector3> &p_pos, const PackedInt32Array *p_idx) {
if (!shadow_pass_open || !config.enable_3d || p_pos.is_empty() || !p_idx || p_idx->is_empty()) return;
#ifdef WII_ENABLED
shadow_caster_count++; Transform3D x = shadow_light_view * p_m; const Basis &b = x.basis; const Vector3 &o = x.origin;
Mtx mv = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } };
GX_LoadPosMtxImm(mv, GX_PNMTX0); _set_vtx_layout(1); int vc = p_pos.size(), tot = (p_idx->size()/3)*3; const Vector3 *pp = p_pos.ptr(); const int32_t *ip = p_idx->ptr();
for (int off = 0; off < tot; off += 12000) { int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, GX_VTXFMT1, (u16)cnt); for (int i=off;i<off+cnt;i++) { int k=ip[i]; if((unsigned)k>=(unsigned)vc) k=0; GX_Position3f32(pp[k].x,pp[k].y,pp[k].z); } GX_End(); }
#endif
}
void GXRendererWii::draw_shadow_caster_indexed16_3d(const Transform3D &p_m, const Vector<Vector3> &p_pos, const Vector<uint16_t> *p_idx16) {
if (!shadow_pass_open || !config.enable_3d || p_pos.is_empty() || !p_idx16 || p_idx16->is_empty()) return;
#ifdef WII_ENABLED
shadow_caster_count++; Transform3D x = shadow_light_view * p_m; const Basis &b = x.basis; const Vector3 &o = x.origin;
Mtx mv = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } };
GX_LoadPosMtxImm(mv, GX_PNMTX0); _set_vtx_layout(1); int vc = p_pos.size(), tot = (p_idx16->size()/3)*3; const Vector3 *pp = p_pos.ptr(); const uint16_t *ip = p_idx16->ptr();
for (int off = 0; off < tot; off += 12000) { int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, GX_VTXFMT1, (u16)cnt); for (int i=off;i<off+cnt;i++) { unsigned k=ip[i]; if(k>=(unsigned)vc) k=0; GX_Position3f32(pp[k].x,pp[k].y,pp[k].z); } GX_End(); }
#endif
}

void GXRendererWii::end_shadow_pass() {
if (!shadow_pass_open) return; shadow_pass_open = false;
#ifdef WII_ENABLED
if (shadow_tex_buf && shadow_caster_count > 0) { GX_SetTexCopySrc(0,0,SHADOW_MAP_SIZE,SHADOW_MAP_SIZE); GX_SetTexCopyDst(SHADOW_MAP_SIZE,SHADOW_MAP_SIZE,GX_TF_Z8,GX_FALSE); GX_CopyTex(shadow_tex_buf,GX_TRUE); GX_PixModeSync(); GX_InvalidateTexAll(); shadow_active = true; }
GX_SetViewport(0.f,0.f,(f32)rmode->fbWidth,(f32)rmode->efbHeight,0.f,1.f); GX_SetScissor(0,0,(u32)rmode->fbWidth,(u32)rmode->efbHeight);
GX_SetColorUpdate(GX_TRUE); GX_SetAlphaUpdate(GX_TRUE); GX_SetNumTexGens(1); g_last_cull_mode = -1; g_last_fog_disabled = -1; _set_vtx_layout(0);
#endif
}

void GXRendererWii::begin_3d(const Transform3D &p_camera_transform, float p_fov_deg, float p_near, float p_far, bool p_ortho, float p_ortho_size, bool p_keep_width) {
	simple_material_valid = false;
	if (!config.enable_3d) {
		return;
	}
#ifdef WII_ENABLED
	f32 aspect = config.widescreen_16_9 ? (16.0f / 9.0f) : (4.0f / 3.0f);
	cam_near = MAX(0.02f, p_near);
	cam_far = MAX(cam_near + 1.0f, p_far);

	if (p_ortho) {
		float half_h = p_keep_width ? (p_ortho_size * 0.5f / aspect) : (p_ortho_size * 0.5f);
		float half_w = half_h * aspect;
		guOrtho(projection_3d, half_h, -half_h, -half_w, half_w, cam_near, cam_far);
		GX_LoadProjectionMtx(projection_3d, GX_ORTHOGRAPHIC);
	} else {
		float fovy = p_fov_deg;
		if (p_keep_width) {
			float rad = Math::deg_to_rad(p_fov_deg * 0.5f);
			fovy = Math::rad_to_deg(2.0f * Math::atan(Math::tan(rad) / aspect));
		}
		guPerspective(projection_3d, CLAMP(fovy, 5.0f, 170.0f), aspect, cam_near, cam_far);
		GX_LoadProjectionMtx(projection_3d, GX_PERSPECTIVE);
	}

	Vector3 eye = p_camera_transform.origin;
	camera_world_pos = eye;
	camera_world_basis = p_camera_transform.basis;
	Vector3 forward = -p_camera_transform.basis.get_column(2);
	Vector3 up = p_camera_transform.basis.get_column(1);
	guVector g_eye = { eye.x, eye.y, eye.z };
	guVector g_look = { eye.x + forward.x, eye.y + forward.y, eye.z + forward.z };
	guVector g_up = { up.x, up.y, up.z };
	guLookAt(view_matrix, &g_eye, &g_up, &g_look);

	guVector z_eye = { 0.0f, 0.0f, 0.0f };
	guVector z_look = { forward.x, forward.y, forward.z };
	guLookAt(view_rot_only, &z_eye, &g_up, &z_look);

	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetColorUpdate(GX_TRUE);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetCullMode(GX_CULL_BACK); g_last_cull_mode = GX_CULL_BACK; g_idx_state_valid = false; g_arr_pos = g_arr_nrm = g_arr_uv = nullptr; g_last_mat_rgba = 0xFFFFFFFFu;
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR); cached_fog_valid = false;

	_upload_gx_lights();

	GX_SetNumChans(2);
	// Split ambient into ground base (66%) + overhead hemisphere fill (44% on free light slot) for Godot-like shading
	float base_amb_mul = (frame_lights.size() > 0 && frame_lights.size() < 4) ? 0.66f : 1.0f;
	Color amb_f = _apply_tonemap_srgb(ambient_color.srgb_to_linear() * base_amb_mul);
	GXColor amb = {
		(u8)(CLAMP(amb_f.r, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(amb_f.g, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(amb_f.b, 0.0f, 1.0f) * 255.0f),
		255
	};
	GX_SetChanAmbColor(GX_COLOR0A0, amb);
	GX_SetChanMatColor(GX_COLOR0A0, (GXColor){ 255, 255, 255, 255 });
	GX_SetChanAmbColor(GX_COLOR1A1, (GXColor){ 0, 0, 0, 0 });
	GX_SetChanMatColor(GX_COLOR1A1, (GXColor){ 0, 0, 0, 0 });
	GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, GX_AF_NONE);
	GX_SetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);

	_setup_gx_fog();
#endif
}

void GXRendererWii::draw_skybox() {
simple_material_valid = false; g_idx_state_valid = false; g_arr_pos = g_arr_nrm = g_arr_uv = nullptr; g_last_mat_rgba = 0xFFFFFFFFu; if (!config.enable_3d || sky_state.mode == SKY_NONE) return;
#ifdef WII_ENABLED
const Basis &b = sky_state.rotation;
Mtx sr = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],0.f }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],0.f }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],0.f } }, mv;
guMtxConcat(view_rot_only, sr, mv); GX_LoadPosMtxImm(mv, GX_PNMTX0);
GX_SetNumChans(1); GX_SetNumTevStages(1); GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
GX_SetZCompLoc(GX_TRUE); GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0); GX_SetColorUpdate(GX_TRUE); GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
GX_SetCullMode(GX_CULL_NONE); g_last_cull_mode = GX_CULL_NONE; GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
GXColor z = { 0,0,0,0 }; GX_SetFog(GX_FOG_NONE, 0.f, 1.f, cam_near, cam_far, z); g_last_fog_disabled = 1;
bool has_tex = (sky_state.texture_key != 0 && texture_cache.getptr(sky_state.texture_key) != nullptr);
bool is_pano = (sky_state.mode == SKY_PANORAMA && has_tex), has_cov = (!is_pano && has_tex);
_bind_texture((is_pano || has_cov) ? sky_state.texture_key : 0, false); _set_vtx_layout(2);
bool has_sun = false; Vector3 sdir(0.f,0.5f,-0.866f); Color scol(1.f,0.98f,0.92f,1.f);
for (int i = 0; i < frame_lights.size(); i++) if (frame_lights[i].type == LIGHT_DIRECTIONAL) { has_sun = true; sdir = -frame_lights[i].direction.normalized(); scol = frame_lights[i].color * CLAMP(frame_lights[i].energy, 0.2f, 3.f); break; }
float isc = 0.6f / MAX(0.005f, sky_state.sky_curve), igc = 0.6f / MAX(0.005f, sky_state.ground_curve);
float smax = Math::cos(Math::deg_to_rad(CLAMP(sky_state.sun_angle_max_deg, 1.f, 90.f))), sdisk = Math::cos(Math::deg_to_rad(1.8f));
float isuc = 1.f / MAX(0.01f, sky_state.sun_curve), rad = CLAMP(cam_far * 0.65f, 30.f, 800.f);
Color cov = has_cov ? sky_state.cover_modulate.srgb_to_linear() : Color(1,1,1,1);
Color pcol = is_pano ? _apply_tonemap_srgb(Color(1,1,1,1) * sky_state.energy_multiplier) : Color(1,1,1,1);
auto eval_rgb = [&](const Vector3 &d, u8 &o0, u8 &o1, u8 &o2) {
if (is_pano) { o0=(u8)(pcol.r*255.f); o1=(u8)(pcol.g*255.f); o2=(u8)(pcol.b*255.f); return; }
float vy = CLAMP(d.y, -1.f, 1.f); Color c;
if (vy >= 0.f) {
c = sky_state.sky_top_color.lerp(sky_state.sky_horizon_color, CLAMP(Math::pow(1.f - vy, isc), 0.f, 1.f)) * sky_state.sky_energy;
if (has_sun) { float sa = sdir.dot(d); if (sa > sdisk) c = scol; else if (sa > smax) c = c.lerp(scol, CLAMP(Math::pow(1.f - (sdisk - sa) / MAX(0.0001f, sdisk - smax), isuc), 0.f, 1.f)); }
} else c = sky_state.ground_bottom_color.lerp(sky_state.ground_horizon_color, CLAMP(Math::pow(1.f + vy, igc), 0.f, 1.f)) * sky_state.ground_energy;
c = c.srgb_to_linear() * sky_state.energy_multiplier; if (has_cov) c = c * cov; c = _apply_tonemap_srgb(c);
o0=(u8)(CLAMP(c.r,0.f,1.f)*255.f); o1=(u8)(CLAMP(c.g,0.f,1.f)*255.f); o2=(u8)(CLAMP(c.b,0.f,1.f)*255.f);
};
const int SU = 16, SV = 8; static bool ready = false; static float su[SU+1], ssx[SU+1], scz[SU+1], sv[SV+1], sy[SV+1], sr_[SV+1];
if (!ready) {
for (int i=0;i<=SU;i++){ float u=(float)i/SU,a=u*(float)(Math::PI*2.0); su[i]=u; ssx[i]=Math::sin(a); scz[i]=-Math::cos(a); }
for (int j=0;j<=SV;j++){ float v=(float)j/SV,a=v*(float)Math::PI; sv[j]=v; sy[j]=Math::cos(a); sr_[j]=Math::sin(a); }
ready = true;
}
u8 pr[SU+1], pg[SU+1], pb[SU+1], cr[SU+1], cg[SU+1], cb[SU+1]; bool uni = (!has_sun && !is_pano);
auto fill = [&](int j, u8 *r, u8 *g, u8 *bl) {
if (uni) { u8 r0,g0,b0; eval_rgb(Vector3(sr_[j],sy[j],0.f), r0,g0,b0); for (int i=0;i<=SU;i++){r[i]=r0;g[i]=g0;bl[i]=b0;} }
else for (int i=0;i<=SU;i++) eval_rgb(Vector3(sr_[j]*ssx[i],sy[j],sr_[j]*scz[i]), r[i],g[i],bl[i]);
};
fill(0, pr, pg, pb);
for (int j = 0; j < SV; j++) {
fill(j + 1, cr, cg, cb); float y0=sy[j]*rad,r0=sr_[j]*rad,y1=sy[j+1]*rad,r1=sr_[j+1]*rad,v0=sv[j],v1=sv[j+1];
GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT3, (u16)((SU+1)*2));
for (int i = 0; i <= SU; i++) { GX_Position3f32(r0*ssx[i],y0,r0*scz[i]); GX_Color4u8(pr[i],pg[i],pb[i],255); GX_TexCoord2f32(su[i],v0); GX_Position3f32(r1*ssx[i],y1,r1*scz[i]); GX_Color4u8(cr[i],cg[i],cb[i],255); GX_TexCoord2f32(su[i],v1); }
GX_End(); memcpy(pr,cr,sizeof(pr)); memcpy(pg,cg,sizeof(pg)); memcpy(pb,cb,sizeof(pb));
}
GX_SetNumChans(2); _setup_gx_fog();
#endif
}

void GXRendererWii::_submit_verts(const Vector<Vertex3D> &p_v, const MaterialState &p_m) {
#ifdef WII_ENABLED
Color alb = _adjust_color(p_m.albedo); bool uxf = (p_m.uv_scale != Vector2(1.f,1.f) || p_m.uv_offset != Vector2(0.f,0.f));
u8 br=(u8)(CLAMP(alb.r,0.f,1.f)*255.f), bg=(u8)(CLAMP(alb.g,0.f,1.f)*255.f), bb=(u8)(CLAMP(alb.b,0.f,1.f)*255.f), ba=(u8)(CLAMP(alb.a,0.f,1.f)*255.f);
bool nrm = !p_m.unshaded; _set_vtx_layout(nrm ? 0 : 2); u8 vf = nrm ? GX_VTXFMT0 : GX_VTXFMT3;
const Vertex3D *vp = p_v.ptr(); int tot = p_v.size();
for (int off = 0; off < tot; off += 12000) {
int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, vf, (u16)cnt);
if (!p_m.use_vertex_color && !uxf && !p_m.uv1_triplanar) {
if (nrm) for (int i=off;i<off+cnt;i++){ const Vertex3D &v=vp[i]; GX_Position3f32(v.position.x,v.position.y,v.position.z); GX_Normal3f32(v.normal.x,v.normal.y,v.normal.z); GX_Color4u8(br,bg,bb,ba); GX_TexCoord2f32(v.uv.x,v.uv.y); }
else for (int i=off;i<off+cnt;i++){ const Vertex3D &v=vp[i]; GX_Position3f32(v.position.x,v.position.y,v.position.z); GX_Color4u8(br,bg,bb,ba); GX_TexCoord2f32(v.uv.x,v.uv.y); }
} else {
for (int i = off; i < off + cnt; i++) {
const Vertex3D &v = vp[i]; float tu, tv;
if (p_m.uv1_triplanar) {
Vector3 tp = p_m.uv1_world_triplanar ? current_model_xform.xform(v.position) : v.position;
Vector3 tn = p_m.uv1_world_triplanar ? current_model_xform.basis.xform(v.normal) : v.normal;
float ax=Math::abs(tn.x), ay=Math::abs(tn.y), az=Math::abs(tn.z);
if (ay>=ax && ay>=az) { tu=tp.x*p_m.uv_scale.x+p_m.uv_offset.x; tv=tp.z*p_m.uv_scale.y+p_m.uv_offset.y; }
else if (ax>=az) { tu=tp.z*p_m.uv_scale.x+p_m.uv_offset.x; tv=-tp.y*p_m.uv_scale.y+p_m.uv_offset.y; }
else { tu=tp.x*p_m.uv_scale.x+p_m.uv_offset.x; tv=-tp.y*p_m.uv_scale.y+p_m.uv_offset.y; }
} else { tu = uxf ? (v.uv.x*p_m.uv_scale.x+p_m.uv_offset.x) : v.uv.x; tv = uxf ? (v.uv.y*p_m.uv_scale.y+p_m.uv_offset.y) : v.uv.y; }
GX_Position3f32(v.position.x,v.position.y,v.position.z); if (nrm) GX_Normal3f32(v.normal.x,v.normal.y,v.normal.z);
if (p_m.use_vertex_color) GX_Color4u8((u8)((((u32)v.r*br)+128u)*257u>>16),(u8)((((u32)v.g*bg)+128u)*257u>>16),(u8)((((u32)v.b*bb)+128u)*257u>>16),(u8)((((u32)v.a*ba)+128u)*257u>>16));
else GX_Color4u8(br,bg,bb,ba);
GX_TexCoord2f32(tu, tv);
}
}
GX_End();
}
#endif
}

static void _submit_indexed_verts(const Vector<Vector3> &p_pos, const Vector<Vector3> &p_norm, const PackedVector2Array *p_uvs, const PackedInt32Array *p_indices, const GXRendererWii::MaterialState &p_mat) {
#ifdef WII_ENABLED
int vcount = p_pos.size(); if (vcount == 0) return;
const Vector3 *pp = p_pos.ptr(); const Vector3 *np = (p_norm.size() == vcount) ? p_norm.ptr() : nullptr;
const Vector2 *uvp = (p_uvs && !p_uvs->is_empty()) ? p_uvs->ptr() : nullptr; int uvcount = uvp ? p_uvs->size() : 0;
const bool fast_uv = (uvp && uvcount >= vcount); const bool nrm = !p_mat.unshaded;
Color alb = p_mat.albedo; u8 cr=(u8)(CLAMP(alb.r,0.f,1.f)*255.f), cg=(u8)(CLAMP(alb.g,0.f,1.f)*255.f), cb=(u8)(CLAMP(alb.b,0.f,1.f)*255.f), ca=(u8)(CLAMP(alb.a,0.f,1.f)*255.f);
_set_vtx_layout(nrm ? 0 : 2); u8 vf = nrm ? GX_VTXFMT0 : GX_VTXFMT3;
if (p_indices && !p_indices->is_empty()) {
int tot = (p_indices->size() / 3) * 3; const int32_t *ip = p_indices->ptr();
for (int off = 0; off < tot; off += 12000) {
int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, vf, (u16)cnt);
if (nrm && np && !uvp) {
for (int i = off; i < off + cnt; i++) { int k = ip[i]; if ((unsigned)k >= (unsigned)vcount) k = 0; const Vector3 &p = pp[k]; const Vector3 &n = np[k]; GX_Position3f32(p.x,p.y,p.z); GX_Normal3f32(n.x,n.y,n.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(0.f,0.f); }
} else if (nrm && np && fast_uv) {
for (int i = off; i < off + cnt; i++) { int k = ip[i]; if ((unsigned)k >= (unsigned)vcount) k = 0; const Vector3 &p = pp[k]; const Vector3 &n = np[k]; const Vector2 &uv = uvp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Normal3f32(n.x,n.y,n.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(uv.x,uv.y); }
} else if (!nrm && !uvp) {
for (int i = off; i < off + cnt; i++) { int k = ip[i]; if ((unsigned)k >= (unsigned)vcount) k = 0; const Vector3 &p = pp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(0.f,0.f); }
} else if (!nrm && fast_uv) {
for (int i = off; i < off + cnt; i++) { int k = ip[i]; if ((unsigned)k >= (unsigned)vcount) k = 0; const Vector3 &p = pp[k]; const Vector2 &uv = uvp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(uv.x,uv.y); }
} else {
for (int i = off; i < off + cnt; i++) { int k = ip[i]; if ((unsigned)k >= (unsigned)vcount) k = 0; GX_Position3f32(pp[k].x,pp[k].y,pp[k].z); if(nrm){if(np) GX_Normal3f32(np[k].x,np[k].y,np[k].z); else GX_Normal3f32(0.f,1.f,0.f);} GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32((uvp&&k<uvcount)?uvp[k].x:0.f,(uvp&&k<uvcount)?uvp[k].y:0.f); }
}
GX_End();
}
} else {
int tot = (vcount / 3) * 3;
for (int off = 0; off < tot; off += 12000) {
int cnt = MIN(12000, tot - off); GX_Begin(GX_TRIANGLES, vf, (u16)cnt);
for (int i = off; i < off + cnt; i++) { GX_Position3f32(pp[i].x,pp[i].y,pp[i].z); if(nrm){if(np) GX_Normal3f32(np[i].x,np[i].y,np[i].z); else GX_Normal3f32(0.f,1.f,0.f);} GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32((uvp&&i<uvcount)?uvp[i].x:0.f,(uvp&&i<uvcount)?uvp[i].y:0.f); }
GX_End();
}
}
#endif
}

void GXRendererWii::draw_indexed_mesh_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const Vector<Vector3> &p_norm, const PackedVector2Array *p_uvs, const PackedInt32Array *p_indices, const MaterialState &p_mat) {
simple_material_valid = false;
if (!config.enable_3d || p_pos.is_empty()) return;
#ifdef WII_ENABLED
const Basis &b = p_model_transform.basis; const Vector3 &o = p_model_transform.origin;
Mtx model = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } }, mv;
guMtxConcat(view_matrix, model, mv); GX_LoadPosMtxImm(mv, GX_PNMTX0);
if (!p_mat.unshaded) _load_fast_nrm_mtx(mv, b);
bool neg_scale = (b.determinant() < 0.0f);
u8 idx_cull = (p_mat.cull_mode == 2) ? GX_CULL_NONE : ((p_mat.cull_mode == 1) ? (neg_scale ? GX_CULL_BACK : GX_CULL_FRONT) : (neg_scale ? GX_CULL_FRONT : GX_CULL_BACK));
if ((int)idx_cull != g_last_cull_mode) { GX_SetCullMode(idx_cull); g_last_cull_mode = (int)idx_cull; }
TexEntry *te_i = (p_mat.texture_key != 0) ? texture_cache.getptr(p_mat.texture_key) : nullptr;
u8 flags = (p_mat.unshaded ? 1 : 0) | (p_mat.transparent ? 2 : 0) | (te_i ? 4 : 0);
if (!g_idx_state_valid || g_idx_flags != flags || (te_i && g_idx_tex != p_mat.texture_key)) {
GX_SetZMode(GX_TRUE, GX_LEQUAL, p_mat.transparent ? GX_FALSE : GX_TRUE);
GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
GX_SetNumChans(1);
if (p_mat.unshaded) GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
else GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, frame_has_local_light ? GX_AF_SPOT : GX_AF_NONE);
GX_SetNumTevStages(1);
if (te_i) { GX_SetNumTexGens(1); GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY); _bind_texture(p_mat.texture_key); g_idx_tex = p_mat.texture_key; }
else { GX_SetNumTexGens(0); GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0); GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR); g_idx_tex = 0; }
g_idx_flags = flags; g_idx_state_valid = true;
}
_submit_indexed_verts(p_pos, p_norm, p_uvs, p_indices, p_mat);
#endif
}

void GXRendererWii::draw_indexed_mesh_compact_3d(const Transform3D &p_m, const Vector<Vector3> &p_pos, const Vector<int8_t> *p_norm_s8, const PackedVector2Array *p_uvs, const Vector<uint16_t> *p_idx16, const PackedInt32Array *p_idx32, const MaterialState &p_mat) {
simple_material_valid = false;
if (!config.enable_3d || p_pos.is_empty()) return;
#ifdef WII_ENABLED
const Basis &b = p_m.basis; const Vector3 &o = p_m.origin;
Mtx model = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } }, mv;
guMtxConcat(view_matrix, model, mv); GX_LoadPosMtxImm(mv, GX_PNMTX0);
if (!p_mat.unshaded) _load_fast_nrm_mtx(mv, b);
bool neg_scale = (b.determinant() < 0.0f);
u8 idx_cull = (p_mat.cull_mode == 2) ? GX_CULL_NONE : ((p_mat.cull_mode == 1) ? (neg_scale ? GX_CULL_BACK : GX_CULL_FRONT) : (neg_scale ? GX_CULL_FRONT : GX_CULL_BACK));
if ((int)idx_cull != g_last_cull_mode) { GX_SetCullMode(idx_cull); g_last_cull_mode = (int)idx_cull; }
TexEntry *te_i = (p_mat.texture_key != 0) ? texture_cache.getptr(p_mat.texture_key) : nullptr;
u8 flags = (p_mat.unshaded ? 1 : 0) | (p_mat.transparent ? 2 : 0) | (te_i ? 4 : 0);
if (!g_idx_state_valid || g_idx_flags != flags || (te_i && g_idx_tex != p_mat.texture_key)) {
GX_SetZMode(GX_TRUE, GX_LEQUAL, p_mat.transparent ? GX_FALSE : GX_TRUE);
GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
GX_SetNumChans(1);
if (p_mat.unshaded) GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
else GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, frame_has_local_light ? GX_AF_SPOT : GX_AF_NONE);
GX_SetNumTevStages(1);
if (te_i) { GX_SetNumTexGens(1); GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY); _bind_texture(p_mat.texture_key); g_idx_tex = p_mat.texture_key; }
else { GX_SetNumTexGens(0); GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0); GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR); g_idx_tex = 0; }
g_idx_flags = flags; g_idx_state_valid = true;
}
int vc = p_pos.size(); const Vector3 *pp = p_pos.ptr();
const int8_t *ns = (p_norm_s8 && p_norm_s8->size() == vc * 3) ? p_norm_s8->ptr() : nullptr;
const Vector2 *uvp = (p_uvs && !p_uvs->is_empty()) ? p_uvs->ptr() : nullptr; int uvc = uvp ? p_uvs->size() : 0;
const bool fast_uv = (uvp && uvc >= vc), nrm = !p_mat.unshaded;
Color alb = p_mat.albedo; u8 cr=(u8)(CLAMP(alb.r,0.f,1.f)*255.f), cg=(u8)(CLAMP(alb.g,0.f,1.f)*255.f), cb=(u8)(CLAMP(alb.b,0.f,1.f)*255.f), ca=(u8)(CLAMP(alb.a,0.f,1.f)*255.f);
_set_vtx_layout(nrm ? 0 : 2); u8 vf = nrm ? GX_VTXFMT6 : GX_VTXFMT3;
auto emit_rng = [&](int cnt, auto get_k) {
GX_Begin(GX_TRIANGLES, vf, (u16)cnt);
if (nrm && ns && !uvp) {
for (int i=0;i<cnt;i++){ unsigned k=get_k(i); const Vector3 &p=pp[k]; const int8_t *n=ns+k*3; GX_Position3f32(p.x,p.y,p.z); GX_Normal3s8(n[0],n[1],n[2]); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(0.f,0.f); }
} else if (nrm && ns && fast_uv) {
for (int i=0;i<cnt;i++){ unsigned k=get_k(i); const Vector3 &p=pp[k]; const int8_t *n=ns+k*3; const Vector2 &uv=uvp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Normal3s8(n[0],n[1],n[2]); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(uv.x,uv.y); }
} else if (!nrm && !uvp) {
for (int i=0;i<cnt;i++){ unsigned k=get_k(i); const Vector3 &p=pp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(0.f,0.f); }
} else if (!nrm && fast_uv) {
for (int i=0;i<cnt;i++){ unsigned k=get_k(i); const Vector3 &p=pp[k]; const Vector2 &uv=uvp[k]; GX_Position3f32(p.x,p.y,p.z); GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32(uv.x,uv.y); }
} else {
for (int i=0;i<cnt;i++){ unsigned k=get_k(i); const Vector3 &p=pp[k]; GX_Position3f32(p.x,p.y,p.z); if(nrm){if(ns){const int8_t *n=ns+k*3;GX_Normal3s8(n[0],n[1],n[2]);}else GX_Normal3s8(0,64,0);} GX_Color4u8(cr,cg,cb,ca); GX_TexCoord2f32((uvp&&(int)k<uvc)?uvp[k].x:0.f,(uvp&&(int)k<uvc)?uvp[k].y:0.f); }
}
GX_End();
};
if (p_idx16 && !p_idx16->is_empty()) {
int tot = (p_idx16->size()/3)*3; const uint16_t *ip = p_idx16->ptr();
for (int off=0; off<tot; off+=12000) emit_rng(MIN(12000, tot-off), [&](int i){ unsigned k=ip[off+i]; return k<(unsigned)vc ? k : 0u; });
} else if (p_idx32 && !p_idx32->is_empty()) {
int tot = (p_idx32->size()/3)*3; const int32_t *ip = p_idx32->ptr();
for (int off=0; off<tot; off+=12000) emit_rng(MIN(12000, tot-off), [&](int i){ unsigned k=(unsigned)ip[off+i]; return k<(unsigned)vc ? k : 0u; });
} else {
int tot = (vc/3)*3;
for (int off=0; off<tot; off+=12000) emit_rng(MIN(12000, tot-off), [&](int i){ return (unsigned)(off+i); });
}
#endif
}

bool GXRendererWii::build_gpu_mesh(GpuMesh &r_out, const Vector<Vector3> &p_pos, const Vector<Vector3> *p_nrm, const PackedVector2Array *p_uv, const PackedInt32Array *p_idx, bool p_want_uv) {
free_gpu_mesh(r_out);
int vc = p_pos.size();
if (vc <= 0 || vc > 65535) return false;
const Vector3 *pp = p_pos.ptr();
int tot = (p_idx && !p_idx->is_empty()) ? (p_idx->size() / 3) * 3 : (vc / 3) * 3;
if (tot <= 0) return false;

bool has_nrm = (p_nrm && p_nrm->size() == vc);
bool has_uv = (p_want_uv && p_uv && p_uv->size() >= vc);
bool uv_f32 = false;
if (has_uv) {
const Vector2 *uvp = p_uv->ptr();
for (int i = 0; i < vc; i++) {
if (Math::abs(uvp[i].x) > 63.0f || Math::abs(uvp[i].y) > 63.0f) { uv_f32 = true; break; }
}
}
bool idx8 = (vc <= 255);
uint32_t batches = (uint32_t)((tot + 11999) / 12000);
uint32_t idx_stride = (uint32_t)(1 + (has_nrm ? 1 : 0) + (has_uv ? 1 : 0)) * (idx8 ? 1u : 2u);
size_t pos_sz = (((size_t)vc * 6u) + 31u) & ~31u;
size_t nrm_sz = has_nrm ? ((((size_t)vc * 3u) + 31u) & ~31u) : 0u;
size_t uv_sz = has_uv ? ((((size_t)vc * (uv_f32 ? 8u : 4u)) + 31u) & ~31u) : 0u;
size_t dl_sz = ((batches * 3u + (size_t)tot * idx_stride) + 31u) & ~31u;
size_t total_sz = pos_sz + nrm_sz + uv_sz + dl_sz;

uint8_t *blk = nullptr;
#ifdef WII_ENABLED
if (g_mesh_pool.base) {
	blk = (uint8_t *)g_mesh_pool.alloc(total_sz);
}
if (!blk) {
	blk = (uint8_t *)memalign(WII_DMA_ALIGN, total_sz);
}
#else
blk = (uint8_t *)memalign(WII_DMA_ALIGN, total_sz);
#endif
if (!blk) return false;
int16_t *ps = (int16_t *)blk;
int8_t *ns = has_nrm ? (int8_t *)(blk + pos_sz) : nullptr;
void *uvb = has_uv ? (void *)(blk + pos_sz + nrm_sz) : nullptr;
uint8_t *dl = blk + pos_sz + nrm_sz + uv_sz;

Vector3 mn = pp[0], mx = pp[0];
for (int i = 1; i < vc; i++) {
if (pp[i].x < mn.x) mn.x = pp[i].x; if (pp[i].x > mx.x) mx.x = pp[i].x;
if (pp[i].y < mn.y) mn.y = pp[i].y; if (pp[i].y > mx.y) mx.y = pp[i].y;
if (pp[i].z < mn.z) mn.z = pp[i].z; if (pp[i].z > mx.z) mx.z = pp[i].z;
}
Vector3 mid = (mn + mx) * 0.5f;
Vector3 hf(MAX(0.0001f, (mx.x - mn.x) * 0.5f), MAX(0.0001f, (mx.y - mn.y) * 0.5f), MAX(0.0001f, (mx.z - mn.z) * 0.5f));
float ix = 32767.0f / hf.x, iy = 32767.0f / hf.y, iz = 32767.0f / hf.z;
for (int i = 0; i < vc; i++) {
ps[i * 3 + 0] = (int16_t)CLAMP((int)((pp[i].x - mid.x) * ix), -32767, 32767);
ps[i * 3 + 1] = (int16_t)CLAMP((int)((pp[i].y - mid.y) * iy), -32767, 32767);
ps[i * 3 + 2] = (int16_t)CLAMP((int)((pp[i].z - mid.z) * iz), -32767, 32767);
}
if (has_nrm) {
const Vector3 *np = p_nrm->ptr();
for (int i = 0; i < vc; i++) {
ns[i * 3 + 0] = (int8_t)CLAMP((int)(np[i].x * 64.0f), -127, 127);
ns[i * 3 + 1] = (int8_t)CLAMP((int)(np[i].y * 64.0f), -127, 127);
ns[i * 3 + 2] = (int8_t)CLAMP((int)(np[i].z * 64.0f), -127, 127);
}
}
if (has_uv) {
const Vector2 *uvp = p_uv->ptr();
if (uv_f32) {
float *uf = (float *)uvb;
for (int i = 0; i < vc; i++) { uf[i * 2 + 0] = uvp[i].x; uf[i * 2 + 1] = uvp[i].y; }
} else {
int16_t *us = (int16_t *)uvb;
for (int i = 0; i < vc; i++) {
us[i * 2 + 0] = (int16_t)CLAMP((int)(uvp[i].x * 512.0f), -32767, 32767);
us[i * 2 + 1] = (int16_t)CLAMP((int)(uvp[i].y * 512.0f), -32767, 32767);
}
}
}

uint8_t vf = uv_f32 ? 5 : 4;
uint8_t *w = dl;
const int32_t *ip = (p_idx && !p_idx->is_empty()) ? p_idx->ptr() : nullptr;
for (int off = 0; off < tot; off += 12000) {
int cnt = MIN(12000, tot - off);
*w++ = (uint8_t)(0x90u | vf);
*w++ = (uint8_t)(cnt >> 8);
*w++ = (uint8_t)(cnt & 0xFF);
for (int i = off; i < off + cnt; i++) {
unsigned k = ip ? ((unsigned)ip[i] < (unsigned)vc ? (unsigned)ip[i] : 0u) : (unsigned)i;
if (idx8) {
*w++ = (uint8_t)k;
if (has_nrm) *w++ = (uint8_t)k;
if (has_uv) *w++ = (uint8_t)k;
} else {
*w++ = (uint8_t)(k >> 8); *w++ = (uint8_t)(k & 0xFF);
if (has_nrm) { *w++ = (uint8_t)(k >> 8); *w++ = (uint8_t)(k & 0xFF); }
if (has_uv) { *w++ = (uint8_t)(k >> 8); *w++ = (uint8_t)(k & 0xFF); }
}
}
}
while ((size_t)(w - dl) < dl_sz) *w++ = 0;

#ifdef WII_ENABLED
DCFlushRange(blk, total_sz);
#endif
r_out.pos_s16 = ps; r_out.nrm_s8 = ns; r_out.uv_buf = uvb; r_out.dl_buf = dl;
r_out.dl_size = (uint32_t)dl_sz;
r_out.gpu_bytes = (uint32_t)(pos_sz + nrm_sz + uv_sz + dl_sz);
r_out.mid = mid; r_out.half = hf;
r_out.has_nrm = has_nrm ? 1 : 0; r_out.has_uv = has_uv ? 1 : 0;
r_out.uv_is_f32 = uv_f32 ? 1 : 0; r_out.idx_is_8 = idx8 ? 1 : 0; r_out.vtxfmt = vf;
return true;
}

void GXRendererWii::sync_gpu() {
#ifdef WII_ENABLED
	if (g_gpu_frame_pending) {
		GX_DrawDone();
		g_gpu_frame_pending = false;
	}
#endif
_drain_trash_buf(g_trash_flip ? g_trash_b : g_trash_a, g_trash_prev_n);
_drain_trash_buf(g_trash_flip ? g_trash_a : g_trash_b, g_trash_cur_n);
g_arr_pos = g_arr_nrm = g_arr_uv = nullptr;
}

void GXRendererWii::defer_free_gpu_mesh(GpuMesh &r_gm) {
if (!r_gm.pos_s16 && !r_gm.nrm_s8 && !r_gm.uv_buf && !r_gm.dl_buf) return;
#ifdef WII_ENABLED
if (g_arr_pos == r_gm.pos_s16 || g_arr_nrm == r_gm.nrm_s8 || g_arr_uv == r_gm.uv_buf) {
g_arr_pos = g_arr_nrm = g_arr_uv = nullptr;
}
if (g_trash_cur_n >= 128) {
sync_gpu();
}
GXRendererWii::GpuMesh *cur = g_trash_flip ? g_trash_a : g_trash_b;
cur[g_trash_cur_n++] = r_gm;
r_gm = GpuMesh();
#else
free_gpu_mesh(r_gm);
#endif
}
void GXRendererWii::free_gpu_mesh(GpuMesh &r_gm) {
#ifdef WII_ENABLED
if (r_gm.pos_s16 && (g_arr_pos == r_gm.pos_s16 || g_arr_nrm == r_gm.nrm_s8 || g_arr_uv == r_gm.uv_buf)) {
GX_InvVtxCache();
g_arr_pos = g_arr_nrm = g_arr_uv = nullptr;
}
if (r_gm.pos_s16) {
	if (g_mesh_pool.owns(r_gm.pos_s16)) {
		g_mesh_pool.free_ptr(r_gm.pos_s16);
	} else {
		free(r_gm.pos_s16);
	}
}
#else
if (r_gm.pos_s16) { free(r_gm.pos_s16); }
#endif
r_gm.pos_s16 = nullptr;
r_gm.nrm_s8 = nullptr;
r_gm.uv_buf = nullptr;
r_gm.dl_buf = nullptr;
r_gm.dl_size = 0; r_gm.gpu_bytes = 0;
}

#ifdef WII_ENABLED
static inline void _bind_gpu_mesh_arrays(const GXRendererWii::GpuMesh &p_gm) {
int layout = 16 | (p_gm.has_nrm ? 1 : 0) | (p_gm.has_uv ? 2 : 0) | (p_gm.idx_is_8 ? 4 : 0);
if (layout != g_vtx_layout) {
g_vtx_layout = layout;
u8 itype = p_gm.idx_is_8 ? GX_INDEX8 : GX_INDEX16;
GX_ClearVtxDesc();
GX_SetVtxDesc(GX_VA_POS, itype);
if (p_gm.has_nrm) GX_SetVtxDesc(GX_VA_NRM, itype);
if (p_gm.has_uv) GX_SetVtxDesc(GX_VA_TEX0, itype);
}
bool chg = false;
if (g_arr_pos != p_gm.pos_s16) { GX_SetArray(GX_VA_POS, p_gm.pos_s16, 6); g_arr_pos = p_gm.pos_s16; chg = true; }
if (p_gm.has_nrm && g_arr_nrm != p_gm.nrm_s8) { GX_SetArray(GX_VA_NRM, p_gm.nrm_s8, 3); g_arr_nrm = p_gm.nrm_s8; chg = true; }
if (p_gm.has_uv && g_arr_uv != p_gm.uv_buf) { GX_SetArray(GX_VA_TEX0, p_gm.uv_buf, p_gm.uv_is_f32 ? 8 : 4); g_arr_uv = p_gm.uv_buf; chg = true; }
if (chg) GX_InvVtxCache();
}
#endif

void GXRendererWii::draw_gpu_shadow_caster_3d(const Transform3D &p_m, const GpuMesh &p_gm) {
if (!shadow_pass_open || !config.enable_3d || !p_gm.dl_buf) return;
#ifdef WII_ENABLED
shadow_caster_count++;
Transform3D x = shadow_light_view * p_m;
const Basis &b = x.basis; const Vector3 &o = x.origin;
Mtx mv = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } }, mvp;
const Vector3 &md = p_gm.mid, &hf = p_gm.half;
for (int r = 0; r < 3; r++) { mvp[r][0]=mv[r][0]*hf.x; mvp[r][1]=mv[r][1]*hf.y; mvp[r][2]=mv[r][2]*hf.z; mvp[r][3]=mv[r][0]*md.x+mv[r][1]*md.y+mv[r][2]*md.z+mv[r][3]; }
GX_LoadPosMtxImm(mvp, GX_PNMTX0);
_bind_gpu_mesh_arrays(p_gm);
GX_CallDispList(p_gm.dl_buf, p_gm.dl_size);
#endif
}

void GXRendererWii::draw_gpu_mesh_3d(const Transform3D &p_m, const GpuMesh &p_gm, const MaterialState &p_mat) {
simple_material_valid = false;
if (!config.enable_3d || !p_gm.dl_buf) return;
#ifdef WII_ENABLED
const Basis &b = p_m.basis; const Vector3 &o = p_m.origin;
Mtx model = { { b.rows[0][0],b.rows[0][1],b.rows[0][2],o.x }, { b.rows[1][0],b.rows[1][1],b.rows[1][2],o.y }, { b.rows[2][0],b.rows[2][1],b.rows[2][2],o.z } }, mv, mvp;
guMtxConcat(view_matrix, model, mv);
bool want_lit = (!p_mat.unshaded && p_gm.has_nrm);
if (want_lit) _load_fast_nrm_mtx(mv, b);
const Vector3 &md = p_gm.mid, &hf = p_gm.half;
for (int r = 0; r < 3; r++) { mvp[r][0]=mv[r][0]*hf.x; mvp[r][1]=mv[r][1]*hf.y; mvp[r][2]=mv[r][2]*hf.z; mvp[r][3]=mv[r][0]*md.x+mv[r][1]*md.y+mv[r][2]*md.z+mv[r][3]; }
GX_LoadPosMtxImm(mvp, GX_PNMTX0);

bool neg_scale = (b.determinant() < 0.0f);
u8 cull = (p_mat.cull_mode == 2) ? GX_CULL_NONE : ((p_mat.cull_mode == 1) ? (neg_scale ? GX_CULL_BACK : GX_CULL_FRONT) : (neg_scale ? GX_CULL_FRONT : GX_CULL_BACK));
if ((int)cull != g_last_cull_mode) { GX_SetCullMode(cull); g_last_cull_mode = (int)cull; }
TexEntry *te = (p_gm.has_uv && p_mat.texture_key != 0) ? texture_cache.getptr(p_mat.texture_key) : nullptr;
u8 flags = (u8)(0x10u | (want_lit ? 0u : 1u) | (p_mat.transparent ? 2u : 0u) | (te ? 4u : 0u));
if (!g_idx_state_valid || g_idx_flags != flags) {
GX_SetZMode(GX_TRUE, GX_LEQUAL, p_mat.transparent ? GX_FALSE : GX_TRUE);
if (p_mat.transparent) GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
else GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
GX_SetNumChans(1);
if (want_lit) GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, active_light_mask, GX_DF_CLAMP, frame_has_local_light ? GX_AF_SPOT : GX_AF_NONE);
else GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
GX_SetNumTevStages(1);
if (te) { GX_SetNumTexGens(1); GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY); _bind_texture(p_mat.texture_key); g_idx_tex = p_mat.texture_key; }
else { GX_SetNumTexGens(0); GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0); GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR); g_idx_tex = 0; }
g_idx_flags = flags; g_idx_state_valid = true;
} else if (te && g_idx_tex != p_mat.texture_key) {
_bind_texture(p_mat.texture_key);
g_idx_tex = p_mat.texture_key;
}
Color alb = p_mat.albedo;
u8 cr=(u8)(CLAMP(alb.r,0.f,1.f)*255.f), cg=(u8)(CLAMP(alb.g,0.f,1.f)*255.f), cb=(u8)(CLAMP(alb.b,0.f,1.f)*255.f), ca=(u8)(CLAMP(alb.a,0.f,1.f)*255.f);
u32 packed = ((u32)cr<<24)|((u32)cg<<16)|((u32)cb<<8)|(u32)ca;
if (packed != g_last_mat_rgba) { GX_SetChanMatColor(GX_COLOR0A0, (GXColor){cr,cg,cb,ca}); g_last_mat_rgba = packed; }
_bind_gpu_mesh_arrays(p_gm);
GX_CallDispList(p_gm.dl_buf, p_gm.dl_size);
#endif
}

void GXRendererWii::draw_mesh_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat) {
	g_idx_state_valid = false; g_arr_pos = g_arr_nrm = g_arr_uv = nullptr; g_last_mat_rgba = 0xFFFFFFFFu;
	if (!config.enable_3d || p_vertices.is_empty()) {
		return;
	}
	current_model_xform = p_model_transform;
#ifdef WII_ENABLED
	Mtx model, mv;
	const Basis &b = p_model_transform.basis;
	const Vector3 &o = p_model_transform.origin;
	model[0][0] = b.rows[0][0]; model[0][1] = b.rows[0][1]; model[0][2] = b.rows[0][2]; model[0][3] = o.x;
	model[1][0] = b.rows[1][0]; model[1][1] = b.rows[1][1]; model[1][2] = b.rows[1][2]; model[1][3] = o.y;
	model[2][0] = b.rows[2][0]; model[2][1] = b.rows[2][1]; model[2][2] = b.rows[2][2]; model[2][3] = o.z;
	guMtxConcat(view_matrix, model, mv);
	GX_LoadPosMtxImm(mv, GX_PNMTX0);
	if (!p_mat.unshaded) {
		_load_fast_nrm_mtx(mv, b);
	}

	// Flip winding when a node has negative scale (mirrored geometry), matching Godot desktop
	bool neg_scale = (b.determinant() < 0.0f);
	u8 gx_cull = GX_CULL_BACK;
	if (p_mat.cull_mode == 2) {
		gx_cull = GX_CULL_NONE;
	} else if (p_mat.cull_mode == 1) {
		gx_cull = neg_scale ? GX_CULL_BACK : GX_CULL_FRONT;
	} else {
		gx_cull = neg_scale ? GX_CULL_FRONT : GX_CULL_BACK;
	}
	if ((int)gx_cull != g_last_cull_mode) {
		GX_SetCullMode(gx_cull);
		g_last_cull_mode = (int)gx_cull;
	}

	bool has_emission = (p_mat.emission.r > 0.005f || p_mat.emission.g > 0.005f || p_mat.emission.b > 0.005f);
	bool strong_neon = (p_mat.emission.r > 0.35f || p_mat.emission.g > 0.35f || p_mat.emission.b > 0.35f);

	// Per-material fog override (keep strong neon emission vibrant instead of washed out by dark fog)
	if (config.enable_fog) {
		int want_fog_off = (p_mat.disable_fog || strong_neon) ? 1 : 0;
		if (want_fog_off != g_last_fog_disabled) {
			if (want_fog_off) {
				GXColor zero = { 0, 0, 0, 0 };
				GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, cam_near, cam_far, zero);
			} else {
				_setup_gx_fog();
			}
			g_last_fog_disabled = want_fog_off;
		}
	}

	// Matrices and culling are already set for this instance. Reuse the remaining
	// GX state only for simple opaque materials with identical state settings.
	const bool simple = !p_mat.transparent && p_mat.blend_mode == 0 && !p_mat.alpha_scissor &&
			!p_mat.depth_prepass && !shadow_active && p_mat.normal_texture_key == 0 &&
			p_mat.detail_texture_key == 0 && p_mat.emission.r <= 0.005f &&
			p_mat.emission.g <= 0.005f && p_mat.emission.b <= 0.005f &&
			(is_performance_preset() || p_mat.unshaded || active_spec_mask == 0 ||
					p_mat.specular <= 0.02f || p_mat.roughness >= 0.98f);
	if (simple && simple_material_valid &&
			simple_material.texture_key == p_mat.texture_key &&
			simple_material.nearest_filter == p_mat.nearest_filter &&
			simple_material.unshaded == p_mat.unshaded &&
			simple_material.no_depth_test == p_mat.no_depth_test &&
			simple_material.depth_draw_mode == p_mat.depth_draw_mode) {
		_submit_verts(p_vertices, p_mat);
		return;
	}
	simple_material_valid = false;

	bool has_local_light = frame_has_local_light;

	// diffuse + specular lighting
	bool use_spec = (!is_performance_preset() && !p_mat.unshaded && active_spec_mask != 0 && p_mat.specular > 0.02f && p_mat.roughness < 0.98f);
	if (p_mat.unshaded) {
		GX_SetNumChans(1);
		GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	} else {
		GX_SetNumChans(use_spec ? 2 : 1);
		GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, has_local_light ? GX_AF_SPOT : GX_AF_NONE);
		if (use_spec) {
			float smooth = CLAMP(1.0f - p_mat.roughness, 0.0f, 1.0f);
			float shininess = 6.0f + smooth * 22.0f;
			_upload_spec_shininess(shininess);
			float spec_strength = CLAMP(p_mat.specular * (0.55f + smooth * 1.35f), 0.0f, 1.0f);
			Color spec_tint = Color(1, 1, 1, 1).lerp(p_mat.albedo, p_mat.metallic);
			GXColor smat = {
				(u8)(CLAMP(spec_tint.r * spec_strength, 0.0f, 1.0f) * 255.0f),
				(u8)(CLAMP(spec_tint.g * spec_strength, 0.0f, 1.0f) * 255.0f),
				(u8)(CLAMP(spec_tint.b * spec_strength, 0.0f, 1.0f) * 255.0f),
				255
			};
			GX_SetChanMatColor(GX_COLOR1A1, smat);
			GX_SetChanCtrl(GX_COLOR1A1, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, active_spec_mask, GX_DF_NONE, GX_AF_SPEC);
		}
	}

	_bind_texture(p_mat.texture_key, p_mat.nearest_filter);

	// Build dynamic TEV stage chain:
	// Stage 0 = Albedo * VertexLight
	// Optional Detail stage = Detail texture combined via tev_combine_mode
	// Optional Normal Map stage = Indirect bump lighting via GX_INDTEXSTAGE0
	// Optional Specular stage = +RASC (COLOR1A1)
	// Optional Shadow stages = Z8 depth compare against DirectionalLight shadow map
	// Optional Emission stage = +KCOLOR0
	int stages = 1;
	int num_texgens = 1;
	int num_ind = 0; int ind_stage_idx = -1;
	GX_SetTevDirect(GX_TEVSTAGE0);

	TexEntry *dte = (!is_performance_preset() && p_mat.detail_texture_key != 0) ? texture_cache.getptr(p_mat.detail_texture_key) : nullptr;
	if (dte) {
		dte->last_used_frame = frame_counter;
		GX_LoadTexObj(p_mat.nearest_filter ? &dte->tex_obj_near : &dte->tex_obj, GX_TEXMAP1);
		Mtx dmtx = {
			{ p_mat.detail_uv_scale.x, 0.0f, 0.0f, p_mat.detail_uv_offset.x },
			{ 0.0f, p_mat.detail_uv_scale.y, 0.0f, p_mat.detail_uv_offset.y },
			{ 0.0f, 0.0f, 1.0f, 0.0f }
		};
		GX_LoadTexMtxImm(dmtx, GX_TEXMTX0, GX_MTX2x4);
		GX_SetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
		num_texgens = 2;

		u8 st = (u8)stages++;
		GX_SetTevDirect(st);
		GX_SetTevSwapMode(st, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(st, GX_TEXCOORD1, GX_TEXMAP1, GX_COLORNULL);
		switch (p_mat.tev_combine_mode) {
			case 1: // ADD
				GX_SetTevColorIn(st, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
				GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
				GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				break;
			case 2: // BLEND
			case 3: // DECAL
				GX_SetTevColorIn(st, GX_CC_CPREV, GX_CC_TEXC, GX_CC_TEXA, GX_CC_ZERO);
				GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
				GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				break;
			case 4: // REPLACE
				GX_SetTevColorIn(st, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
				GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
				GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				break;
			default: // 0 = MODULATE
				GX_SetTevColorIn(st, GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO);
				GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_APREV, GX_CA_TEXA, GX_CA_ZERO);
				GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
				break;
		}
	}

	TexEntry *nte = (!is_performance_preset() && !p_mat.unshaded && p_mat.normal_texture_key != 0 && fabsf(p_mat.normal_scale) > 0.001f && normal_light_buf) ? texture_cache.getptr(p_mat.normal_texture_key) : nullptr;
	if (nte) {
		nte->last_used_frame = frame_counter;
		GX_LoadTexObj(p_mat.nearest_filter ? &nte->tex_obj_near : &nte->tex_obj, GX_TEXMAP2);
		GX_LoadTexObj(&normal_light_obj, GX_TEXMAP3);

		// Generate sphere-mapped normal UV in [0,1] from view-space vertex normal
		Mtx nmtx = {
			{ 0.45f, 0.0f, 0.0f, 0.5f },
			{ 0.0f, -0.45f, 0.0f, 0.5f },
			{ 0.0f, 0.0f, 0.0f, 1.0f }
		};
		GX_LoadTexMtxImm(nmtx, GX_TEXMTX3, GX_MTX2x4);
		GX_SetTexCoordGen(GX_TEXCOORD3, GX_TG_MTX2x4, GX_TG_NRM, GX_TEXMTX3);
		num_texgens = MAX(num_texgens, 4);

		float ns = CLAMP(p_mat.normal_scale * 0.35f, -0.95f, 0.95f);
		f32 ind_mtx[2][3] = { { ns, 0.0f, 0.0f }, { 0.0f, ns, 0.0f } };
		GX_SetIndTexMatrix(GX_ITM_0, ind_mtx, 0);
		GX_SetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD0, GX_TEXMAP2);
		GX_SetIndTexCoordScale(GX_INDTEXSTAGE0, GX_ITS_1, GX_ITS_1);
		num_ind = 1;

		u8 st = (u8)stages++; ind_stage_idx = (int)st;
		GX_SetTevSwapMode(st, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(st, GX_TEXCOORD3, GX_TEXMAP3, GX_COLORNULL);
		GX_SetTevIndirect(st, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_ST, GX_ITM_0, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
		// Perturbed surface shading: CPREV * TEXC * 2x so neutral normal (0.5) stays 1.0x
		// instead of double-darkening the lit surface.
		GX_SetTevColorIn(st, GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO);
		GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	}

	if (use_spec) {
		u8 st = (u8)stages++;
		GX_SetTevDirect(st);
		GX_SetTevOrder(st, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);
		GX_SetTevColorIn(st, GX_CC_ZERO, GX_CC_RASC, GX_CC_ONE, GX_CC_CPREV);
		GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaIn(st, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	}

	if (shadow_active && !p_mat.unshaded && !p_mat.transparent && stages + 3 <= 16) {
		Transform3D lmv = shadow_light_view * p_model_transform;
		const Basis &lb = lmv.basis;
		const Vector3 &lo = lmv.origin;
		float sc = 1.0f / (2.0f * shadow_half_extent);
		Mtx suv = {
			{ lb.rows[0][0] * sc, lb.rows[0][1] * sc, lb.rows[0][2] * sc, lo.x * sc + 0.5f },
			{ -lb.rows[1][0] * sc, -lb.rows[1][1] * sc, -lb.rows[1][2] * sc, -lo.y * sc + 0.5f },
			{ 0.0f, 0.0f, 0.0f, 1.0f }
		};
		float z_inv = 1.0f / MAX(1.0f, shadow_far - shadow_near);
		float bias = 0.015f;
		Mtx szm = {
			{ -lb.rows[2][0] * z_inv, -lb.rows[2][1] * z_inv, -lb.rows[2][2] * z_inv, (-lo.z - shadow_near) * z_inv - bias },
			{ 0.0f, 0.0f, 0.0f, 0.5f },
			{ 0.0f, 0.0f, 0.0f, 1.0f }
		};
		GX_LoadTexMtxImm(suv, GX_TEXMTX4, GX_MTX2x4);
		GX_LoadTexMtxImm(szm, GX_TEXMTX5, GX_MTX2x4);
		GX_SetTexCoordGen(GX_TEXCOORD4, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX4);
		GX_SetTexCoordGen(GX_TEXCOORD5, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX5);
		num_texgens = MAX(num_texgens, 6);

		GX_LoadTexObj(&shadow_tex_obj, GX_TEXMAP4);
		GX_LoadTexObj(&shadow_ramp_obj, GX_TEXMAP5);

		GXColor sh_col = { 120, 120, 120, 255 };
		GX_SetTevKColor(GX_KCOLOR1, sh_col);

		u8 s0 = (u8)stages++;
		GX_SetTevDirect(s0);
		GX_SetTevSwapMode(s0, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(s0, GX_TEXCOORD4, GX_TEXMAP4, GX_COLORNULL);
		GX_SetTevColorIn(s0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
		GX_SetTevColorOp(s0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
		GX_SetTevAlphaIn(s0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(s0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

		u8 s1 = (u8)stages++;
		GX_SetTevDirect(s1);
		GX_SetTevSwapMode(s1, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevKColorSel(s1, GX_TEV_KCSEL_K1);
		GX_SetTevOrder(s1, GX_TEXCOORD5, GX_TEXMAP5, GX_COLORNULL);
		GX_SetTevColorIn(s1, GX_CC_C0, GX_CC_TEXC, GX_CC_ONE, GX_CC_KONST);
		GX_SetTevColorOp(s1, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
		GX_SetTevAlphaIn(s1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(s1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

		u8 s2 = (u8)stages++;
		GX_SetTevDirect(s2);
		GX_SetTevSwapMode(s2, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(s2, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
		GX_SetTevColorIn(s2, GX_CC_ZERO, GX_CC_CPREV, GX_CC_C0, GX_CC_ZERO);
		GX_SetTevColorOp(s2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaIn(s2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(s2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	}

	if (has_emission && stages < 16) {
		u8 em_stage = (u8)stages++;
		GX_SetTevDirect(em_stage);
		GXColor kcol = {
			(u8)(CLAMP(p_mat.emission.r, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(p_mat.emission.g, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(p_mat.emission.b, 0.0f, 1.0f) * 255.0f),
			0
		};
		GX_SetTevKColor(GX_KCOLOR0, kcol);
		GX_SetTevKColorSel(em_stage, GX_TEV_KCSEL_K0);
		GX_SetTevKAlphaSel(em_stage, GX_TEV_KASEL_1);
		GX_SetTevSwapMode(em_stage, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(em_stage, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
		GX_SetTevColorIn(em_stage, GX_CC_KONST, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
		GX_SetTevColorOp(em_stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaIn(em_stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(em_stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	}
	GX_SetNumTexGens((u8)num_texgens);
	GX_SetNumIndStages((u8)num_ind);
	GX_SetNumTevStages((u8)stages);

	u8 z_test = p_mat.no_depth_test ? GX_FALSE : GX_TRUE;

	if (p_mat.alpha_scissor || p_mat.blend_mode == 4) {
		// Cutout alpha: depth compare AFTER texturing so discarded pixels never write Z
		u8 ref = (u8)(CLAMP(p_mat.alpha_scissor_threshold, 0.0f, 1.0f) * 255.0f);
		GX_SetColorUpdate(GX_TRUE);
		GX_SetZCompLoc(GX_FALSE);
		GX_SetAlphaCompare(GX_GEQUAL, ref, GX_AOP_AND, GX_ALWAYS, 0);
		GX_SetZMode(z_test, GX_LEQUAL, p_mat.depth_draw_mode == 2 ? GX_FALSE : GX_TRUE);
		GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
		_submit_verts(p_vertices, p_mat);
		GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
		GX_SetZCompLoc(GX_TRUE);
	} else if (p_mat.blend_mode == 2 || p_mat.blend_mode == 3) {
		// Additive (2) or Multiplicative (3) custom WiiMaterial blend mode
		GX_SetColorUpdate(GX_TRUE);
		GX_SetZCompLoc(GX_TRUE);
		GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
		GX_SetZMode(z_test, GX_LEQUAL, GX_FALSE);
		if (p_mat.blend_mode == 2) {
			GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
		} else {
			GX_SetBlendMode(GX_BM_BLEND, GX_BL_DSTCLR, GX_BL_ZERO, GX_LO_CLEAR);
		}
		_submit_verts(p_vertices, p_mat);
	} else if (p_mat.transparent || p_mat.blend_mode == 1) {
		// depth pre-pass for opaque pixels in blended meshes (fixes double-sided glb sorting)
		bool do_prepass = (p_mat.depth_draw_mode != 2) && (p_mat.depth_prepass || p_mat.depth_draw_mode == 1);
		if (do_prepass) {
			GX_SetColorUpdate(GX_FALSE);
			GX_SetZCompLoc(GX_FALSE);
			GX_SetAlphaCompare(GX_GEQUAL, 192, GX_AOP_AND, GX_ALWAYS, 0);
			GX_SetZMode(z_test, GX_LEQUAL, GX_TRUE);
			GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
			_submit_verts(p_vertices, p_mat);
			GX_SetColorUpdate(GX_TRUE);
			GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
			GX_SetZCompLoc(GX_TRUE);
		}
		GX_SetZMode(z_test, GX_LEQUAL, p_mat.depth_draw_mode == 1 ? GX_TRUE : GX_FALSE);
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
		_submit_verts(p_vertices, p_mat);
	} else {
		GX_SetColorUpdate(GX_TRUE);
		GX_SetZCompLoc(GX_TRUE);
		GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
		GX_SetZMode(z_test, GX_LEQUAL, p_mat.depth_draw_mode == 2 ? GX_FALSE : GX_TRUE);
		GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
		_submit_verts(p_vertices, p_mat);
	}

	if (simple) {
		simple_material = p_mat;
		simple_material_valid = true;
	}
	if (num_ind > 0 || num_texgens > 1) {
		if (ind_stage_idx >= 0) GX_SetTevDirect((u8)ind_stage_idx);
		GX_SetNumIndStages(0);
		GX_SetNumTexGens(1);
	}
#endif
}

void GXRendererWii::end_3d() {
	// 3D pass complete.
}

void GXRendererWii::begin_2d() {
	simple_material_valid = false;
	if (!config.enable_2d) {
		return;
	}
#ifdef WII_ENABLED
	if (logical_2d_w > 0 && logical_2d_h > logical_2d_w) {
		// Portrait (e.g. 9:16) game: pillarbox centered inside the Wii framebuffer and scissor off-screen UI.
		float disp_aspect = config.widescreen_16_9 ? (16.0f / 9.0f) : (4.0f / 3.0f);
		float port_aspect = (float)logical_2d_w / (float)logical_2d_h;
		float frac = CLAMP(port_aspect / disp_aspect, 0.1f, 1.0f);
		f32 vp_w = (f32)rmode->fbWidth * frac;
		f32 vp_x = ((f32)rmode->fbWidth - vp_w) * 0.5f;
		GX_SetViewport(vp_x, 0.0f, vp_w, (f32)rmode->efbHeight, 0.0f, 1.0f);
		GX_SetScissor((u32)vp_x, 0, (u32)vp_w, (u32)rmode->efbHeight);
		guOrtho(projection_2d, 0.0f, (f32)logical_2d_h, 0.0f, (f32)logical_2d_w, -1.0f, 1.0f);
	} else {
		// keep 2d ui inside tv overscan safe zone while 3d stays full edge-to-edge
		f32 pad_x = (f32)g_overscan_pad_x;
		f32 pad_y = (f32)g_overscan_pad_y;
		GX_SetViewport(pad_x, pad_y, (f32)rmode->fbWidth - pad_x * 2.0f, (f32)rmode->efbHeight - pad_y * 2.0f, 0.0f, 1.0f);
		GX_SetScissor(0, 0, (u32)rmode->fbWidth, (u32)rmode->efbHeight);
		f32 ortho_w = config.widescreen_16_9 ? 854.0f : 640.0f;
		guOrtho(projection_2d, 0.0f, 480.0f, 0.0f, ortho_w, -1.0f, 1.0f);
	}
	GX_LoadProjectionMtx(projection_2d, GX_ORTHOGRAPHIC);
	Mtx ident;
	guMtxIdentity(ident);
	GX_LoadPosMtxImm(ident, GX_PNMTX0);
	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetNumChans(1);
	GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	GX_SetNumTexGens(1);
	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetNumIndStages(0);
	GX_SetTevDirect(GX_TEVSTAGE0);
	GX_SetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GX_SetColorUpdate(GX_TRUE);
	GX_SetAlphaUpdate(GX_TRUE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE); g_last_cull_mode = GX_CULL_NONE;
	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	GXColor zero = { 0,0,0,0 }; GX_SetFog(GX_FOG_NONE, 0.f, 1.f, 0.1f, 100.f, zero); g_last_fog_disabled = 1; g_idx_state_valid = false; g_arr_pos = g_arr_nrm = g_arr_uv = nullptr; g_last_mat_rgba = 0xFFFFFFFFu;
	GX_InvVtxCache();
	g_vtx_layout = -1;
	_set_vtx_layout(2);
#endif
}
static void _fill_rounded_ring(const Rect2 &p_r, float p_rad, Vector2 *p_out) {
float r = CLAMP(p_rad, 0.f, MIN(p_r.size.x, p_r.size.y)*0.5f), x0=p_r.position.x, y0=p_r.position.y, x1=x0+p_r.size.x, y1=y0+p_r.size.y;
Vector2 cs[4] = { {x1-r,y0+r},{x1-r,y1-r},{x0+r,y1-r},{x0+r,y0+r} }; float sa[4] = { -(float)Math::PI*0.5f, 0.f, (float)Math::PI*0.5f, (float)Math::PI };
int k = 0; for (int c=0;c<4;c++) for (int s=0;s<=5;s++) { float a = sa[c] + ((float)Math::PI*0.5f)*(s*0.2f); p_out[k++] = cs[c] + Vector2(Math::cos(a)*r, Math::sin(a)*r); }
}
void GXRendererWii::draw_rect_2d(const Rect2 &p_rect, const Color &p_color) { _bind_texture(0); draw_quad_2d(p_rect, Rect2(0,0,1,1), p_color); }
void GXRendererWii::draw_rect_outline_2d(const Rect2 &p_r, const Color &p_c, float p_w) {
if (!config.enable_2d || !Math::is_finite(p_r.position.x) || !Math::is_finite(p_r.position.y) || !Math::is_finite(p_r.size.x) || !Math::is_finite(p_r.size.y) || p_r.size.x <= 0.f || p_r.size.y <= 0.f) return;
#ifdef WII_ENABLED
float w=MAX(1.f,p_w), x0=p_r.position.x, y0=p_r.position.y, x1=x0+p_r.size.x, y1=y0+p_r.size.y;
u8 r=(u8)(CLAMP(p_c.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_c.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_c.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_c.a,0.f,1.f)*255.f);
_bind_texture(0); _set_vtx_layout(2); GX_Begin(GX_QUADS, GX_VTXFMT2, 16);
auto q = [&](float ax,float ay,float bx,float by){ GX_Position2f32(ax,ay); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(bx,ay); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(1,0); GX_Position2f32(bx,by); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(1,1); GX_Position2f32(ax,by); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,1); };
q(x0,y0,x1,y0+w); q(x0,y1-w,x1,y1); q(x0,y0,x0+w,y1); q(x1-w,y0,x1,y1); GX_End();
#endif
}
void GXRendererWii::draw_rounded_rect_2d(const Rect2 &p_r, const Color &p_c, float p_rad) {
if (!Math::is_finite(p_r.position.x) || !Math::is_finite(p_r.position.y) || !Math::is_finite(p_r.size.x) || !Math::is_finite(p_r.size.y) || p_r.size.x <= 0.f || p_r.size.y <= 0.f) return;
if (p_rad <= 1.f) { draw_rect_2d(p_r, p_c); return; } if (!config.enable_2d) return;
#ifdef WII_ENABLED
Vector2 ring[24]; _fill_rounded_ring(p_r, p_rad, ring); Vector2 ctr = p_r.position + p_r.size * 0.5f;
u8 r=(u8)(CLAMP(p_c.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_c.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_c.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_c.a,0.f,1.f)*255.f);
_bind_texture(0); _set_vtx_layout(2); GX_Begin(GX_TRIANGLES, GX_VTXFMT2, 72);
for (int i=0;i<24;i++){ int j=(i+1)%24; GX_Position2f32(ctr.x,ctr.y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(ring[i].x,ring[i].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(ring[j].x,ring[j].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); } GX_End();
#endif
}
void GXRendererWii::draw_rounded_rect_outline_2d(const Rect2 &p_r, const Color &p_c, float p_w, float p_rad) {
if (!Math::is_finite(p_r.position.x) || !Math::is_finite(p_r.position.y) || !Math::is_finite(p_r.size.x) || !Math::is_finite(p_r.size.y) || p_r.size.x <= 0.f || p_r.size.y <= 0.f) return;
if (p_rad <= 1.f) { draw_rect_outline_2d(p_r, p_c, p_w); return; } if (!config.enable_2d) return;
#ifdef WII_ENABLED
float w=MAX(1.f,p_w); Vector2 out[24], inn[24]; _fill_rounded_ring(p_r, p_rad, out);
_fill_rounded_ring(Rect2(p_r.position+Vector2(w,w), Vector2(MAX(1.f,p_r.size.x-w*2.f), MAX(1.f,p_r.size.y-w*2.f))), MAX(0.f,p_rad-w), inn);
u8 r=(u8)(CLAMP(p_c.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_c.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_c.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_c.a,0.f,1.f)*255.f);
_bind_texture(0); _set_vtx_layout(2); GX_Begin(GX_TRIANGLES, GX_VTXFMT2, 144);
for (int i=0;i<24;i++){ int j=(i+1)%24; GX_Position2f32(out[i].x,out[i].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(out[j].x,out[j].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(inn[j].x,inn[j].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(out[i].x,out[i].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(inn[j].x,inn[j].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(inn[i].x,inn[i].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); } GX_End();
#endif
}
void GXRendererWii::draw_triangles_2d(const Vector<Vector2> &p_pts, const Color &p_c) {
if (!config.enable_2d || p_pts.size() < 3) return;
#ifdef WII_ENABLED
_bind_texture(0); _set_vtx_layout(2); u8 r=(u8)(CLAMP(p_c.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_c.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_c.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_c.a,0.f,1.f)*255.f);
int cnt=(p_pts.size()/3)*3; const Vector2 *pp=p_pts.ptr(); GX_Begin(GX_TRIANGLES, GX_VTXFMT2, (u16)cnt);
for (int i=0;i<cnt;i++){ GX_Position2f32(pp[i].x,pp[i].y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); } GX_End();
#endif
}
void GXRendererWii::draw_textured_rect_2d(const Rect2 &p_r, uint64_t p_k, const Rect2 &p_uv, const Color &p_m) { _bind_texture(p_k); draw_quad_2d(p_r, p_uv, p_m); }
void GXRendererWii::draw_textured_quad_2d(const Vector2 &p0, const Vector2 &p1, const Vector2 &p2, const Vector2 &p3, uint64_t p_k, const Rect2 &p_uv, const Color &p_m) {
if (!config.enable_2d) return;
#ifdef WII_ENABLED
_bind_texture(p_k); _set_vtx_layout(2); u8 r=(u8)(CLAMP(p_m.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_m.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_m.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_m.a,0.f,1.f)*255.f);
f32 u0=p_uv.position.x, v0=p_uv.position.y, u1=u0+p_uv.size.x, v1=v0+p_uv.size.y; GX_Begin(GX_QUADS, GX_VTXFMT2, 4);
GX_Position2f32(p0.x,p0.y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u0,v0); GX_Position2f32(p1.x,p1.y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u1,v0);
GX_Position2f32(p2.x,p2.y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u1,v1); GX_Position2f32(p3.x,p3.y); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u0,v1); GX_End();
#endif
}
void GXRendererWii::draw_quad_2d(const Rect2 &p_r, const Rect2 &p_uv, const Color &p_m) {
if (!config.enable_2d) return;
if (!Math::is_finite(p_r.position.x) || !Math::is_finite(p_r.position.y) || !Math::is_finite(p_r.size.x) || !Math::is_finite(p_r.size.y)) return;
if (p_r.size.x <= 0.f || p_r.size.y <= 0.f) return;
#ifdef WII_ENABLED
_set_vtx_layout(2); u8 r=(u8)(CLAMP(p_m.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_m.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_m.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_m.a,0.f,1.f)*255.f);
f32 x0=p_r.position.x, y0=p_r.position.y, x1=x0+p_r.size.x, y1=y0+p_r.size.y, u0=p_uv.position.x, v0=p_uv.position.y, u1=u0+p_uv.size.x, v1=v0+p_uv.size.y;
GX_Begin(GX_QUADS, GX_VTXFMT2, 4);
GX_Position2f32(x0,y0); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u0,v0); GX_Position2f32(x1,y0); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u1,v0);
GX_Position2f32(x1,y1); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u1,v1); GX_Position2f32(x0,y1); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(u0,v1); GX_End();
#endif
}

void GXRendererWii::draw_text_2d(const Vector2 &p_pos, const String &p_text, float p_scale, const Color &p_color) {
	if (!config.enable_2d || p_text.is_empty() || !Math::is_finite(p_pos.x) || !Math::is_finite(p_pos.y)) {
		return;
	}
	static const uint8_t font5x7[64][5] = {
		{0x00,0x00,0x00,0x00,0x00}, // ' '
		{0x00,0x00,0x5F,0x00,0x00}, // '!'
		{0x00,0x07,0x00,0x07,0x00}, // '"'
		{0x14,0x7F,0x14,0x7F,0x14}, // '#'
		{0x24,0x2A,0x7F,0x2A,0x12}, // '$'
		{0x23,0x13,0x08,0x64,0x62}, // '%'
		{0x36,0x49,0x55,0x22,0x50}, // '&'
		{0x00,0x05,0x03,0x00,0x00}, // '''
		{0x00,0x1C,0x22,0x41,0x00}, // '('
		{0x00,0x41,0x22,0x1C,0x00}, // ')'
		{0x14,0x08,0x3E,0x08,0x14}, // '*'
		{0x08,0x08,0x3E,0x08,0x08}, // '+'
		{0x00,0x50,0x30,0x00,0x00}, // ','
		{0x08,0x08,0x08,0x08,0x08}, // '-'
		{0x00,0x60,0x60,0x00,0x00}, // '.'
		{0x20,0x10,0x08,0x04,0x02}, // '/'
		{0x3E,0x51,0x49,0x45,0x3E}, // '0'
		{0x00,0x42,0x7F,0x40,0x00}, // '1'
		{0x42,0x61,0x51,0x49,0x46}, // '2'
		{0x21,0x41,0x45,0x4B,0x31}, // '3'
		{0x18,0x14,0x12,0x7F,0x10}, // '4'
		{0x27,0x45,0x45,0x45,0x39}, // '5'
		{0x3C,0x4A,0x49,0x49,0x30}, // '6'
		{0x01,0x71,0x09,0x05,0x03}, // '7'
		{0x36,0x49,0x49,0x49,0x36}, // '8'
		{0x06,0x49,0x49,0x29,0x1E}, // '9'
		{0x00,0x36,0x36,0x00,0x00}, // ':'
		{0x00,0x56,0x36,0x00,0x00}, // ';'
		{0x08,0x14,0x22,0x41,0x00}, // '<'
		{0x14,0x14,0x14,0x14,0x14}, // '='
		{0x00,0x41,0x22,0x14,0x08}, // '>'
		{0x02,0x01,0x51,0x09,0x06}, // '?'
		{0x32,0x49,0x79,0x41,0x3E}, // '@'
		{0x7E,0x11,0x11,0x11,0x7E}, // 'A'
		{0x7F,0x49,0x49,0x49,0x36}, // 'B'
		{0x3E,0x41,0x41,0x41,0x22}, // 'C'
		{0x7F,0x41,0x41,0x22,0x1C}, // 'D'
		{0x7F,0x49,0x49,0x49,0x41}, // 'E'
		{0x7F,0x09,0x09,0x09,0x01}, // 'F'
		{0x3E,0x41,0x49,0x49,0x7A}, // 'G'
		{0x7F,0x08,0x08,0x08,0x7F}, // 'H'
		{0x00,0x41,0x7F,0x41,0x00}, // 'I'
		{0x20,0x40,0x41,0x3F,0x01}, // 'J'
		{0x7F,0x08,0x14,0x22,0x41}, // 'K'
		{0x7F,0x40,0x40,0x40,0x40}, // 'L'
		{0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
		{0x7F,0x04,0x08,0x10,0x7F}, // 'N'
		{0x3E,0x41,0x41,0x41,0x3E}, // 'O'
		{0x7F,0x09,0x09,0x09,0x06}, // 'P'
		{0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
		{0x7F,0x09,0x19,0x29,0x46}, // 'R'
		{0x46,0x49,0x49,0x49,0x31}, // 'S'
		{0x01,0x01,0x7F,0x01,0x01}, // 'T'
		{0x3F,0x40,0x40,0x40,0x3F}, // 'U'
		{0x1F,0x20,0x40,0x20,0x1F}, // 'V'
		{0x3F,0x40,0x38,0x40,0x3F}, // 'W'
		{0x63,0x14,0x08,0x14,0x63}, // 'X'
		{0x07,0x08,0x70,0x08,0x07}, // 'Y'
		{0x61,0x51,0x49,0x45,0x43}, // 'Z'
		{0x00,0x7F,0x41,0x41,0x00}, // '['
		{0x02,0x04,0x08,0x10,0x20}, // '\'
		{0x00,0x41,0x41,0x7F,0x00}, // ']'
		{0x04,0x02,0x01,0x02,0x04}, // '^'
		{0x40,0x40,0x40,0x40,0x40}, // '_'
	};

#ifdef WII_ENABLED
_bind_texture(0); _set_vtx_layout(2); u8 r=(u8)(CLAMP(p_color.r,0.f,1.f)*255.f), g=(u8)(CLAMP(p_color.g,0.f,1.f)*255.f), b=(u8)(CLAMP(p_color.b,0.f,1.f)*255.f), a=(u8)(CLAMP(p_color.a,0.f,1.f)*255.f);
float px=p_pos.x, py=p_pos.y, ps=MAX(1.f,p_scale), qx[64], qy[64]; int qn=0;
auto flush=[&](){ if(!qn) return; GX_Begin(GX_QUADS, GX_VTXFMT2, (u16)(qn*4)); for(int i=0;i<qn;i++){ float x0=qx[i],y0=qy[i],x1=x0+ps,y1=y0+ps; GX_Position2f32(x0,y0); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,0); GX_Position2f32(x1,y0); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(1,0); GX_Position2f32(x1,y1); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(1,1); GX_Position2f32(x0,y1); GX_Color4u8(r,g,b,a); GX_TexCoord2f32(0,1); } GX_End(); qn=0; };
CharString cs = p_text.to_upper().ascii();
for (int i=0;i<cs.length();i++){ char c=cs[i]; if(c=='\n'){px=p_pos.x;py+=9.f*ps;continue;} int idx=(int)c-32; if(idx<0||idx>=64){px+=6.f*ps;continue;} for(int col=0;col<5;col++){ uint8_t bits=font5x7[idx][col]; for(int row=0;row<7;row++) if(bits&(1<<row)){ qx[qn]=px+col*ps; qy[qn]=py+row*ps; if(++qn==64) flush(); } } px+=6.f*ps; }
flush();
#endif
}

void GXRendererWii::end_2d() {
	// 2D overlay pass complete.
}
