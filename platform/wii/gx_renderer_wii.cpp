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
			config.max_texture_size = 64;
			config.enable_dither = false;
			config.nearest_filtering = true;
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

	config.width = rmode->fbWidth;
	config.height = rmode->efbHeight;

	xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
	VIDEO_Configure(rmode);
	VIDEO_SetNextFramebuffer(xfb[active_fb]);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (rmode->viTVMode & VI_NON_INTERLACE) {
		VIDEO_WaitVSync();
	}

	gp_fifo = memalign(WII_DMA_ALIGN, WII_DEFAULT_FIFO_SIZE);
	memset(gp_fifo, 0, WII_DEFAULT_FIFO_SIZE);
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
	// skip vertical deflicker blur on 480p
	GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_FALSE, rmode->vfilter);
	GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));

	// 24-bit color + Z in EFB
	GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	GX_SetDither(GX_FALSE);
	GX_SetCullMode(GX_CULL_BACK);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	GX_SetDispCopyGamma(GX_GM_1_0);

	guOrtho(projection_2d, 0.0f, (f32)config.height, 0.0f, (f32)config.width, 0.0f, 300.0f);

	// Allocate 256x256 Z8 shadow map, 256x4 Z ramp, and 64x64 normal-bump light map
	shadow_tex_buf = (uint8_t *)memalign(WII_DMA_ALIGN, 256 * 256);
	if (shadow_tex_buf) {
		memset(shadow_tex_buf, 0xFF, 256 * 256);
		DCFlushRange(shadow_tex_buf, 256 * 256);
		GX_InitTexObj(&shadow_tex_obj, shadow_tex_buf, 256, 256, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
		GX_InitTexObjLOD(&shadow_tex_obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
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

void GXRendererWii::_setup_gx_vertex_formats() {
#ifdef WII_ENABLED
	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);

	GX_SetNumChans(1);
	GX_SetNumTexGens(1);
	GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
#endif
}

void GXRendererWii::_setup_gx_fog() {
#ifdef WII_ENABLED
	if (!config.enable_fog) {
		GXColor zero = { 0, 0, 0, 0 };
		GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, cam_near, cam_far, zero);
		return;
	}
	Color fcol = _apply_tonemap_srgb(config.fog_color.srgb_to_linear());
	GXColor fc = {
		(u8)(CLAMP(fcol.r, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(fcol.g, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(fcol.b, 0.0f, 1.0f) * 255.0f),
		255
	};
	u8 ftype = config.fog_exponential ? GX_FOG_PERSP_EXP : GX_FOG_PERSP_LIN;
	GX_SetFog(ftype, MAX(cam_near, config.fog_start), MAX(config.fog_start + 1.0f, config.fog_end), cam_near, cam_far, fc);
#endif
}

bool GXRendererWii::upload_texture(uint64_t p_key, const Ref<Image> &p_image) {
	if (p_key == 0 || p_image.is_null() || p_image->is_empty()) {
		return false;
	}
	if (texture_cache.has(p_key)) {
		return true;
	}

	// Cap texture cache to prevent unbounded MEM2 growth from dynamically generated textures.
	if (texture_cache.size() >= 48) {
		for (auto it = texture_cache.begin(); it != texture_cache.end(); ) {
			auto next = it;
			++next;
			if ((it->key & 0xF000000000000000ULL) != 0xF000000000000000ULL) {
				if (it->value.buffer) {
					free(it->value.buffer);
				}
				texture_cache.remove(it);
			}
			it = next;
		}
	}

	bool is_font_atlas = (p_key & 0xF000000000000000ULL) == 0xF000000000000000ULL;
	bool needs_mod = p_image->is_compressed() || p_image->get_format() != Image::FORMAT_RGBA8;
	int max_dim = is_font_atlas ? 512 : (config.max_texture_size > 0 ? config.max_texture_size : 256);
	int orig_w = p_image->get_width();
	int orig_h = p_image->get_height();
	if (orig_w > max_dim || orig_h > max_dim || (orig_w & 3) != 0 || (orig_h & 3) != 0) {
		needs_mod = true;
	}
	Ref<Image> img = needs_mod ? Ref<Image>(p_image->duplicate()) : p_image;
	if (img.is_null() || img->is_empty()) {
		return false;
	}
	// grab <=256px mipmap from big compressed textures so bcdec doesn't nuke MEM1
	bool was_compressed = img->is_compressed();
	if (was_compressed) {
		if (img->get_width() > max_dim || img->get_height() > max_dim) {
			if (img->has_mipmaps()) {
				int mw = img->get_width();
				int mh = img->get_height();
				int mip = 0;
				int max_mip = img->get_mipmap_count();
				while (mip < max_mip && (mw > max_dim || mh > max_dim)) {
					mw = MAX(4, mw >> 1);
					mh = MAX(4, mh >> 1);
					mip++;
				}
				int64_t ofs = 0, sz = 0;
				int tw = mw, th = mh;
				img->get_mipmap_offset_size_and_dimensions(mip, ofs, sz, tw, th);
				Vector<uint8_t> raw = img->get_data();
				if (ofs >= 0 && sz > 0 && ofs + sz <= raw.size()) {
					Vector<uint8_t> mip_bytes;
					if (mip_bytes.resize(sz) != OK) {
						return false;
					}
					memcpy(mip_bytes.ptrw(), raw.ptr() + ofs, sz);
					img = Image::create_from_data(tw, th, false, img->get_format(), mip_bytes);
				} else {
					return false;
				}
			} else if ((int64_t)img->get_width() * (int64_t)img->get_height() > 512LL * 512LL) {
				return false;
			}
		}
		if (img->decompress() != OK) {
			return false;
		}
	}
	if (img->get_format() != Image::FORMAT_RGBA8) {
		img->convert(Image::FORMAT_RGBA8);
	}
	if (img->get_data().is_empty()) {
		return false;
	}

	int w = img->get_width();
	int h = img->get_height();
	if (w > max_dim || h > max_dim) {
		if (w >= h) {
			h = MAX(4, (h * max_dim) / w);
			w = max_dim;
		} else {
			w = MAX(4, (w * max_dim) / h);
			h = max_dim;
		}
	}
	w = MAX(4, (w + 3) & ~3);
	h = MAX(4, (h + 3) & ~3);
	if (w != img->get_width() || h != img->get_height()) {
		img->resize(w, h, Image::INTERPOLATE_BILINEAR);
	}

	const uint8_t *src = img->get_data().ptr();
	if (!src || img->get_data().size() < w * h * 4) {
		return false;
	}
	bool is_opaque = !is_font_atlas;
	if (is_opaque) {
		size_t npix = (size_t)w * (size_t)h;
		for (size_t pi = 0; pi < npix; pi++) {
			if (src[pi * 4 + 3] < 250) {
				is_opaque = false;
				break;
			}
		}
	}

	size_t buf_size = is_opaque ? ((size_t)w * (size_t)h * 2) : ((size_t)w * (size_t)h * 4);
	uint8_t *dst = (uint8_t *)memalign(WII_DMA_ALIGN, buf_size);
	if (!dst) {
		return false;
	}

	uint8_t *out = dst;
	if (is_opaque) {
		// Opaque textures use GX_TF_RGB565 (2B/pixel = 50% less MEM2 than RGBA8)
		for (int by = 0; by < h; by += 4) {
			for (int bx = 0; bx < w; bx += 4) {
				for (int y = 0; y < 4; y++) {
					for (int x = 0; x < 4; x++) {
						const uint8_t *px = src + (((by + y) * w + (bx + x)) * 4);
						uint16_t c565 = (uint16_t)(((px[0] & 0xF8) << 8) | ((px[1] & 0xFC) << 3) | (px[2] >> 3));
						*out++ = (uint8_t)(c565 >> 8);
						*out++ = (uint8_t)(c565 & 0xFF);
					}
				}
			}
		}
	} else {
		// Transparent/font textures use GX_TF_RGBA8 4x4 tiles (32B AR + 32B GB)
		for (int by = 0; by < h; by += 4) {
			for (int bx = 0; bx < w; bx += 4) {
				for (int y = 0; y < 4; y++) {
					for (int x = 0; x < 4; x++) {
						const uint8_t *px = src + (((by + y) * w + (bx + x)) * 4);
						*out++ = px[3]; // A
						*out++ = px[0]; // R
					}
				}
				for (int y = 0; y < 4; y++) {
					for (int x = 0; x < 4; x++) {
						const uint8_t *px = src + (((by + y) * w + (bx + x)) * 4);
						*out++ = px[1]; // G
						*out++ = px[2]; // B
					}
				}
			}
		}
	}

	TexEntry entry;
	entry.buffer = dst;
	entry.width = w;
	entry.height = h;
#ifdef WII_ENABLED
	DCFlushRange(dst, buf_size);
	u8 wrap = is_font_atlas ? GX_CLAMP : GX_REPEAT;
	u8 gx_fmt = is_opaque ? GX_TF_RGB565 : GX_TF_RGBA8;
	GX_InitTexObj(&entry.tex_obj, dst, (u16)w, (u16)h, gx_fmt, wrap, wrap, GX_FALSE);
	GX_InitTexObjFilterMode(&entry.tex_obj, (!is_font_atlas && config.nearest_filtering) ? GX_NEAR : GX_LINEAR, (!is_font_atlas && config.nearest_filtering) ? GX_NEAR : GX_LINEAR);
	GX_InitTexObjMaxAniso(&entry.tex_obj, is_font_atlas ? GX_ANISO_1 : GX_ANISO_4);
	GX_InitTexObj(&entry.tex_obj_near, dst, (u16)w, (u16)h, gx_fmt, GX_REPEAT, GX_REPEAT, GX_FALSE);
	GX_InitTexObjFilterMode(&entry.tex_obj_near, GX_NEAR, GX_NEAR);
#endif
	texture_cache[p_key] = entry;
	return true;
}

void GXRendererWii::clear_textures() {
	for (KeyValue<uint64_t, TexEntry> &E : texture_cache) {
		if (E.value.buffer) {
			free(E.value.buffer);
			E.value.buffer = nullptr;
		}
	}
	texture_cache.clear();
}

void GXRendererWii::_bind_texture(uint64_t p_key, bool p_nearest) {
#ifdef WII_ENABLED
	if (p_key != 0 && texture_cache.has(p_key)) {
		TexEntry &te = texture_cache[p_key];
		GX_LoadTexObj(p_nearest ? &te.tex_obj_near : &te.tex_obj, GX_TEXMAP0);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	} else {
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	}
#endif
}

void GXRendererWii::_upload_spec_shininess(float p_shininess) {
#ifdef WII_ENABLED
	if (Math::abs(p_shininess - last_spec_shininess) < 1.5f) {
		return;
	}
	last_spec_shininess = p_shininess;
	int count = MIN((int)frame_lights.size(), 4);
	const u8 spec_ids[4] = { GX_LIGHT4, GX_LIGHT5, GX_LIGHT6, GX_LIGHT7 };
	for (int i = 0; i < count; i++) {
		const LightInfo &li = frame_lights[i];
		if (li.specular <= 0.01f) continue;
		GXLightObj spec = {};
		Color sc = _apply_tonemap_srgb(li.color * CLAMP(li.energy, 0.0f, 4.0f));
		GX_InitLightColor(&spec, (GXColor){ (u8)(CLAMP(sc.r, 0.0f, 1.0f) * 255.0f), (u8)(CLAMP(sc.g, 0.0f, 1.0f) * 255.0f), (u8)(CLAMP(sc.b, 0.0f, 1.0f) * 255.0f), 255 });
		guVector dir_in = { li.direction.x, li.direction.y, li.direction.z };
		if (li.type == LIGHT_OMNI) {
			Vector3 d = (camera_world_pos - li.position).normalized();
			dir_in = { -d.x, -d.y, -d.z };
		}
		guVector dir_v;
		guVecMultiplySR(view_matrix, &dir_in, &dir_v);
		guVecNormalize(&dir_v);
		GX_InitSpecularDir(&spec, dir_v.x, dir_v.y, dir_v.z);
		GX_InitLightShininess(&spec, CLAMP(p_shininess, 4.0f, 128.0f));
		GX_LoadLightObj(&spec, spec_ids[i]);
	}
#endif
}

void GXRendererWii::_upload_gx_lights() {
#ifdef WII_ENABLED
	active_light_mask = 0;
	active_spec_mask = 0;
	last_spec_shininess = -1.0f;
	int count = MIN((int)frame_lights.size(), 4);
	const u8 light_ids[4] = { GX_LIGHT0, GX_LIGHT1, GX_LIGHT2, GX_LIGHT3 };
	const u8 spec_ids[4] = { GX_LIGHT4, GX_LIGHT5, GX_LIGHT6, GX_LIGHT7 };

	if (count == 0) {
		// Godot default scene view light when no Light3D exists
		GXLightObj light = {};
		guVector lpos_in = { 250.0f, 800.0f, 450.0f };
		guVector lpos;
		guVecMultiplySR(view_matrix, &lpos_in, &lpos);
		GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
		GX_InitLightDir(&light, 0.0f, 0.0f, -1.0f);
		GX_InitLightColor(&light, (GXColor){ 130, 130, 135, 255 });
		GX_InitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
		GX_LoadLightObj(&light, GX_LIGHT0);
		active_light_mask = GX_LIGHT0;
		return;
	}

	for (int i = 0; i < count; i++) {
		const LightInfo &li = frame_lights[i];
		GXLightObj light = {};
		// Godot linear energy -> perceptual GX diffuse brightness (~0.42 at energy=1.0; +hemisphere fill + base ambient matches Godot desktop!)
		Color lc_f = _apply_tonemap_srgb(li.color * CLAMP(li.energy, 0.0f, 8.0f) * 0.42f);
		GXColor lc = {
			(u8)(CLAMP(lc_f.r, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(lc_f.g, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(lc_f.b, 0.0f, 1.0f) * 255.0f),
			255
		};
		GX_InitLightColor(&light, lc);

		if (li.type == LIGHT_DIRECTIONAL) {
			guVector lpos_in = { -li.direction.x * 10000.0f, -li.direction.y * 10000.0f, -li.direction.z * 10000.0f };
			guVector lpos;
			guVecMultiplySR(view_matrix, &lpos_in, &lpos);
			GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
			GX_InitLightDir(&light, 0.0f, 0.0f, -1.0f);
			GX_InitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
		} else if (li.type == LIGHT_OMNI) {
			guVector lpos_in = { li.position.x, li.position.y, li.position.z };
			guVector lpos;
			guVecMultiply(view_matrix, &lpos_in, &lpos);
			GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
			GX_InitLightDir(&light, 0.0f, 0.0f, -1.0f);
			GX_InitLightAttnA(&light, 1.0f, 0.0f, 0.0f);
			GX_InitLightDistAttn(&light, MAX(0.5f, li.range), 0.5f, GX_DA_MEDIUM);
		} else {
			guVector lpos_in = { li.position.x, li.position.y, li.position.z };
			guVector lpos;
			guVecMultiply(view_matrix, &lpos_in, &lpos);
			GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
			guVector ldir_in = { li.direction.x, li.direction.y, li.direction.z };
			guVector ldir;
			guVecMultiplySR(view_matrix, &ldir_in, &ldir);
			guVecNormalize(&ldir);
			GX_InitLightDir(&light, ldir.x, ldir.y, ldir.z);
			GX_InitLightSpot(&light, CLAMP(li.spot_angle_deg, 5.0f, 89.0f), GX_SP_COS);
			GX_InitLightDistAttn(&light, MAX(0.5f, li.range), 0.5f, GX_DA_MEDIUM);
		}

		GX_LoadLightObj(&light, light_ids[i]);
		active_light_mask |= light_ids[i];
		if (li.specular > 0.01f) {
			active_spec_mask |= spec_ids[i];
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
		GX_LoadLightObj(&hemi, light_ids[count]);
		active_light_mask |= light_ids[count];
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
	if (shadow_tex_buf) { free(shadow_tex_buf); shadow_tex_buf = nullptr; }
	if (shadow_ramp_buf) { free(shadow_ramp_buf); shadow_ramp_buf = nullptr; }
	if (normal_light_buf) { free(normal_light_buf); normal_light_buf = nullptr; }
	if (gp_fifo) {
		free(gp_fifo);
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
#ifdef WII_ENABLED
	GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
	GX_InvVtxCache();
	GX_InvalidateTexAll();
#endif
}

void GXRendererWii::end_frame() {
#ifdef WII_ENABLED
	static u64 last_frame_ticks = 0;
	u64 now_ticks = gettime();
	active_fb ^= 1;
	GX_SetColorUpdate(GX_TRUE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	GX_Flush();
	VIDEO_SetNextFramebuffer(xfb[active_fb]);
	VIDEO_Flush();
	// Only wait for VSync when running near 60 FPS; avoids 60Hz divisor snapping (e.g. 24fps -> 15fps)
	if (last_frame_ticks != 0 && ticks_to_millisecs(now_ticks - last_frame_ticks) < 15) {
		VIDEO_WaitVSync();
	}
	last_frame_ticks = gettime();
#endif
}

void GXRendererWii::begin_shadow_pass(const Transform3D &p_camera_transform, const Vector3 &p_light_dir, float p_extent) {
	shadow_active = false;
	if (!config.enable_3d || !shadow_tex_buf || !shadow_ramp_buf) {
		return;
	}
#ifdef WII_ENABLED
	shadow_half_extent = MAX(4.0f, p_extent);
	shadow_near = 1.0f;
	shadow_far = 65.0f;

	Vector3 ldir = p_light_dir.length_squared() > 0.0001f ? p_light_dir.normalized() : Vector3(0.0f, -1.0f, 0.0f);
	Vector3 cam_fwd = -p_camera_transform.basis.get_column(2);
	Vector3 focus = p_camera_transform.origin + cam_fwd * (shadow_half_extent * 0.45f);
	Vector3 eye = focus - ldir * 30.0f;
	Vector3 up = (Math::abs(ldir.y) > 0.98f) ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);
	shadow_light_view = Transform3D(Basis::looking_at(ldir, up), eye).affine_inverse();

	Mtx44 sproj;
	guOrtho(sproj, shadow_half_extent, -shadow_half_extent, -shadow_half_extent, shadow_half_extent, shadow_near, shadow_far);
	GX_LoadProjectionMtx(sproj, GX_ORTHOGRAPHIC);
	GX_SetViewport(0.0f, 0.0f, 256.0f, 256.0f, 0.0f, 1.0f);
	GX_SetScissor(0, 0, 256, 256);
	GX_SetColorUpdate(GX_FALSE);
	GX_SetAlphaUpdate(GX_FALSE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetCullMode(GX_CULL_FRONT);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetNumChans(1);
	GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	GX_SetNumTexGens(0);
	GX_SetNumIndStages(0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	GX_SetCurrentMtx(GX_PNMTX0);
#endif
}

void GXRendererWii::draw_shadow_caster_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices) {
	if (!config.enable_3d || p_vertices.is_empty()) {
		return;
	}
#ifdef WII_ENABLED
	Transform3D mv_xf = shadow_light_view * p_model_transform;
	Mtx mv;
	const Basis &b = mv_xf.basis;
	const Vector3 &o = mv_xf.origin;
	mv[0][0] = b.rows[0][0]; mv[0][1] = b.rows[0][1]; mv[0][2] = b.rows[0][2]; mv[0][3] = o.x;
	mv[1][0] = b.rows[1][0]; mv[1][1] = b.rows[1][1]; mv[1][2] = b.rows[1][2]; mv[1][3] = o.y;
	mv[2][0] = b.rows[2][0]; mv[2][1] = b.rows[2][1]; mv[2][2] = b.rows[2][2]; mv[2][3] = o.z;
	GX_LoadPosMtxImm(mv, GX_PNMTX0);

	const int max_batch = 12000;
	int total = p_vertices.size();
	const Vertex3D *vp = p_vertices.ptr();
	for (int offset = 0; offset < total; offset += max_batch) {
		int count = MIN(max_batch, total - offset);
		GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
		for (int i = offset; i < offset + count; i++) {
			const Vertex3D &v = vp[i];
			GX_Position3f32(v.position.x, v.position.y, v.position.z);
			GX_Normal3f32(0.0f, 1.0f, 0.0f);
			GX_Color4u8(255, 255, 255, 255);
			GX_TexCoord2f32(0.0f, 0.0f);
		}
		GX_End();
		if (total > max_batch) {
			GX_Flush();
		}
	}
#endif
}

void GXRendererWii::draw_shadow_caster_indexed_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const PackedInt32Array *p_indices) {
	if (!config.enable_3d || p_pos.is_empty()) {
		return;
	}
#ifdef WII_ENABLED
	Transform3D mv_xf = shadow_light_view * p_model_transform;
	Mtx mv;
	const Basis &b = mv_xf.basis;
	const Vector3 &o = mv_xf.origin;
	mv[0][0] = b.rows[0][0]; mv[0][1] = b.rows[0][1]; mv[0][2] = b.rows[0][2]; mv[0][3] = o.x;
	mv[1][0] = b.rows[1][0]; mv[1][1] = b.rows[1][1]; mv[1][2] = b.rows[1][2]; mv[1][3] = o.y;
	mv[2][0] = b.rows[2][0]; mv[2][1] = b.rows[2][1]; mv[2][2] = b.rows[2][2]; mv[2][3] = o.z;
	GX_LoadPosMtxImm(mv, GX_PNMTX0);

	int vcount = p_pos.size();
	const Vector3 *pp = p_pos.ptr();
	const int max_batch = 12000;
	if (p_indices && !p_indices->is_empty()) {
		int total = (p_indices->size() / 3) * 3;
		const int32_t *ip = p_indices->ptr();
		for (int offset = 0; offset < total; offset += max_batch) {
			int count = MIN(max_batch, total - offset);
			GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
			for (int i = offset; i < offset + count; i++) {
				int idx = ip[i];
				if ((unsigned)idx >= (unsigned)vcount) idx = 0;
				const Vector3 &p = pp[idx];
				GX_Position3f32(p.x, p.y, p.z);
				GX_Normal3f32(0.0f, 1.0f, 0.0f);
				GX_Color4u8(255, 255, 255, 255);
				GX_TexCoord2f32(0.0f, 0.0f);
			}
			GX_End();
			GX_Flush();
		}
	}
#endif
}

void GXRendererWii::end_shadow_pass() {
#ifdef WII_ENABLED
	if (shadow_tex_buf) {
		GX_SetTexCopySrc(0, 0, 256, 256);
		GX_SetTexCopyDst(256, 256, GX_TF_Z8, GX_FALSE);
		GX_CopyTex(shadow_tex_buf, GX_TRUE);
		GX_PixModeSync();
		GX_InvalidateTexAll();
		shadow_active = true;
	}
	GX_SetViewport(0.0f, 0.0f, (f32)rmode->fbWidth, (f32)rmode->efbHeight, 0.0f, 1.0f);
	GX_SetScissor(0, 0, (u32)rmode->fbWidth, (u32)rmode->efbHeight);
	GX_SetColorUpdate(GX_TRUE);
	GX_SetAlphaUpdate(GX_TRUE);
	GX_SetNumTexGens(1);
#endif
}

void GXRendererWii::begin_3d(const Transform3D &p_camera_transform, float p_fov_deg, float p_near, float p_far, bool p_ortho, float p_ortho_size, bool p_keep_width) {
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
	GX_SetCullMode(GX_CULL_BACK);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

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
	if (!config.enable_3d || sky_state.mode == SKY_NONE) {
		return;
	}
#ifdef WII_ENABLED
	// Apply sky rotation around camera origin at a safe distance inside [near, far]
	Mtx sky_rot, mv;
	const Basis &b = sky_state.rotation;
	sky_rot[0][0] = b.rows[0][0]; sky_rot[0][1] = b.rows[0][1]; sky_rot[0][2] = b.rows[0][2]; sky_rot[0][3] = 0.0f;
	sky_rot[1][0] = b.rows[1][0]; sky_rot[1][1] = b.rows[1][1]; sky_rot[1][2] = b.rows[1][2]; sky_rot[1][3] = 0.0f;
	sky_rot[2][0] = b.rows[2][0]; sky_rot[2][1] = b.rows[2][1]; sky_rot[2][2] = b.rows[2][2]; sky_rot[2][3] = 0.0f;
	guMtxConcat(view_rot_only, sky_rot, mv);
	GX_LoadPosMtxImm(mv, GX_PNMTX0);

	GX_SetNumChans(1);
	GX_SetNumTevStages(1);
	GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetColorUpdate(GX_TRUE);
	// Z-test LEQUAL without Z-write: only fills pixels not covered by opaque geometry!
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
	GXColor zero = { 0, 0, 0, 0 };
	GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, cam_near, cam_far, zero);

	bool is_pano = (sky_state.mode == SKY_PANORAMA && sky_state.texture_key != 0 && texture_cache.has(sky_state.texture_key));
	bool has_cover = (!is_pano && sky_state.texture_key != 0 && texture_cache.has(sky_state.texture_key));
	_bind_texture((is_pano || has_cover) ? sky_state.texture_key : 0, false);

	// Locate primary directional sun for Procedural/Physical sky disk & halo
	bool has_sun = false;
	Vector3 sun_dir(0.0f, 0.5f, -0.866f);
	Color sun_col(1.0f, 0.98f, 0.92f, 1.0f);
	for (int i = 0; i < frame_lights.size(); i++) {
		if (frame_lights[i].type == LIGHT_DIRECTIONAL) {
			has_sun = true;
			sun_dir = -frame_lights[i].direction.normalized();
			sun_col = frame_lights[i].color * CLAMP(frame_lights[i].energy, 0.2f, 3.0f);
			break;
		}
	}

	float inv_sky_curve = 0.6f / MAX(0.005f, sky_state.sky_curve);
	float inv_ground_curve = 0.6f / MAX(0.005f, sky_state.ground_curve);
	float sun_cos_max = Math::cos(Math::deg_to_rad(CLAMP(sky_state.sun_angle_max_deg, 1.0f, 90.0f)));
	float sun_cos_disk = Math::cos(Math::deg_to_rad(1.8f));
	float inv_sun_curve = 1.0f / MAX(0.01f, sky_state.sun_curve);
	float radius = CLAMP(cam_far * 0.65f, 30.0f, 800.0f);

	auto eval_sky_color = [&](const Vector3 &d) -> Color {
		if (is_pano) {
			return _apply_tonemap_srgb(Color(1, 1, 1, 1) * sky_state.energy_multiplier);
		}
		float vy = CLAMP(d.y, -1.0f, 1.0f);
		Color c;
		if (vy >= 0.0f) {
			// Exact Godot ProceduralSkyMaterial formula from scene/resources/3d/sky_material.cpp
			float t = CLAMP(Math::pow(1.0f - vy, inv_sky_curve), 0.0f, 1.0f);
			c = sky_state.sky_top_color.lerp(sky_state.sky_horizon_color, t) * sky_state.sky_energy;
			if (has_sun) {
				float sa = sun_dir.dot(d);
				if (sa > sun_cos_disk) {
					c = sun_col;
				} else if (sa > sun_cos_max) {
					float c2 = (sun_cos_disk - sa) / MAX(0.0001f, sun_cos_disk - sun_cos_max);
					float halo = CLAMP(Math::pow(1.0f - c2, inv_sun_curve), 0.0f, 1.0f);
					c = c.lerp(sun_col, halo);
				}
			}
		} else {
			float t = CLAMP(Math::pow(1.0f + vy, inv_ground_curve), 0.0f, 1.0f);
			c = sky_state.ground_bottom_color.lerp(sky_state.ground_horizon_color, t) * sky_state.ground_energy;
		}
		c = c.srgb_to_linear() * sky_state.energy_multiplier;
		if (has_cover) {
			c = c * sky_state.cover_modulate.srgb_to_linear();
		}
		return _apply_tonemap_srgb(c);
	};

	const int segs_u = 16;
	const int segs_v = 8;
	Color ring_col[segs_v + 1];
	bool uniform_ring = (!has_sun && !is_pano);
	if (uniform_ring) {
		for (int j = 0; j <= segs_v; j++) {
			float phi = ((float)j / (float)segs_v) * (float)Math::PI;
			ring_col[j] = eval_sky_color(Vector3(Math::sin(phi), Math::cos(phi), 0.0f));
		}
	}
	for (int j = 0; j < segs_v; j++) {
		float v0 = (float)j / (float)segs_v;
		float v1 = (float)(j + 1) / (float)segs_v;
		float phi0 = v0 * (float)Math::PI;
		float phi1 = v1 * (float)Math::PI;
		float y0 = Math::cos(phi0), r0 = Math::sin(phi0);
		float y1 = Math::cos(phi1), r1 = Math::sin(phi1);

		GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16)((segs_u + 1) * 2));
		for (int i = 0; i <= segs_u; i++) {
			float u = (float)i / (float)segs_u;
			float theta = u * (float)(Math::PI * 2.0);
			float sx = Math::sin(theta);
			float cz = -Math::cos(theta);

			Vector3 d0(r0 * sx, y0, r0 * cz);
			Color c0 = uniform_ring ? ring_col[j] : eval_sky_color(d0);
			GX_Position3f32(d0.x * radius, d0.y * radius, d0.z * radius);
			GX_Normal3f32(0.0f, 1.0f, 0.0f);
			GX_Color4u8((u8)(c0.r * 255.0f), (u8)(c0.g * 255.0f), (u8)(c0.b * 255.0f), 255);
			GX_TexCoord2f32(u, v0);

			Vector3 d1(r1 * sx, y1, r1 * cz);
			Color c1 = uniform_ring ? ring_col[j + 1] : eval_sky_color(d1);
			GX_Position3f32(d1.x * radius, d1.y * radius, d1.z * radius);
			GX_Normal3f32(0.0f, 1.0f, 0.0f);
			GX_Color4u8((u8)(c1.r * 255.0f), (u8)(c1.g * 255.0f), (u8)(c1.b * 255.0f), 255);
			GX_TexCoord2f32(u, v1);
		}
		GX_End();
	}

	// Restore 3D state for transparent pass
	GX_SetNumChans(2);
	_setup_gx_fog();
#endif
}

void GXRendererWii::_submit_verts(const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat) {
#ifdef WII_ENABLED
	Color alb = _adjust_color(p_mat.albedo);
	bool has_uv_xform = (p_mat.uv_scale != Vector2(1.0f, 1.0f) || p_mat.uv_offset != Vector2(0.0f, 0.0f));
	u8 base_r = (u8)(CLAMP(alb.r, 0.0f, 1.0f) * 255.0f);
	u8 base_g = (u8)(CLAMP(alb.g, 0.0f, 1.0f) * 255.0f);
	u8 base_b = (u8)(CLAMP(alb.b, 0.0f, 1.0f) * 255.0f);
	u8 base_a = (u8)(CLAMP(alb.a, 0.0f, 1.0f) * 255.0f);

	const int max_batch = 12000;
	int total = p_vertices.size();
	const Vertex3D *vp = p_vertices.ptr();
	for (int offset = 0; offset < total; offset += max_batch) {
		int count = MIN(max_batch, total - offset);
		GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
		if (!p_mat.use_vertex_color && !has_uv_xform && !p_mat.uv1_triplanar) {
			for (int i = offset; i < offset + count; i++) {
				const Vertex3D &v = vp[i];
				GX_Position3f32(v.position.x, v.position.y, v.position.z);
				GX_Normal3f32(v.normal.x, v.normal.y, v.normal.z);
				GX_Color4u8(base_r, base_g, base_b, base_a);
				GX_TexCoord2f32(v.uv.x, v.uv.y);
			}
		} else {
			for (int i = offset; i < offset + count; i++) {
				const Vertex3D &v = vp[i];
				float tu, tv;
				if (p_mat.uv1_triplanar) {
					Vector3 tp = p_mat.uv1_world_triplanar ? current_model_xform.xform(v.position) : v.position;
					Vector3 tn = p_mat.uv1_world_triplanar ? current_model_xform.basis.xform(v.normal) : v.normal;
					float ax = Math::abs(tn.x), ay = Math::abs(tn.y), az = Math::abs(tn.z);
					if (ay >= ax && ay >= az) {
						tu = tp.x * p_mat.uv_scale.x + p_mat.uv_offset.x;
						tv = tp.z * p_mat.uv_scale.y + p_mat.uv_offset.y;
					} else if (ax >= az) {
						tu = tp.z * p_mat.uv_scale.x + p_mat.uv_offset.x;
						tv = -tp.y * p_mat.uv_scale.y + p_mat.uv_offset.y;
					} else {
						tu = tp.x * p_mat.uv_scale.x + p_mat.uv_offset.x;
						tv = -tp.y * p_mat.uv_scale.y + p_mat.uv_offset.y;
					}
				} else {
					tu = has_uv_xform ? (v.uv.x * p_mat.uv_scale.x + p_mat.uv_offset.x) : v.uv.x;
					tv = has_uv_xform ? (v.uv.y * p_mat.uv_scale.y + p_mat.uv_offset.y) : v.uv.y;
				}
				GX_Position3f32(v.position.x, v.position.y, v.position.z);
				GX_Normal3f32(v.normal.x, v.normal.y, v.normal.z);
				if (p_mat.use_vertex_color) {
					Color c = v.color * alb;
					GX_Color4u8(
							(u8)(CLAMP(c.r, 0.0f, 1.0f) * 255.0f),
							(u8)(CLAMP(c.g, 0.0f, 1.0f) * 255.0f),
							(u8)(CLAMP(c.b, 0.0f, 1.0f) * 255.0f),
							(u8)(CLAMP(c.a, 0.0f, 1.0f) * 255.0f));
				} else {
					GX_Color4u8(base_r, base_g, base_b, base_a);
				}
				GX_TexCoord2f32(tu, tv);
			}
		}
		GX_End();
		if (total > max_batch) {
			GX_Flush();
		}
	}
#endif
}

static void _submit_indexed_verts(const Vector<Vector3> &p_pos, const Vector<Vector3> &p_norm, const PackedVector2Array *p_uvs, const PackedInt32Array *p_indices, const GXRendererWii::MaterialState &p_mat) {
#ifdef WII_ENABLED
	int vcount = p_pos.size();
	if (vcount == 0) {
		return;
	}
	const Vector3 *pp = p_pos.ptr();
	const Vector3 *np = (p_norm.size() == vcount) ? p_norm.ptr() : nullptr;
	const Vector2 *uvp = (p_uvs && !p_uvs->is_empty()) ? p_uvs->ptr() : nullptr;
	int uvcount = uvp ? p_uvs->size() : 0;

	Color alb = p_mat.albedo;
	u8 cr = (u8)(CLAMP(alb.r, 0.0f, 1.0f) * 255.0f);
	u8 cg = (u8)(CLAMP(alb.g, 0.0f, 1.0f) * 255.0f);
	u8 cb = (u8)(CLAMP(alb.b, 0.0f, 1.0f) * 255.0f);
	u8 ca = (u8)(CLAMP(alb.a, 0.0f, 1.0f) * 255.0f);

	const int max_batch = 12000;
	if (p_indices && !p_indices->is_empty()) {
		int total = (p_indices->size() / 3) * 3;
		const int32_t *ip = p_indices->ptr();
		for (int offset = 0; offset < total; offset += max_batch) {
			int count = MIN(max_batch, total - offset);
			GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
			for (int i = offset; i < offset + count; i++) {
				int idx = ip[i];
				if ((unsigned)idx >= (unsigned)vcount) idx = 0;
				const Vector3 &p = pp[idx];
				GX_Position3f32(p.x, p.y, p.z);
				if (np) {
					const Vector3 &n = np[idx];
					GX_Normal3f32(n.x, n.y, n.z);
				} else {
					GX_Normal3f32(0.0f, 1.0f, 0.0f);
				}
				GX_Color4u8(cr, cg, cb, ca);
				if (uvp && idx < uvcount) {
					GX_TexCoord2f32(uvp[idx].x, uvp[idx].y);
				} else {
					GX_TexCoord2f32(0.0f, 0.0f);
				}
			}
			GX_End();
			GX_Flush();
		}
	} else {
		int total = (vcount / 3) * 3;
		for (int offset = 0; offset < total; offset += max_batch) {
			int count = MIN(max_batch, total - offset);
			GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
			for (int i = offset; i < offset + count; i++) {
				const Vector3 &p = pp[i];
				GX_Position3f32(p.x, p.y, p.z);
				if (np) {
					const Vector3 &n = np[i];
					GX_Normal3f32(n.x, n.y, n.z);
				} else {
					GX_Normal3f32(0.0f, 1.0f, 0.0f);
				}
				GX_Color4u8(cr, cg, cb, ca);
				if (uvp && i < uvcount) {
					GX_TexCoord2f32(uvp[i].x, uvp[i].y);
				} else {
					GX_TexCoord2f32(0.0f, 0.0f);
				}
			}
			GX_End();
			GX_Flush();
		}
	}
#endif
}

void GXRendererWii::draw_indexed_mesh_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const Vector<Vector3> &p_norm, const PackedVector2Array *p_uvs, const PackedInt32Array *p_indices, const MaterialState &p_mat) {
	if (!config.enable_3d || p_pos.is_empty()) {
		return;
	}
#ifdef WII_ENABLED
	Mtx model, mv;
	const Basis &b = p_model_transform.basis;
	const Vector3 &o = p_model_transform.origin;
	model[0][0] = b.rows[0][0]; model[0][1] = b.rows[0][1]; model[0][2] = b.rows[0][2]; model[0][3] = o.x;
	model[1][0] = b.rows[1][0]; model[1][1] = b.rows[1][1]; model[1][2] = b.rows[1][2]; model[1][3] = o.y;
	model[2][0] = b.rows[2][0]; model[2][1] = b.rows[2][1]; model[2][2] = b.rows[2][2]; model[2][3] = o.z;
	guMtxConcat(view_matrix, model, mv);
	GX_LoadPosMtxImm(mv, GX_PNMTX0);
	Mtx nrm;
	if (guMtxInvXpose(mv, nrm)) {
		GX_LoadNrmMtxImm(nrm, GX_PNMTX0);
	} else {
		GX_LoadNrmMtxImm(mv, GX_PNMTX0);
	}

	if (p_mat.cull_mode == 0) {
		GX_SetCullMode(GX_CULL_FRONT);
	} else if (p_mat.cull_mode == 1) {
		GX_SetCullMode(GX_CULL_BACK);
	} else {
		GX_SetCullMode(GX_CULL_NONE);
	}
	GX_SetZMode(GX_TRUE, GX_LEQUAL, p_mat.transparent ? GX_FALSE : GX_TRUE);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
	GX_SetNumChans(1);
	if (p_mat.unshaded) {
		GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	} else {
		GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, active_light_mask ? GX_AF_SPOT : GX_AF_NONE);
	}
	bool has_tex = (p_mat.texture_key != 0 && has_texture(p_mat.texture_key));
	if (has_tex) {
		_bind_texture(p_mat.texture_key);
	}
	GX_SetNumTevStages(1);
	if (has_tex) {
		GX_SetNumTexGens(1);
		GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	} else {
		GX_SetNumTexGens(0);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	}
	_submit_indexed_verts(p_pos, p_norm, p_uvs, p_indices, p_mat);
	GX_SetNumTexGens(1);
#endif
}

void GXRendererWii::draw_mesh_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat) {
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
	Mtx nrm;
	if (guMtxInvXpose(mv, nrm)) {
		GX_LoadNrmMtxImm(nrm, GX_PNMTX0);
	} else {
		GX_LoadNrmMtxImm(mv, GX_PNMTX0);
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
	GX_SetCullMode(gx_cull);

	bool has_emission = (p_mat.emission.r > 0.005f || p_mat.emission.g > 0.005f || p_mat.emission.b > 0.005f);
	bool strong_neon = (p_mat.emission.r > 0.35f || p_mat.emission.g > 0.35f || p_mat.emission.b > 0.35f);

	// Per-material fog override (keep strong neon emission vibrant instead of washed out by dark fog)
	if ((p_mat.disable_fog || strong_neon) && config.enable_fog) {
		GXColor zero = { 0, 0, 0, 0 };
		GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, cam_near, cam_far, zero);
	} else if (config.enable_fog) {
		_setup_gx_fog();
	}

	// Check if any omni/spot light requires GX_AF_SPOT attenuation
	bool has_local_light = false;
	for (int i = 0; i < frame_lights.size() && i < 4; i++) {
		if (frame_lights[i].type != LIGHT_DIRECTIONAL) {
			has_local_light = true;
			break;
		}
	}

	// diffuse + specular lighting
	bool use_spec = (!p_mat.unshaded && active_spec_mask != 0 && p_mat.specular > 0.02f && p_mat.roughness < 0.98f);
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
	int num_ind = 0;
	GX_SetTevDirect(GX_TEVSTAGE0);

	bool has_detail = (p_mat.detail_texture_key != 0 && texture_cache.has(p_mat.detail_texture_key));
	if (has_detail) {
		TexEntry &dte = texture_cache[p_mat.detail_texture_key];
		GX_LoadTexObj(p_mat.nearest_filter ? &dte.tex_obj_near : &dte.tex_obj, GX_TEXMAP1);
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

	bool has_normal = (!p_mat.unshaded && p_mat.normal_texture_key != 0 && normal_light_buf && texture_cache.has(p_mat.normal_texture_key));
	if (has_normal) {
		TexEntry &nte = texture_cache[p_mat.normal_texture_key];
		GX_LoadTexObj(p_mat.nearest_filter ? &nte.tex_obj_near : &nte.tex_obj, GX_TEXMAP2);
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

		float ns = CLAMP(p_mat.normal_scale * 0.28f, -0.95f, 0.95f);
		f32 ind_mtx[2][3] = { { ns, 0.0f, 0.0f }, { 0.0f, ns, 0.0f } };
		GX_SetIndTexMatrix(GX_ITM_0, ind_mtx, 0);
		GX_SetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD0, GX_TEXMAP2);
		GX_SetIndTexCoordScale(GX_INDTEXSTAGE0, GX_ITS_1, GX_ITS_1);
		num_ind = 1;

		u8 st = (u8)stages++;
		GX_SetTevSwapMode(st, GX_TEV_SWAP0, GX_TEV_SWAP0);
		GX_SetTevOrder(st, GX_TEXCOORD3, GX_TEXMAP3, GX_COLORNULL);
		GX_SetTevIndirect(st, GX_INDTEXSTAGE0, GX_ITF_8, GX_ITB_ST, GX_ITM_0, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE, GX_ITBA_OFF);
		// Perturbed surface shading: CPREV * TEXC (boosted slightly with CS_SCALE_2 or blended)
		GX_SetTevColorIn(st, GX_CC_ZERO, GX_CC_CPREV, GX_CC_TEXC, GX_CC_ZERO);
		GX_SetTevColorOp(st, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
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
		bool do_prepass = (p_mat.depth_draw_mode != 2) && (p_mat.depth_prepass || p_mat.depth_draw_mode == 1 || p_mat.albedo.a >= 0.95f);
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

	if (num_ind > 0 || num_texgens > 1) {
		for (int s = 0; s < stages; s++) {
			GX_SetTevDirect((u8)s);
		}
		GX_SetNumIndStages(0);
		GX_SetNumTexGens(1);
	}
#endif
}

void GXRendererWii::end_3d() {
	// 3D pass complete.
}

void GXRendererWii::begin_2d() {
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
		// Use 854x480 logical 2D space in 16:9 anamorphic mode so UI/text have 1:1 square pixels on widescreen displays.
		f32 ortho_w = config.widescreen_16_9 ? 854.0f : 640.0f;
		guOrtho(projection_2d, 0.0f, 480.0f, 0.0f, ortho_w, -1.0f, 1.0f);
	}
	GX_LoadProjectionMtx(projection_2d, GX_ORTHOGRAPHIC);
	Mtx ident;
	guMtxIdentity(ident);
	GX_LoadPosMtxImm(ident, GX_PNMTX0);
	GX_SetNumChans(1);
	GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	GX_SetNumTevStages(1);
	GX_SetColorUpdate(GX_TRUE);
	GX_SetZCompLoc(GX_TRUE);
	GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);
	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	GXColor zero = { 0, 0, 0, 0 };
	GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 100.0f, zero);
#endif
}

void GXRendererWii::draw_rect_2d(const Rect2 &p_rect, const Color &p_color) {
	_bind_texture(0);
	draw_quad_2d(p_rect, Rect2(0, 0, 1, 1), p_color);
}

void GXRendererWii::draw_rect_outline_2d(const Rect2 &p_rect, const Color &p_color, float p_width) {
	float w = MAX(1.0f, p_width);
	_bind_texture(0);
	draw_quad_2d(Rect2(p_rect.position.x, p_rect.position.y, p_rect.size.x, w), Rect2(0, 0, 1, 1), p_color);
	draw_quad_2d(Rect2(p_rect.position.x, p_rect.position.y + p_rect.size.y - w, p_rect.size.x, w), Rect2(0, 0, 1, 1), p_color);
	draw_quad_2d(Rect2(p_rect.position.x, p_rect.position.y, w, p_rect.size.y), Rect2(0, 0, 1, 1), p_color);
	draw_quad_2d(Rect2(p_rect.position.x + p_rect.size.x - w, p_rect.position.y, w, p_rect.size.y), Rect2(0, 0, 1, 1), p_color);
}

static Vector<Vector2> _build_rounded_ring(const Rect2 &p_rect, float p_radius) {
	Vector<Vector2> ring;
	float r = CLAMP(p_radius, 0.0f, MIN(p_rect.size.x, p_rect.size.y) * 0.5f);
	float x0 = p_rect.position.x;
	float y0 = p_rect.position.y;
	float x1 = x0 + p_rect.size.x;
	float y1 = y0 + p_rect.size.y;
	const int segs = 5;
	Vector2 centers[4] = {
		Vector2(x1 - r, y0 + r),
		Vector2(x1 - r, y1 - r),
		Vector2(x0 + r, y1 - r),
		Vector2(x0 + r, y0 + r),
	};
	float start_ang[4] = { -Math::PI * 0.5f, 0.0f, Math::PI * 0.5f, Math::PI };
	for (int c = 0; c < 4; c++) {
		for (int s = 0; s <= segs; s++) {
			float a = start_ang[c] + (Math::PI * 0.5f) * ((float)s / (float)segs);
			ring.push_back(centers[c] + Vector2(Math::cos(a) * r, Math::sin(a) * r));
		}
	}
	return ring;
}

void GXRendererWii::draw_rounded_rect_2d(const Rect2 &p_rect, const Color &p_color, float p_radius) {
	if (p_radius <= 1.0f) {
		draw_rect_2d(p_rect, p_color);
		return;
	}
	Vector<Vector2> ring = _build_rounded_ring(p_rect, p_radius);
	Vector2 center = p_rect.position + p_rect.size * 0.5f;
	Vector<Vector2> tris;
	int n = ring.size();
	tris.resize(n * 3);
	for (int i = 0; i < n; i++) {
		tris.write[i * 3 + 0] = center;
		tris.write[i * 3 + 1] = ring[i];
		tris.write[i * 3 + 2] = ring[(i + 1) % n];
	}
	draw_triangles_2d(tris, p_color);
}

void GXRendererWii::draw_rounded_rect_outline_2d(const Rect2 &p_rect, const Color &p_color, float p_width, float p_radius) {
	if (p_radius <= 1.0f) {
		draw_rect_outline_2d(p_rect, p_color, p_width);
		return;
	}
	float w = MAX(1.0f, p_width);
	Vector<Vector2> outer = _build_rounded_ring(p_rect, p_radius);
	Rect2 inner_rect(p_rect.position + Vector2(w, w), Vector2(MAX(1.0f, p_rect.size.x - w * 2.0f), MAX(1.0f, p_rect.size.y - w * 2.0f)));
	Vector<Vector2> inner = _build_rounded_ring(inner_rect, MAX(0.0f, p_radius - w));
	int n = MIN(outer.size(), inner.size());
	Vector<Vector2> tris;
	tris.resize(n * 6);
	for (int i = 0; i < n; i++) {
		int j = (i + 1) % n;
		tris.write[i * 6 + 0] = outer[i];
		tris.write[i * 6 + 1] = outer[j];
		tris.write[i * 6 + 2] = inner[j];
		tris.write[i * 6 + 3] = outer[i];
		tris.write[i * 6 + 4] = inner[j];
		tris.write[i * 6 + 5] = inner[i];
	}
	draw_triangles_2d(tris, p_color);
}

void GXRendererWii::draw_triangles_2d(const Vector<Vector2> &p_points, const Color &p_color) {
	if (!config.enable_2d || p_points.size() < 3) {
		return;
	}
#ifdef WII_ENABLED
	_bind_texture(0);
	u8 r = (u8)(CLAMP(p_color.r, 0.0f, 1.0f) * 255.0f);
	u8 g = (u8)(CLAMP(p_color.g, 0.0f, 1.0f) * 255.0f);
	u8 b = (u8)(CLAMP(p_color.b, 0.0f, 1.0f) * 255.0f);
	u8 a = (u8)(CLAMP(p_color.a, 0.0f, 1.0f) * 255.0f);
	int count = (p_points.size() / 3) * 3;
	GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
	for (int i = 0; i < count; i++) {
		GX_Position3f32(p_points[i].x, p_points[i].y, 0.0f);
		GX_Normal3f32(0.0f, 0.0f, 1.0f);
		GX_Color4u8(r, g, b, a);
		GX_TexCoord2f32(0.0f, 0.0f);
	}
	GX_End();
#endif
}

void GXRendererWii::draw_textured_rect_2d(const Rect2 &p_rect, uint64_t p_tex_key, const Rect2 &p_uv_rect, const Color &p_modulate) {
	_bind_texture(p_tex_key);
	draw_quad_2d(p_rect, p_uv_rect, p_modulate);
}

void GXRendererWii::draw_textured_quad_2d(const Vector2 &p0, const Vector2 &p1, const Vector2 &p2, const Vector2 &p3, uint64_t p_tex_key, const Rect2 &p_uv_rect, const Color &p_modulate) {
	if (!config.enable_2d) {
		return;
	}
#ifdef WII_ENABLED
	_bind_texture(p_tex_key);
	u8 r = (u8)(CLAMP(p_modulate.r, 0.0f, 1.0f) * 255.0f);
	u8 g = (u8)(CLAMP(p_modulate.g, 0.0f, 1.0f) * 255.0f);
	u8 b = (u8)(CLAMP(p_modulate.b, 0.0f, 1.0f) * 255.0f);
	u8 a = (u8)(CLAMP(p_modulate.a, 0.0f, 1.0f) * 255.0f);
	f32 u0 = p_uv_rect.position.x;
	f32 v0 = p_uv_rect.position.y;
	f32 u1 = u0 + p_uv_rect.size.x;
	f32 v1 = v0 + p_uv_rect.size.y;
	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	GX_Position3f32(p0.x, p0.y, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u0, v0);
	GX_Position3f32(p1.x, p1.y, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u1, v0);
	GX_Position3f32(p2.x, p2.y, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u1, v1);
	GX_Position3f32(p3.x, p3.y, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u0, v1);
	GX_End();
#endif
}

void GXRendererWii::draw_quad_2d(const Rect2 &p_rect, const Rect2 &p_uv_rect, const Color &p_modulate) {
	if (!config.enable_2d) {
		return;
	}
#ifdef WII_ENABLED
	u8 r = (u8)(CLAMP(p_modulate.r, 0.0f, 1.0f) * 255.0f);
	u8 g = (u8)(CLAMP(p_modulate.g, 0.0f, 1.0f) * 255.0f);
	u8 b = (u8)(CLAMP(p_modulate.b, 0.0f, 1.0f) * 255.0f);
	u8 a = (u8)(CLAMP(p_modulate.a, 0.0f, 1.0f) * 255.0f);

	f32 x0 = p_rect.position.x;
	f32 y0 = p_rect.position.y;
	f32 x1 = x0 + p_rect.size.x;
	f32 y1 = y0 + p_rect.size.y;

	f32 u0 = p_uv_rect.position.x;
	f32 v0 = p_uv_rect.position.y;
	f32 u1 = u0 + p_uv_rect.size.x;
	f32 v1 = v0 + p_uv_rect.size.y;

	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	GX_Position3f32(x0, y0, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u0, v0);
	GX_Position3f32(x1, y0, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u1, v0);
	GX_Position3f32(x1, y1, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u1, v1);
	GX_Position3f32(x0, y1, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a); GX_TexCoord2f32(u0, v1);
	GX_End();
#endif
}

void GXRendererWii::draw_text_2d(const Vector2 &p_pos, const String &p_text, float p_scale, const Color &p_color) {
	if (!config.enable_2d || p_text.is_empty()) {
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

	_bind_texture(0);
	float px = p_pos.x;
	float py = p_pos.y;
	float ps = MAX(1.0f, p_scale);
	CharString cs = p_text.to_upper().ascii();
	for (int i = 0; i < cs.length(); i++) {
		char c = cs[i];
		if (c == '\n') {
			px = p_pos.x;
			py += 9.0f * ps;
			continue;
		}
		int idx = (int)c - 32;
		if (idx < 0 || idx >= 64) {
			px += 6.0f * ps;
			continue;
		}
		for (int col = 0; col < 5; col++) {
			uint8_t bits = font5x7[idx][col];
			for (int row = 0; row < 7; row++) {
				if (bits & (1 << row)) {
					draw_quad_2d(Rect2(px + col * ps, py + row * ps, ps, ps), Rect2(0, 0, 1, 1), p_color);
				}
			}
		}
		px += 6.0f * ps;
	}
}

void GXRendererWii::end_2d() {
	// 2D overlay pass complete.
}
