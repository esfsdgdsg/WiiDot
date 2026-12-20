/**************************************************************************/
/*  gx_renderer_wii.h                                                     */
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

#pragma once

#include "core/io/image.h"
#include "core/math/color.h"
#include "core/math/rect2.h"
#include "core/math/transform_3d.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

#ifdef WII_ENABLED
#include <gccore.h>
#endif

// Wii GX renderer (3D/2D, lighting, skybox, textures)
class GXRendererWii {
public:
	enum QualityPreset {
		QUALITY_PERFORMANCE = 0, // 64px max textures, nearest filter
		QUALITY_BALANCED = 1,    // 256px max textures, bilinear filter, RGB8+Z24
		QUALITY_RETRO = 2,       // 256px max textures, bilinear filter, RGB8+Z24
	};

	enum LightType {
		LIGHT_DIRECTIONAL = 0,
		LIGHT_OMNI = 1,
		LIGHT_SPOT = 2,
	};

	enum SkyMode {
		SKY_NONE = 0,
		SKY_PROCEDURAL = 1,
		SKY_PANORAMA = 2,
		SKY_PHYSICAL = 3,
	};

	struct LightInfo {
		LightType type = LIGHT_DIRECTIONAL;
		Vector3 position;
		Vector3 direction = Vector3(0, -1, 0);
		Color color = Color(1, 1, 1, 1);
		float energy = 1.0f;
		float specular = 0.5f;
		float range = 10.0f;
		float spot_angle_deg = 45.0f;
		bool shadow_enabled = false;
	};

	struct TonemapState {
		int mode = 0; // 0=LINEAR, 1=REINHARDT, 2=FILMIC, 3=ACES, 4=AGX
		float exposure = 1.0f;
		float white = 1.0f;
		bool adj_enabled = false;
		float brightness = 1.0f;
		float contrast = 1.0f;
		float saturation = 1.0f;
	};

	struct SkyState {
		SkyMode mode = SKY_NONE;
		Basis rotation;
		Color sky_top_color = Color(0.385f, 0.454f, 0.55f, 1.0f);
		Color sky_horizon_color = Color(0.646f, 0.656f, 0.67f, 1.0f);
		float sky_curve = 0.15f;
		float sky_energy = 1.0f;
		Color ground_bottom_color = Color(0.2f, 0.169f, 0.133f, 1.0f);
		Color ground_horizon_color = Color(0.646f, 0.656f, 0.67f, 1.0f);
		float ground_curve = 0.02f;
		float ground_energy = 1.0f;
		float sun_angle_max_deg = 30.0f;
		float sun_curve = 0.15f;
		float energy_multiplier = 1.0f;
		uint64_t texture_key = 0; // Panorama or sky_cover texture
		Color cover_modulate = Color(1, 1, 1, 1);
	};

	struct Config {
		int width = 640;
		int height = 480;
		bool widescreen_16_9 = true;
		bool progressive_480p = true;
		bool enable_3d = true;
		bool enable_2d = true;
		bool enable_fog = false;
		bool fog_exponential = false;
		bool enable_dither = false;
		bool nearest_filtering = false;
		int max_texture_size = 256;
		float fog_start = 18.0f;
		float fog_end = 65.0f;
		Color fog_color = Color(0.55f, 0.62f, 0.72f, 1.0f);
		QualityPreset preset = QUALITY_BALANCED;
	};

	struct Vertex3D {
		Vector3 position;
		Vector3 normal;
		Vector2 uv;
		uint8_t r = 255, g = 255, b = 255, a = 255;
	};

