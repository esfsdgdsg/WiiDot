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

#include "platform_config.h"

#include <cstring>
#include <malloc.h>

GXRendererWii::~GXRendererWii() {
	shutdown();
}

void GXRendererWii::_apply_quality_preset() {
	switch (config.preset) {
		case QUALITY_PERFORMANCE:
			config.max_texture_size = 64;
			config.enable_dither = true;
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
	GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
	GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));

	if (config.preset == QUALITY_RETRO) {
		GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
	} else {
		GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
	}
	GX_SetDither(config.enable_dither ? GX_TRUE : GX_FALSE);
	GX_SetCullMode(GX_CULL_BACK);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	GX_SetDispCopyGamma(GX_GM_1_0);

	guOrtho(projection_2d, 0.0f, (f32)config.height, 0.0f, (f32)config.width, 0.0f, 300.0f);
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
		GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 100.0f, zero);
		return;
	}
	GXColor fc = {
		(u8)(CLAMP(config.fog_color.r, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(config.fog_color.g, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(config.fog_color.b, 0.0f, 1.0f) * 255.0f),
		255
	};
	GX_SetFog(GX_FOG_PERSP_LIN, config.fog_start, config.fog_end, 0.1f, 200.0f, fc);
#endif
}

bool GXRendererWii::upload_texture(uint64_t p_key, const Ref<Image> &p_image) {
	if (p_key == 0 || p_image.is_null() || p_image->is_empty()) {
		return false;
	}
	if (texture_cache.has(p_key)) {
		return true;
	}

	Ref<Image> img = p_image->duplicate();
	if (img.is_null() || img->is_empty()) {
		return false;
	}
	// grab <=256px mipmap from big compressed textures so bcdec doesn't nuke MEM1
	bool was_compressed = img->is_compressed();
	if (was_compressed) {
		int max_dim = config.max_texture_size > 0 ? config.max_texture_size : 256;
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
					mip_bytes.resize(sz);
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
	if (was_compressed) {
		// bcdec outputs little-endian ABGR, swap to RGBA for big-endian ppc
		Vector<uint8_t> d = img->get_data();
		uint8_t *pw = d.ptrw();
		for (int i = 0; i + 3 < d.size(); i += 4) {
			uint8_t a = pw[i + 0], b = pw[i + 1], g = pw[i + 2], r = pw[i + 3];
			pw[i + 0] = r; pw[i + 1] = g; pw[i + 2] = b; pw[i + 3] = a;
		}
		img = Image::create_from_data(img->get_width(), img->get_height(), false, Image::FORMAT_RGBA8, d);
	}
	if (img->get_data().is_empty()) {
		return false;
	}

	int max_dim = config.max_texture_size > 0 ? config.max_texture_size : 128;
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
	// Wii GX_TF_RGBA8 requires width & height to be multiples of 4.
	w = MAX(4, (w + 3) & ~3);
	h = MAX(4, (h + 3) & ~3);
	if (w != img->get_width() || h != img->get_height()) {
		img->resize(w, h, Image::INTERPOLATE_BILINEAR);
	}

	size_t buf_size = (size_t)w * (size_t)h * 4;
	uint8_t *dst = (uint8_t *)memalign(WII_DMA_ALIGN, buf_size);
	if (!dst) {
		return false;
	}

	static uint8_t s_tex_lut[256];
	static bool s_lut_init = false;
	if (!s_lut_init) {
		s_lut_init = true;
		for (int i = 0; i < 256; i++) {
			float f = (float)i / 255.0f;
			// slight gamma lift so dark textures don't look dead on Wii GX
			s_tex_lut[i] = (u8)(CLAMP(Math::pow(f, 0.82f), 0.0f, 1.0f) * 255.0f);
		}
	}

	const uint8_t *src = img->get_data().ptr();
	uint8_t *out = dst;
	// Convert linear RGBA8 into Wii GX_TF_RGBA8 4x4 tiles (32 bytes AR + 32 bytes GB per 4x4 block).
	for (int by = 0; by < h; by += 4) {
		for (int bx = 0; bx < w; bx += 4) {
			for (int y = 0; y < 4; y++) {
				for (int x = 0; x < 4; x++) {
					const uint8_t *px = src + (((by + y) * w + (bx + x)) * 4);
					*out++ = px[3];            // A
					*out++ = s_tex_lut[px[0]]; // R
				}
			}
			for (int y = 0; y < 4; y++) {
				for (int x = 0; x < 4; x++) {
					const uint8_t *px = src + (((by + y) * w + (bx + x)) * 4);
					*out++ = s_tex_lut[px[1]]; // G
					*out++ = s_tex_lut[px[2]]; // B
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
	GX_InitTexObj(&entry.tex_obj, dst, (u16)w, (u16)h, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
	u8 filt = config.nearest_filtering ? GX_NEAR : GX_LINEAR;
	GX_InitTexObjFilterMode(&entry.tex_obj, filt, filt);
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

void GXRendererWii::_bind_texture(uint64_t p_key) {
#ifdef WII_ENABLED
	if (p_key != 0 && texture_cache.has(p_key)) {
		GX_LoadTexObj(&texture_cache[p_key].tex_obj, GX_TEXMAP0);
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
	} else {
		GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
		GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
	}
#endif
}

void GXRendererWii::_upload_gx_lights() {
#ifdef WII_ENABLED
	active_light_mask = 0;
	int count = MIN((int)frame_lights.size(), 4);
	const u8 light_ids[4] = { GX_LIGHT0, GX_LIGHT1, GX_LIGHT2, GX_LIGHT3 };

	if (count == 0) {
		// Default overhead neutral Godot ambient + top-down light when scene has no lights.
		GXLightObj light = {};
		guVector lpos_in = { 0.0f, 1000.0f, 120.0f };
		guVector lpos;
		guVecMultiplySR(view_matrix, &lpos_in, &lpos);
		GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
		GX_InitLightDir(&light, 0.0f, 0.0f, -1.0f);
		GX_InitLightColor(&light, (GXColor){ 115, 115, 115, 255 });
		GX_InitLightAttn(&light, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
		GX_LoadLightObj(&light, GX_LIGHT0);
		active_light_mask = GX_LIGHT0;
		return;
	}

	for (int i = 0; i < count; i++) {
		const LightInfo &li = frame_lights[i];
		GXLightObj light = {};
		float e = CLAMP(li.energy, 0.0f, 1.0f);
		GXColor lc = {
			(u8)(CLAMP(li.color.r * e * 0.45f, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(li.color.g * e * 0.45f, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(li.color.b * e * 0.45f, 0.0f, 1.0f) * 255.0f),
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
			// SpotLight3D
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
		GXColor bg = {
			(u8)(CLAMP(clear_color.r, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(clear_color.g, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(clear_color.b, 0.0f, 1.0f) * 255.0f),
			0xff
		};
		GX_SetCopyClear(bg, GX_MAX_Z24);
	}
#endif
}

void GXRendererWii::set_fog(bool p_enabled, float p_start, float p_end, const Color &p_color) {
	config.enable_fog = p_enabled;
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
	GX_DrawDone();
	active_fb ^= 1;
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetColorUpdate(GX_TRUE);
	GX_CopyDisp(xfb[active_fb], GX_TRUE);
	VIDEO_SetNextFramebuffer(xfb[active_fb]);
	VIDEO_Flush();
	VIDEO_WaitVSync();
#endif
}

void GXRendererWii::begin_3d(const Transform3D &p_camera_transform, float p_fov_deg, float p_near, float p_far) {
	if (!config.enable_3d) {
		return;
	}
#ifdef WII_ENABLED
	f32 aspect = config.widescreen_16_9 ? (16.0f / 9.0f) : (4.0f / 3.0f);
	guPerspective(projection_3d, p_fov_deg, aspect, p_near, p_far);
	GX_LoadProjectionMtx(projection_3d, GX_PERSPECTIVE);

	Vector3 eye = p_camera_transform.origin;
	camera_world_pos = eye;
	Vector3 forward = -p_camera_transform.basis.get_column(2);
	Vector3 up = p_camera_transform.basis.get_column(1);
	guVector g_eye = { eye.x, eye.y, eye.z };
	guVector g_look = { eye.x + forward.x, eye.y + forward.y, eye.z + forward.z };
	guVector g_up = { up.x, up.y, up.z };
	guLookAt(view_matrix, &g_eye, &g_up, &g_look);

	GX_SetCurrentMtx(GX_PNMTX0);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
	GX_SetCullMode(GX_CULL_BACK);
	GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

	_upload_gx_lights();
	GXColor amb = {
		(u8)(CLAMP(ambient_color.r, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(ambient_color.g, 0.0f, 1.0f) * 255.0f),
		(u8)(CLAMP(ambient_color.b, 0.0f, 1.0f) * 255.0f),
		255
	};
	GX_SetChanAmbColor(GX_COLOR0A0, amb);
	GX_SetChanMatColor(GX_COLOR0A0, (GXColor){ 255, 255, 255, 255 });
	GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, GX_AF_NONE);

	_setup_gx_fog();
#endif
}

void GXRendererWii::draw_mesh_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat) {
	if (!config.enable_3d || p_vertices.is_empty()) {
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

	// Godot's primitive winding matches Wii GX's default GX_CULL_BACK.
	GX_SetCullMode(p_mat.cull_mode == 2 ? GX_CULL_NONE : (p_mat.cull_mode == 1 ? GX_CULL_FRONT : GX_CULL_BACK));
	GX_SetZMode(GX_TRUE, GX_LEQUAL, p_mat.transparent ? GX_FALSE : GX_TRUE);
	if (p_mat.transparent) {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	} else {
		GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
	}
	if (p_mat.unshaded) {
		GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	} else {
		GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, active_light_mask, GX_DF_CLAMP, GX_AF_NONE);
	}
	_bind_texture(p_mat.texture_key);

	bool has_emission = (p_mat.emission.r > 0.005f || p_mat.emission.g > 0.005f || p_mat.emission.b > 0.005f);
	if (has_emission) {
		GXColor kcol = {
			(u8)(CLAMP(p_mat.emission.r, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(p_mat.emission.g, 0.0f, 1.0f) * 255.0f),
			(u8)(CLAMP(p_mat.emission.b, 0.0f, 1.0f) * 255.0f),
			0
		};
		GX_SetNumTevStages(2);
		GX_SetTevKColor(GX_KCOLOR0, kcol);
		GX_SetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K0);
		GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
		GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_KONST, GX_CC_ONE, GX_CC_CPREV);
		GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
		GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
		GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
	} else {
		GX_SetNumTevStages(1);
	}

	const int max_batch = 60000;
	int total = p_vertices.size();
	for (int offset = 0; offset < total; offset += max_batch) {
		int count = MIN(max_batch, total - offset);
		GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)count);
		for (int i = offset; i < offset + count; i++) {
			const Vertex3D &v = p_vertices[i];
			Color c = v.color * p_mat.albedo;
			GX_Position3f32(v.position.x, v.position.y, v.position.z);
			GX_Normal3f32(v.normal.x, v.normal.y, v.normal.z);
			GX_Color4u8(
					(u8)(CLAMP(c.r, 0.0f, 1.0f) * 255.0f),
					(u8)(CLAMP(c.g, 0.0f, 1.0f) * 255.0f),
					(u8)(CLAMP(c.b, 0.0f, 1.0f) * 255.0f),
					(u8)(CLAMP(c.a, 0.0f, 1.0f) * 255.0f));
			GX_TexCoord2f32(v.uv.x, v.uv.y);
		}
		GX_End();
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
	GX_LoadProjectionMtx(projection_2d, GX_ORTHOGRAPHIC);
	Mtx ident;
	guMtxIdentity(ident);
	GX_LoadPosMtxImm(ident, GX_PNMTX0);
	GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
	GX_SetNumTevStages(1);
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
	// Compact 5x7 uppercase/ASCII bitmap glyphs for crisp Wii GX UI text (Label, Button, HUD).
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
