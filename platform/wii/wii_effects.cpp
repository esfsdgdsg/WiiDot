/**************************************************************************/
/*  wii_effects.cpp                                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "wii_effects.h"

#include "core/math/math_funcs.h"

#include <cmath>

// ---------------------------------------------------------------------------
// 1. Blob / Planar Projected Shadows
// ---------------------------------------------------------------------------
void WiiEffects::draw_blob_shadow(const BlobShadow &p_shadow) {
#ifdef WII_ENABLED
	float alpha = p_shadow.opacity * CLAMP(1.0f - p_shadow.height_fade, 0.0f, 1.0f);
	if (alpha <= 0.005f || p_shadow.radius <= 0.001f) {
		return;
	}

	Vector3 n = p_shadow.normal.normalized();
	if (n.length_squared() < 0.01f) {
		n = Vector3(0, 1, 0);
	}
	Vector3 ref = (fabsf(n.y) < 0.9f) ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
	Vector3 tangent = n.cross(ref).normalized();
	Vector3 bitangent = n.cross(tangent).normalized();

	// Slight lift along normal to prevent z-fighting without extra depth bias.
	Vector3 center = p_shadow.position + n * 0.02f;

	u8 r = (u8)CLAMP(p_shadow.tint.r * 255.0f, 0.0f, 255.0f);
	u8 g = (u8)CLAMP(p_shadow.tint.g * 255.0f, 0.0f, 255.0f);
	u8 b = (u8)CLAMP(p_shadow.tint.b * 255.0f, 0.0f, 255.0f);
	u8 a_center = (u8)CLAMP(alpha * 255.0f, 0.0f, 255.0f);

	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetNumChans(1);
	GX_SetNumTexGens(0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

	static constexpr int kSegs = 12;
	GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, kSegs + 2);
	GX_Position3f32(center.x, center.y, center.z);
	GX_Color4u8(r, g, b, a_center);
	for (int i = 0; i <= kSegs; i++) {
		float ang = (float)i * ((float)Math::TAU / (float)kSegs);
		Vector3 p = center + (tangent * cosf(ang) + bitangent * sinf(ang)) * p_shadow.radius;
		GX_Position3f32(p.x, p.y, p.z);
		GX_Color4u8(r, g, b, 0);
	}
	GX_End();
#else
	(void)p_shadow;
#endif
}

// ---------------------------------------------------------------------------
// 2. Zero-Allocation Batched Particle Pool
// ---------------------------------------------------------------------------
void WiiEffects::ParticlePool::init(int p_capacity) {
	max_particles = (p_capacity > 0) ? p_capacity : 1;
	pool.resize(max_particles);
	clear();
}

void WiiEffects::ParticlePool::clear() {
	for (int i = 0; i < pool.size(); i++) {
		pool.write[i].alive = false;
	}
	next_hint = 0;
	active_count = 0;
}

bool WiiEffects::ParticlePool::emit(const Vector3 &p_pos, const Vector3 &p_vel, float p_lifetime,
		float p_size_start, float p_size_end,
		const Color &p_col_start, const Color &p_col_end) {
	if (max_particles <= 0 || p_lifetime <= 0.0f) {
		return false;
	}
	for (int i = 0; i < max_particles; i++) {
		int idx = (next_hint + i) % max_particles;
		Particle &pt = pool.write[idx];
		if (!pt.alive) {
			pt.pos = p_pos;
			pt.vel = p_vel;
			pt.lifetime = p_lifetime;
			pt.age = 0.0f;
			pt.size_start = p_size_start;
			pt.size_end = p_size_end;
			pt.color_start = p_col_start;
			pt.color_end = p_col_end;
			pt.alive = true;
			next_hint = (idx + 1) % max_particles;
			active_count++;
			return true;
		}
	}
	return false;
}

void WiiEffects::ParticlePool::update(float p_dt) {
	if (p_dt <= 0.0f) {
		return;
	}
	float damp = (drag > 0.0f) ? MAX(0.0f, 1.0f - drag * p_dt) : 1.0f;
	int alive_cnt = 0;
	for (int i = 0; i < max_particles; i++) {
		Particle &pt = pool.write[i];
		if (!pt.alive) {
			continue;
		}
		pt.age += p_dt;
		if (pt.age >= pt.lifetime) {
			pt.alive = false;
			continue;
		}
		pt.vel += gravity * p_dt;
		if (damp < 1.0f) {
			pt.vel *= damp;
		}
		pt.pos += pt.vel * p_dt;
		alive_cnt++;
	}
	active_count = alive_cnt;
}

void WiiEffects::ParticlePool::render_billboards(const Vector3 &p_cam_right, const Vector3 &p_cam_up) const {
#ifdef WII_ENABLED
	if (active_count <= 0) {
		return;
	}
	if (additive) {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
	} else {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
	}
	GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetNumChans(1);
	GX_SetNumTexGens(0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

	GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(active_count * 4));
	for (int i = 0; i < max_particles; i++) {
		const Particle &pt = pool[i];
		if (!pt.alive) {
			continue;
		}
		float t = CLAMP(pt.age / pt.lifetime, 0.0f, 1.0f);
		float half = 0.5f * Math::lerp(pt.size_start, pt.size_end, t);
		Color c = pt.color_start.lerp(pt.color_end, t);
		u8 r = (u8)CLAMP(c.r * 255.0f, 0.0f, 255.0f);
		u8 g = (u8)CLAMP(c.g * 255.0f, 0.0f, 255.0f);
		u8 b = (u8)CLAMP(c.b * 255.0f, 0.0f, 255.0f);
		u8 a = (u8)CLAMP(c.a * 255.0f, 0.0f, 255.0f);

		Vector3 rx = p_cam_right * half;
		Vector3 uy = p_cam_up * half;
		Vector3 p0 = pt.pos - rx - uy;
		Vector3 p1 = pt.pos + rx - uy;
		Vector3 p2 = pt.pos + rx + uy;
		Vector3 p3 = pt.pos - rx + uy;

		GX_Position3f32(p0.x, p0.y, p0.z); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p1.x, p1.y, p1.z); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p2.x, p2.y, p2.z); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p3.x, p3.y, p3.z); GX_Color4u8(r, g, b, a);
	}
	GX_End();
#else
	(void)p_cam_right;
	(void)p_cam_up;
#endif
}

// ---------------------------------------------------------------------------
// 3. Fast 2D Additive Lighting Sprites
// ---------------------------------------------------------------------------
void WiiEffects::render_lights_2d(const Vector<Light2D> &p_lights, float p_screen_w, float p_screen_h) {
#ifdef WII_ENABLED
	if (p_lights.is_empty()) {
		return;
	}
	Mtx44 ortho;
	guOrtho(ortho, 0.0f, p_screen_h, 0.0f, p_screen_w, 0.0f, 1.0f);
	GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);

	Mtx mv;
	guMtxIdentity(mv);
	GX_LoadPosMtxImm(mv, GX_PNMTX0);

	GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetNumChans(1);
	GX_SetNumTexGens(0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

	static constexpr int kSegs = 12;
	for (int i = 0; i < p_lights.size(); i++) {
		const Light2D &lt = p_lights[i];
		if (lt.radius <= 0.5f || lt.energy <= 0.005f) {
			continue;
		}
		u8 r = (u8)CLAMP(lt.color.r * 255.0f, 0.0f, 255.0f);
		u8 g = (u8)CLAMP(lt.color.g * 255.0f, 0.0f, 255.0f);
		u8 b = (u8)CLAMP(lt.color.b * 255.0f, 0.0f, 255.0f);
		u8 a = (u8)CLAMP(lt.energy * lt.color.a * 255.0f, 0.0f, 255.0f);

		GX_Begin(GX_TRIANGLEFAN, GX_VTXFMT0, kSegs + 2);
		GX_Position3f32(lt.position.x, lt.position.y, 0.0f);
		GX_Color4u8(r, g, b, a);
		for (int s = 0; s <= kSegs; s++) {
			float ang = (float)s * ((float)Math::TAU / (float)kSegs);
			GX_Position3f32(lt.position.x + cosf(ang) * lt.radius,
					lt.position.y + sinf(ang) * lt.radius, 0.0f);
			GX_Color4u8(r, g, b, 0);
		}
		GX_End();
	}
#else
	(void)p_lights;
	(void)p_screen_w;
	(void)p_screen_h;
#endif
}

// ---------------------------------------------------------------------------
// 4. Lightweight 1-Pass Post-Processing Overlay
// ---------------------------------------------------------------------------
void WiiEffects::render_post_process_overlay(const PostProcessState &p_state, float p_screen_w, float p_screen_h) {
#ifdef WII_ENABLED
	if (!p_state.enabled) {
		return;
	}
	Mtx44 ortho;
	guOrtho(ortho, 0.0f, p_screen_h, 0.0f, p_screen_w, 0.0f, 1.0f);
	GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);
	Mtx mv;
	guMtxIdentity(mv);
	GX_LoadPosMtxImm(mv, GX_PNMTX0);

	GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
	GX_SetCullMode(GX_CULL_NONE);
	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
	GX_SetNumChans(1);
	GX_SetNumTexGens(0);
	GX_SetNumTevStages(1);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

	// 1) Additive glow tint wash
	if (p_state.glow_enabled && p_state.glow_intensity > 0.005f) {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
		u8 r = (u8)CLAMP(p_state.glow_tint.r * 255.0f, 0.0f, 255.0f);
		u8 g = (u8)CLAMP(p_state.glow_tint.g * 255.0f, 0.0f, 255.0f);
		u8 b = (u8)CLAMP(p_state.glow_tint.b * 255.0f, 0.0f, 255.0f);
		u8 a = (u8)CLAMP(p_state.glow_intensity * 255.0f, 0.0f, 255.0f);
		GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
		GX_Position3f32(0, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(0, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_End();
	}

	// 2) Edge vignette (4 gradient strips)
	if (p_state.vignette_enabled && p_state.vignette_strength > 0.005f) {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
		u8 r = (u8)CLAMP(p_state.vignette_color.r * 255.0f, 0.0f, 255.0f);
		u8 g = (u8)CLAMP(p_state.vignette_color.g * 255.0f, 0.0f, 255.0f);
		u8 b = (u8)CLAMP(p_state.vignette_color.b * 255.0f, 0.0f, 255.0f);
		u8 a = (u8)CLAMP(p_state.vignette_strength * 255.0f, 0.0f, 255.0f);
		float bw = p_screen_w * 0.22f;
		float bh = p_screen_h * 0.22f;
		GX_Begin(GX_QUADS, GX_VTXFMT0, 16);
		// Top
		GX_Position3f32(0, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, bh, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(0, bh, 0); GX_Color4u8(r, g, b, 0);
		// Bottom
		GX_Position3f32(0, p_screen_h - bh, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(p_screen_w, p_screen_h - bh, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(p_screen_w, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(0, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		// Left
		GX_Position3f32(0, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(bw, 0, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(bw, p_screen_h, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(0, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		// Right
		GX_Position3f32(p_screen_w - bw, 0, 0); GX_Color4u8(r, g, b, 0);
		GX_Position3f32(p_screen_w, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w - bw, p_screen_h, 0); GX_Color4u8(r, g, b, 0);
		GX_End();
	}

	// 3) Fullscreen fade / color tint
	if (p_state.fade_enabled && p_state.fade_color.a > 0.005f) {
		GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
		u8 r = (u8)CLAMP(p_state.fade_color.r * 255.0f, 0.0f, 255.0f);
		u8 g = (u8)CLAMP(p_state.fade_color.g * 255.0f, 0.0f, 255.0f);
		u8 b = (u8)CLAMP(p_state.fade_color.b * 255.0f, 0.0f, 255.0f);
		u8 a = (u8)CLAMP(p_state.fade_color.a * 255.0f, 0.0f, 255.0f);
		GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
		GX_Position3f32(0, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, 0, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(p_screen_w, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_Position3f32(0, p_screen_h, 0); GX_Color4u8(r, g, b, a);
		GX_End();
	}
#else
	(void)p_state;
	(void)p_screen_w;
	(void)p_screen_h;
#endif
}

// ---------------------------------------------------------------------------
// 5. Frustum Culling & Distance LOD
// ---------------------------------------------------------------------------
void WiiEffects::Frustum::set_from_planes(const Plane p_planes[6]) {
	for (int i = 0; i < 6; i++) {
		planes[i] = p_planes[i];
	}
	valid = true;
}

bool WiiEffects::Frustum::intersects_sphere(const Vector3 &p_center, float p_radius) const {
	if (!valid) {
		return true;
	}
	for (int i = 0; i < 6; i++) {
		if (planes[i].distance_to(p_center) > p_radius) {
			return false;
		}
	}
	return true;
}

bool WiiEffects::Frustum::intersects_aabb(const Vector3 &p_min, const Vector3 &p_max) const {
	if (!valid) {
		return true;
	}
	for (int i = 0; i < 6; i++) {
		const Vector3 &n = planes[i].normal;
		Vector3 neg_vertex(
				(n.x >= 0.0f) ? p_min.x : p_max.x,
				(n.y >= 0.0f) ? p_min.y : p_max.y,
				(n.z >= 0.0f) ? p_min.z : p_max.z);
		if (planes[i].distance_to(neg_vertex) > 0.0f) {
			return false;
		}
	}
	return true;
}

int WiiEffects::select_lod(const Vector3 &p_cam_pos, const Vector3 &p_obj_pos,
		float p_lod1_dist, float p_lod2_dist, float p_cull_dist) {
	float d2 = p_cam_pos.distance_squared_to(p_obj_pos);
	if (d2 >= p_cull_dist * p_cull_dist) {
		return 3;
	}
	if (d2 >= p_lod2_dist * p_lod2_dist) {
		return 2;
	}
	if (d2 >= p_lod1_dist * p_lod1_dist) {
		return 1;
	}
	return 0;
}