	struct GpuMesh {
int16_t *pos_s16 = nullptr;
int8_t *nrm_s8 = nullptr;
void *uv_buf = nullptr;
uint8_t *dl_buf = nullptr;
uint32_t dl_size = 0;
uint32_t gpu_bytes = 0;
Vector3 mid;
Vector3 half = Vector3(1, 1, 1);
uint8_t has_nrm = 0;
uint8_t has_uv = 0;
uint8_t uv_is_f32 = 0;
uint8_t idx_is_8 = 0;
uint8_t vtxfmt = 4;
};

static bool build_gpu_mesh(GpuMesh &r_out, const Vector<Vector3> &p_pos, const Vector<Vector3> *p_nrm, const PackedVector2Array *p_uv, const PackedInt32Array *p_idx, bool p_want_uv = true);
static void free_gpu_mesh(GpuMesh &r_gm);
	static void sync_gpu();
	static void defer_free_gpu_mesh(GpuMesh &r_gm);

struct MaterialState {
		uint64_t texture_key = 0;
		uint64_t normal_texture_key = 0;
		float normal_scale = 1.0f;
		uint64_t detail_texture_key = 0;
		int tev_combine_mode = 0; // 0=MODULATE, 1=ADD, 2=BLEND, 3=DECAL, 4=REPLACE
		int blend_mode = 0;       // 0=OPAQUE, 1=ALPHA, 2=ADD, 3=MUL, 4=ALPHA_SCISSOR
		Vector2 detail_uv_scale = Vector2(1.0f, 1.0f);
		Vector2 detail_uv_offset = Vector2(0.0f, 0.0f);
		Color albedo = Color(1, 1, 1, 1);
		Color emission = Color(0, 0, 0, 0);
		float metallic = 0.0f;
		float roughness = 1.0f;
		float specular = 0.5f;
		bool unshaded = false;
		bool transparent = false;
		bool alpha_scissor = false;
		float alpha_scissor_threshold = 0.5f;
		bool depth_prepass = false;
		int depth_draw_mode = 0; // 0=OPAQUE_ONLY, 1=ALWAYS, 2=DISABLED
		bool no_depth_test = false;
		bool disable_fog = false;
		bool nearest_filter = false;
		bool use_vertex_color = false;
		Vector2 uv_scale = Vector2(1.0f, 1.0f);
		Vector2 uv_offset = Vector2(0.0f, 0.0f);
		bool uv1_triplanar = false;
		bool uv1_world_triplanar = false;
		int cull_mode = 0; // 0=BACK, 1=FRONT, 2=NONE
	};

private:
	struct TexEntry {
		void *buffer = nullptr;
		int width = 0;
		int height = 0;
		uint32_t bytes = 0;
		uint32_t last_used_frame = 0;
#ifdef WII_ENABLED
		GXTexObj tex_obj;
		GXTexObj tex_obj_near;
#endif
	};

	Config config;
	// Reuse GX state for consecutive simple opaque draws.
	bool simple_material_valid = false;
	MaterialState simple_material;
	bool initialized = false;
	void *xfb[2] = { nullptr, nullptr };
	void *gp_fifo = nullptr;
	int active_fb = 0;
	Color clear_color = Color(0.30f, 0.30f, 0.30f, 1.0f);
	Color ambient_color = Color(0.45f, 0.45f, 0.45f, 1.0f);
	TonemapState tonemap;
	SkyState sky_state;
	Vector3 camera_world_pos = Vector3(0, 0, 0);
	Basis camera_world_basis;
	float cam_near = 0.05f;
	float cam_far = 4000.0f;
	Vector<LightInfo> frame_lights;
	HashMap<uint64_t, TexEntry> texture_cache;
uint8_t active_light_mask = 0;
uint8_t active_spec_mask = 0;
float last_spec_shininess = -1.0f;
uint32_t frame_counter = 0;
bool frame_has_local_light = false;
enum { SHADOW_MAP_SIZE = 128 };
uint8_t *shadow_tex_buf = nullptr;
uint8_t *shadow_ramp_buf = nullptr;
uint8_t *normal_light_buf = nullptr;
bool shadow_active = false;
bool shadow_pass_open = false;
int shadow_caster_count = 0;
Transform3D shadow_light_view;
float shadow_half_extent = 16.0f;
float shadow_near = 1.0f;
float shadow_far = 65.0f;
#ifdef WII_ENABLED
struct SpecLightCache { bool valid = false; GXColor color = { 0, 0, 0, 255 }; guVector dir_v = { 0.f, 0.f, -1.f }; };
SpecLightCache spec_cache[4];
bool cached_fog_valid = false; u8 cached_fog_type = GX_FOG_NONE; float cached_fog_start = 0.f, cached_fog_end = 1.f; GXColor cached_fog_color = { 0, 0, 0, 0 };
GXRModeObj *rmode = nullptr;
Mtx44 projection_3d; Mtx44 projection_2d; Mtx view_matrix; Mtx view_rot_only;
GXTexObj shadow_tex_obj; GXTexObj shadow_ramp_obj; GXTexObj normal_light_obj;
#endif

	void _apply_quality_preset();
	void _setup_gx_vertex_formats();
	void _setup_gx_fog();
	void _bind_texture(uint64_t p_key, bool p_nearest = false);
	void _upload_gx_lights();
	void _upload_spec_shininess(float p_shininess);
	Color _apply_tonemap_srgb(const Color &p_linear_or_hdr) const;
	Color _adjust_color(const Color &p_srgb) const;
	void _submit_verts(const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat);
	Transform3D current_model_xform;
	int logical_2d_w = 0;
	int logical_2d_h = 0;

public:
	GXRendererWii() = default;
	~GXRendererWii();

