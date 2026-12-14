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

// Hardware GX renderer for Nintendo Wii supporting real 3D meshes, GX_TF_RGBA8
// hardware textures, up to 4 Directional/Omni/Spot lights, fog, and textured 2D.
class GXRendererWii {
public:
	enum QualityPreset {
		QUALITY_PERFORMANCE = 0, // 16-bit RGB565, 64px max textures, nearest filter
		QUALITY_BALANCED = 1,    // 16-bit RGB565 + dither, 128px max textures, bilinear filter
		QUALITY_RETRO = 2,       // 24-bit RGB8, 256px max textures, bilinear filter
	};

	enum LightType {
		LIGHT_DIRECTIONAL = 0,
		LIGHT_OMNI = 1,
		LIGHT_SPOT = 2,
	};

	struct LightInfo {
		LightType type = LIGHT_DIRECTIONAL;
		Vector3 position;
		Vector3 direction = Vector3(0, -1, 0);
		Color color = Color(1, 1, 1, 1);
		float energy = 1.0f;
		float range = 10.0f;
		float spot_angle_deg = 45.0f;
	};

	struct Config {
		int width = 640;
		int height = 480;
		bool widescreen_16_9 = true;
		bool progressive_480p = true;
		bool enable_3d = true;
		bool enable_2d = true;
		bool enable_fog = false;
		bool enable_dither = true;
		bool nearest_filtering = false;
		int max_texture_size = 128;
		float fog_start = 18.0f;
		float fog_end = 65.0f;
		Color fog_color = Color(0.55f, 0.62f, 0.72f, 1.0f);
		QualityPreset preset = QUALITY_BALANCED;
	};

	struct Vertex3D {
		Vector3 position;
		Vector3 normal;
		Vector2 uv;
		Color color;
	};

	struct MaterialState {
		uint64_t texture_key = 0;
		Color albedo = Color(1, 1, 1, 1);
		Color emission = Color(0, 0, 0, 0);
		float metallic = 0.0f;
		float roughness = 1.0f;
		bool unshaded = false;
		bool transparent = false;
		int cull_mode = 0; // 0=BACK, 1=FRONT, 2=NONE
	};

private:
	struct TexEntry {
		void *buffer = nullptr;
		int width = 0;
		int height = 0;
#ifdef WII_ENABLED
		GXTexObj tex_obj;
#endif
	};

	Config config;
	bool initialized = false;
	void *xfb[2] = { nullptr, nullptr };
	void *gp_fifo = nullptr;
	int active_fb = 0;
	Color clear_color = Color(0.18f, 0.20f, 0.24f, 1.0f);
	Color ambient_color = Color(0.43f, 0.43f, 0.43f, 1.0f);
	Vector3 camera_world_pos = Vector3(0, 0, 0);
	Vector<LightInfo> frame_lights;
	HashMap<uint64_t, TexEntry> texture_cache;
	uint8_t active_light_mask = 0;

#ifdef WII_ENABLED
	GXRModeObj *rmode = nullptr;
	Mtx44 projection_3d;
	Mtx44 projection_2d;
	Mtx view_matrix;
#endif

	void _apply_quality_preset();
	void _setup_gx_vertex_formats();
	void _setup_gx_fog();
	void _bind_texture(uint64_t p_key);
	void _upload_gx_lights();

public:
	GXRendererWii() = default;
	~GXRendererWii();

	bool initialize(const Config &p_config);
	void shutdown();
	bool is_initialized() const { return initialized; }

	const Config &get_config() const { return config; }
	void set_quality_preset(QualityPreset p_preset);
	void set_clear_color(const Color &p_color);
	void set_ambient_color(const Color &p_color) { ambient_color = p_color; }
	void set_fog(bool p_enabled, float p_start, float p_end, const Color &p_color);
	void set_lights(const Vector<LightInfo> &p_lights) { frame_lights = p_lights; }

	bool has_texture(uint64_t p_key) const { return texture_cache.has(p_key); }
	bool upload_texture(uint64_t p_key, const Ref<Image> &p_image);
	void clear_textures();

	void begin_frame();
	void end_frame();

	void begin_3d(const Transform3D &p_camera_transform, float p_fov_deg, float p_near, float p_far);
	void draw_mesh_3d(const Transform3D &p_model_transform, const Vector<Vertex3D> &p_vertices, const MaterialState &p_mat);
	void end_3d();

	void begin_2d();
	void draw_rect_2d(const Rect2 &p_rect, const Color &p_color);
	void draw_triangles_2d(const Vector<Vector2> &p_points, const Color &p_color);
	void draw_textured_rect_2d(const Rect2 &p_rect, uint64_t p_tex_key, const Rect2 &p_uv_rect, const Color &p_modulate);
	void draw_quad_2d(const Rect2 &p_rect, const Rect2 &p_uv_rect, const Color &p_modulate);
	void draw_text_2d(const Vector2 &p_pos, const String &p_text, float p_scale, const Color &p_color);
	void end_2d();
};
