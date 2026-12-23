/**************************************************************************/
/*  wii_effects.h                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#pragma once

#include "core/math/color.h"
#include "core/math/plane.h"
#include "core/math/rect2.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/templates/vector.h"

#ifdef WII_ENABLED
#include <gccore.h>
#endif

// Lightweight, zero-overhead visual effects & scene optimization helpers
// designed specifically for Nintendo Wii's fixed-function GX GPU and
// 729 MHz PowerPC CPU (88 MB total RAM).
class WiiEffects {
public:
	// -----------------------------------------------------------------------
	// 1. Fast Blob / Planar Projected Shadows
	// -----------------------------------------------------------------------
	struct BlobShadow {
		Vector3 position; // Ground contact point
		Vector3 normal = Vector3(0, 1, 0);
		float radius = 0.8f;
		float opacity = 0.45f;
		float height_fade = 0.0f; // 0 = full strength, >0 fades shadow as caster rises
		Color tint = Color(0.0f, 0.0f, 0.0f, 1.0f);
	};

	static void draw_blob_shadow(const BlobShadow &p_shadow);

	// -----------------------------------------------------------------------
	// 2. Zero-Allocation Batched Particle Pool (GX Quad Rendering)
	// -----------------------------------------------------------------------
	struct Particle {
		Vector3 pos;
		Vector3 vel;
		Color color_start = Color(1, 1, 1, 1);
		Color color_end = Color(1, 1, 1, 0);
		float size_start = 0.25f;
		float size_end = 0.05f;
		float age = 0.0f;
		float lifetime = 1.0f;
		bool alive = false;
	};

	class ParticlePool {
		Vector<Particle> pool;
		int max_particles = 0;
		int next_hint = 0;
		int active_count = 0;

	public:
		Vector3 gravity = Vector3(0, -9.8f, 0);
		float drag = 0.0f;
		bool additive = true;

		void init(int p_capacity = 256);
		void clear();
		bool emit(const Vector3 &p_pos, const Vector3 &p_vel, float p_lifetime,
				float p_size_start, float p_size_end,
				const Color &p_col_start, const Color &p_col_end);
		void update(float p_dt);
		void render_billboards(const Vector3 &p_cam_right, const Vector3 &p_cam_up) const;
		int get_active_count() const { return active_count; }
		int get_capacity() const { return max_particles; }
	};

	// -----------------------------------------------------------------------
	// 3. Fast 2D Additive Lighting Sprites
	// -----------------------------------------------------------------------
	struct Light2D {
		Vector2 position;
		float radius = 96.0f;
		float energy = 1.0f;
		Color color = Color(1.0f, 0.92f, 0.75f, 1.0f);
	};

	static void render_lights_2d(const Vector<Light2D> &p_lights, float p_screen_w = 640.0f, float p_screen_h = 480.0f);

	// -----------------------------------------------------------------------
	// 4. Lightweight 1-Pass Post-Processing Overlay (Glow / Vignette / Fade)
	// -----------------------------------------------------------------------
	struct PostProcessState {
		bool enabled = false;
		bool vignette_enabled = false;
		float vignette_strength = 0.35f;
		Color vignette_color = Color(0.0f, 0.0f, 0.0f, 1.0f);

		bool glow_enabled = false;
		float glow_intensity = 0.25f;
		Color glow_tint = Color(1.0f, 0.98f, 0.92f, 1.0f);

		bool fade_enabled = false;
		Color fade_color = Color(0.0f, 0.0f, 0.0f, 0.0f);
	};

	static void render_post_process_overlay(const PostProcessState &p_state, float p_screen_w = 640.0f, float p_screen_h = 480.0f);

	// -----------------------------------------------------------------------
	// 5. Frustum Culling & Distance LOD for Large Scenes
	// -----------------------------------------------------------------------
	struct Frustum {
		Plane planes[6]; // Left, Right, Bottom, Top, Near, Far
		bool valid = false;

		void set_from_planes(const Plane p_planes[6]);
		bool intersects_sphere(const Vector3 &p_center, float p_radius) const;
		bool intersects_aabb(const Vector3 &p_min, const Vector3 &p_max) const;
	};

	// Returns LOD level: 0 = full detail, 1 = medium, 2 = low, 3 = cull/impostor.
	static int select_lod(const Vector3 &p_cam_pos, const Vector3 &p_obj_pos,
			float p_lod1_dist = 20.0f, float p_lod2_dist = 45.0f, float p_cull_dist = 90.0f);
};