	bool initialize(const Config &p_config);
	void shutdown();
	bool is_initialized() const { return initialized; }

	const Config &get_config() const { return config; }
	void set_quality_preset(QualityPreset p_preset);
	bool is_performance_preset() const { return config.preset == QUALITY_PERFORMANCE; }
	void set_widescreen(bool p_enabled);
	void set_2d_overscan_padding(int p_pad_x, int p_pad_y);
	Vector2i get_2d_overscan_padding() const;
	void set_vfilter_enabled(bool p_enabled);
	void set_dither_enabled(bool p_enabled);
	void set_clear_color(const Color &p_color);
	void set_ambient_color(const Color &p_color) { ambient_color = p_color; }
	void set_tonemap(const TonemapState &p_tm) { tonemap = p_tm;
#ifdef WII_ENABLED
		cached_fog_valid = false;
#endif
	}
	void set_sky(const SkyState &p_sky) { sky_state = p_sky; }
	void set_fog(bool p_enabled, float p_start, float p_end, const Color &p_color, bool p_exponential = false);
	void set_lights(const Vector<LightInfo> &p_lights) { frame_lights = p_lights; }
	const Vector<LightInfo> &get_lights() const { return frame_lights; }

	bool has_texture(uint64_t p_key) const { return texture_cache.has(p_key); }
	bool upload_texture(uint64_t p_key, const Ref<Image> &p_image);
	void clear_textures();
	size_t purge_textures_for_oom(size_t p_target_bytes);

	void begin_frame();
	void end_frame();

	void begin_shadow_pass(const Transform3D &p_camera_transform, const Vector3 &p_light_dir, float p_extent = 16.0f);
	void draw_shadow_caster_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices);
	void draw_shadow_caster_indexed_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const PackedInt32Array *p_indices);
	void draw_shadow_caster_indexed16_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const Vector<uint16_t> *p_idx16);
	void draw_gpu_shadow_caster_3d(const Transform3D &p_model_transform, const GpuMesh &p_gm);
	void end_shadow_pass();
	void clear_shadow_state() { shadow_active = false; }

	void begin_3d(const Transform3D &p_camera_transform, float p_fov_deg, float p_near, float p_far, bool p_ortho = false, float p_ortho_size = 10.0f, bool p_keep_width = false);
	void draw_skybox();
	void draw_mesh_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat);
	void draw_indexed_mesh_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const Vector<Vector3> &p_norm, const PackedVector2Array *p_uvs, const PackedInt32Array *p_indices, const MaterialState &p_mat);
	void draw_indexed_mesh_compact_3d(const Transform3D &p_model_transform, const Vector<Vector3> &p_pos, const Vector<int8_t> *p_norm_s8, const PackedVector2Array *p_uvs, const Vector<uint16_t> *p_idx16, const PackedInt32Array *p_idx32, const MaterialState &p_mat);
	void draw_gpu_mesh_3d(const Transform3D &p_model_transform, const GpuMesh &p_gm, const MaterialState &p_mat);
	void end_3d();

	void begin_2d();
	void set_2d_logical_size(int p_width, int p_height) { logical_2d_w = p_width; logical_2d_h = p_height; }
	void draw_rect_2d(const Rect2 &p_rect, const Color &p_color);
	void draw_rect_outline_2d(const Rect2 &p_rect, const Color &p_color, float p_width = 1.5f);
	void draw_rounded_rect_2d(const Rect2 &p_rect, const Color &p_color, float p_radius);
	void draw_rounded_rect_outline_2d(const Rect2 &p_rect, const Color &p_color, float p_width, float p_radius);
	void draw_triangles_2d(const Vector<Vector2> &p_points, const Color &p_color);
	void draw_textured_rect_2d(const Rect2 &p_rect, uint64_t p_tex_key, const Rect2 &p_uv_rect, const Color &p_modulate);
	void draw_textured_quad_2d(const Vector2 &p0, const Vector2 &p1, const Vector2 &p2, const Vector2 &p3, uint64_t p_tex_key, const Rect2 &p_uv_rect, const Color &p_modulate);
	void draw_quad_2d(const Rect2 &p_rect, const Rect2 &p_uv_rect, const Color &p_modulate);
	void draw_text_2d(const Vector2 &p_pos, const String &p_text, float p_scale, const Color &p_color);
	void end_2d();
};
