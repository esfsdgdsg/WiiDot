/**************************************************************************/
/*  display_server_wii.cpp                                                */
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

#include "display_server_wii.h"

#include "api/wii_mote_singleton.h"
#include "wii_shader_tev.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/math/geometry_2d.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/2d/animated_sprite_2d.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/2d/line_2d.h"
#include "core/templates/local_vector.h"
#include "scene/2d/polygon_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/cpu_particles_3d.h"
#include "scene/3d/label_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "modules/modules_enabled.gen.h"
#ifdef MODULE_CSG_ENABLED
#include "modules/csg/csg_shape.h"
#endif
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/nine_patch_rect.h"
#include "scene/gui/panel.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/slider.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/texture_button.h"
#include "scene/gui/texture_progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/sky_material.h"
#include "scene/resources/environment.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"

struct Label3DItem {
	Vector3 pos;
	String text;
	Color color;
	Ref<Font> font;
	int font_size = 16;
};
static Vector<Label3DItem> g_label3d_items;
#include "scene/resources/material.h"
#include "scene/resources/wii_material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/sky.h"
#include "scene/resources/style_box_flat.h"
#include "servers/rendering/dummy/rasterizer_dummy.h"
#include "servers/text/text_server.h"

static const char *g_embedded_cfg_ptr = nullptr;
static uint32_t g_embedded_cfg_len = 0;

void wii_set_embedded_cfg(const char *p_ptr, uint32_t p_len) {
	g_embedded_cfg_ptr = p_ptr;
	g_embedded_cfg_len = p_len;
}

namespace {

static HashMap<uint64_t, Vector<GXRendererWii::Vertex3D>> g_mesh_cache;

struct CachedIndexedMesh {
GXRendererWii::GpuMesh gpu;
bool has_gpu = false;
Vector<Vector3> pos;
Vector<int8_t> norm_s8;
PackedVector2Array uvs;
Vector<uint16_t> idx16;
PackedInt32Array indices;
uint32_t last_used = 0;
bool valid = false;
};
static HashMap<uint64_t, CachedIndexedMesh> g_indexed_mesh_cache;
struct CachedMM {
int instance_count = -1;
uint64_t mesh_id = 0;
bool use_colors = false;
uint32_t last_refresh = 0;
uint32_t last_used = 0;
AABB bounds;
float diag = 1.0f;
float max_dist_sq = 2500.0f;
Vector<Transform3D> xforms;
Vector<Color> colors;
};
static HashMap<uint64_t, CachedMM> g_mm_cache;
static uint32_t g_render_frame = 0;
static bool g_low_mem2 = false;
static size_t g_idx_gpu_bytes = 0;
static int64_t g_free2_bytes = 16 * 1024 * 1024;
static int g_bakes_this_frame = 0;
static int g_tex_uploads_this_frame = 0;
static uint64_t g_stream_usec_this_frame = 0;

static void _evict_idx_budget(size_t p_budget, uint32_t p_stale_age, uint32_t p_hard_min_age) {
int evicted = 0;
while (evicted < 8) {
uint32_t req_age = (g_idx_gpu_bytes > p_budget) ? p_hard_min_age : p_stale_age;
uint64_t best_key = 0;
uint32_t best_frame = 0xFFFFFFFFu;
bool found = false;
for (auto it = g_indexed_mesh_cache.begin(); it != g_indexed_mesh_cache.end(); ++it) {
if (it->value.last_used >= g_render_frame) continue;
if ((g_render_frame - it->value.last_used) < req_age) continue;
if (it->value.last_used < best_frame) { best_frame = it->value.last_used; best_key = it->key; found = true; }
}
if (!found) break;
if (CachedIndexedMesh *m = g_indexed_mesh_cache.getptr(best_key)) {
if (m->has_gpu) {
uint32_t fb = m->gpu.gpu_bytes;
GXRendererWii::defer_free_gpu_mesh(m->gpu);
m->has_gpu = false;
g_idx_gpu_bytes = (g_idx_gpu_bytes > fb) ? (g_idx_gpu_bytes - fb) : 0;
}
}
g_indexed_mesh_cache.erase(best_key);
evicted++;
}
}

static const CachedIndexedMesh *_get_indexed_surface(const Ref<Mesh> &p_mesh, int p_surface) {
uint64_t cache_key = ((uint64_t)p_mesh->get_instance_id() << 8) | (uint64_t)(p_surface & 0xFF);
if (CachedIndexedMesh *ex = g_indexed_mesh_cache.getptr(cache_key)) {
ex->last_used = g_render_frame;
return ex->valid ? ex : nullptr;
}
// cap bakes per frame
if (g_render_frame > 30u && g_bakes_this_frame >= 2 && g_stream_usec_this_frame >= 2200u) {
return nullptr;
}
if (g_idx_gpu_bytes >= 7168u * 1024u) {
_evict_idx_budget(6656u * 1024u, 300u, 30u);
}
// Re-check live free RAM only when estimate is low so deferred frees never falsely hide geometry.
if (g_free2_bytes < 2304 * 1024) {
#ifdef WII_ENABLED
if (WiiMote *wm_m = WiiMote::get_singleton()) {
g_free2_bytes = wm_m->get_free_mem2_bytes();
g_low_mem2 = (g_free2_bytes < 8 * 1024 * 1024);
}
#endif
if (g_free2_bytes < 2048 * 1024) {
return nullptr;
}
}
uint64_t t0 = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
Array arrays = p_mesh->surface_get_arrays(p_surface);
if (arrays.size() <= Mesh::ARRAY_VERTEX) return nullptr;
PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
int vc = verts.size();
if (vc <= 0) return nullptr;

PackedVector3Array nrms; const PackedVector3Array *nrm_p = nullptr;
if (arrays.size() > Mesh::ARRAY_NORMAL) { nrms = arrays[Mesh::ARRAY_NORMAL]; if (nrms.size() == vc) nrm_p = &nrms; }
PackedVector2Array uvs; const PackedVector2Array *uv_p = nullptr;
if (arrays.size() > Mesh::ARRAY_TEX_UV) { uvs = arrays[Mesh::ARRAY_TEX_UV]; if (uvs.size() >= vc) uv_p = &uvs; }
PackedInt32Array ia; const PackedInt32Array *ia_p = nullptr;
if (arrays.size() > Mesh::ARRAY_INDEX) { ia = arrays[Mesh::ARRAY_INDEX]; if (!ia.is_empty()) ia_p = &ia; }

GXRendererWii::GpuMesh tmp_gpu;
bool built = GXRendererWii::build_gpu_mesh(tmp_gpu, verts, nrm_p, uv_p, ia_p);
if (OS::get_singleton()) g_stream_usec_this_frame += (OS::get_singleton()->get_ticks_usec() - t0);
if (!built && g_free2_bytes < 2048 * 1024) {
return nullptr;
}

CachedIndexedMesh &entry = g_indexed_mesh_cache[cache_key];
entry.last_used = g_render_frame;
g_bakes_this_frame++;
if (built) {
entry.gpu = tmp_gpu;
entry.has_gpu = true;
entry.valid = true;
g_idx_gpu_bytes += (size_t)tmp_gpu.gpu_bytes;
} else {
entry.pos = verts;
if (nrm_p) {
entry.norm_s8.resize(vc * 3); int8_t *nd = entry.norm_s8.ptrw(); const Vector3 *ns = nrms.ptr();
for (int vi = 0; vi < vc; vi++) { nd[vi*3]=(int8_t)CLAMP((int)(ns[vi].x*64.f),-127,127); nd[vi*3+1]=(int8_t)CLAMP((int)(ns[vi].y*64.f),-127,127); nd[vi*3+2]=(int8_t)CLAMP((int)(ns[vi].z*64.f),-127,127); }
}
if (uv_p) entry.uvs = uvs;
if (ia_p) {
if (vc <= 65535) {
int ic = ia.size(); entry.idx16.resize(ic); uint16_t *id = entry.idx16.ptrw(); const int32_t *is = ia.ptr();
for (int ii = 0; ii < ic; ii++) id[ii] = ((unsigned)is[ii] < (unsigned)vc) ? (uint16_t)is[ii] : 0;
} else entry.indices = ia;
}
entry.valid = true;
}
return &entry;
}
struct CachedSkinSurface {
	PackedVector3Array verts;
	PackedVector3Array norms;
	PackedVector2Array uvs;
	PackedInt32Array indices;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	int infl = 4;
	bool valid = false;
};
static HashMap<uint64_t, CachedSkinSurface> g_skin_cache;
static HashMap<uint64_t, Vector<int>> g_skin_bone_map;
struct CachedCSGMesh {
	Transform3D local_xf;
	Ref<Mesh> mesh;
};
static HashMap<uint64_t, CachedCSGMesh> g_csg_cache;

static const CachedSkinSurface *_get_skin_surface(const Ref<Mesh> &p_mesh, int p_surface) {
	uint64_t cache_key = ((uint64_t)p_mesh->get_instance_id() << 8) | (uint64_t)(p_surface & 0xFF);
	if (g_skin_cache.has(cache_key)) {
		const CachedSkinSurface &c = g_skin_cache[cache_key];
		return c.valid ? &c : nullptr;
	}
	CachedSkinSurface surf;
	Array arrays = p_mesh->surface_get_arrays(p_surface);
	if (arrays.size() > Mesh::ARRAY_WEIGHTS &&
		arrays[Mesh::ARRAY_VERTEX].get_type() != Variant::NIL &&
		arrays[Mesh::ARRAY_BONES].get_type() != Variant::NIL &&
		arrays[Mesh::ARRAY_WEIGHTS].get_type() != Variant::NIL) {
		surf.verts = arrays[Mesh::ARRAY_VERTEX];
		if (!surf.verts.is_empty()) {
			if (arrays.size() > Mesh::ARRAY_NORMAL && arrays[Mesh::ARRAY_NORMAL].get_type() != Variant::NIL) {
				surf.norms = arrays[Mesh::ARRAY_NORMAL];
			}
			if (arrays.size() > Mesh::ARRAY_TEX_UV && arrays[Mesh::ARRAY_TEX_UV].get_type() != Variant::NIL) {
				surf.uvs = arrays[Mesh::ARRAY_TEX_UV];
			}
			if (arrays.size() > Mesh::ARRAY_INDEX && arrays[Mesh::ARRAY_INDEX].get_type() != Variant::NIL) {
				surf.indices = arrays[Mesh::ARRAY_INDEX];
			}
			surf.bones = arrays[Mesh::ARRAY_BONES];
			surf.weights = arrays[Mesh::ARRAY_WEIGHTS];
			// PC-exported .res/.pck meshes store uint16 bone indices in little-endian, so on big-endian Wii
			// bone 1..66 reads as 256..16896 while bone 0 (Hips) reads as 0. Detect and byte-swap.
			{
				int bsz = surf.bones.size();
				const int32_t *br = surf.bones.ptr();
				bool needs_swap = false;
				for (int bi = 0; bi < bsz; bi++) {
					if (br[bi] >= 256) {
						needs_swap = true;
						break;
					}
				}
				if (needs_swap) {
					int32_t *bw = surf.bones.ptrw();
					for (int bi = 0; bi < bsz; bi++) {
						uint16_t v = (uint16_t)bw[bi];
						bw[bi] = (int32_t)(((v & 0x00FFu) << 8) | ((v & 0xFF00u) >> 8));
					}
					int wsz = surf.weights.size();
					float *ww = surf.weights.ptrw();
					for (int wi = 0; wi < wsz; wi++) {
						uint16_t raw = (uint16_t)(CLAMP(ww[wi], 0.0f, 1.0f) * 65535.0f + 0.5f);
						uint16_t sw = (uint16_t)(((raw & 0x00FFu) << 8) | ((raw & 0xFF00u) >> 8));
						ww[wi] = (float)sw / 65535.0f;
					}
				}
			}
			surf.infl = (surf.bones.size() == surf.verts.size() * 8) ? 8 : 4;
			surf.valid = true;
		}
	}
	g_skin_cache[cache_key] = surf;
	return g_skin_cache[cache_key].valid ? &g_skin_cache[cache_key] : nullptr;
}
static HashSet<uint64_t> g_failed_textures;
static HashMap<uint64_t, float> g_roughness_cache;
static HashMap<uint64_t, float> g_particle_start_time;

#ifdef WII_ENABLED
extern "C" {
typedef bool (*WiiOomPurgeFn)(size_t p_needed_bytes);
void godot_wii_set_oom_purge_callback(WiiOomPurgeFn p_fn);
}
static GXRendererWii *g_oom_gx_renderer = nullptr;

static bool _wii_emergency_oom_purge(size_t p_needed_bytes) {
	static bool s_in_purge = false;
	if (s_in_purge) {
		return false;
	}
	s_in_purge = true;

	bool flush_all = (p_needed_bytes == (size_t)-1);
	size_t target = flush_all ? (size_t)-1 : MAX(p_needed_bytes * 2u, (size_t)(1536u * 1024u));
	size_t freed = 0;

	if (!g_mesh_cache.is_empty()) { g_mesh_cache.clear(); freed += 64u * 1024u; }
	if (!g_skin_cache.is_empty()) { g_skin_cache.clear(); g_skin_bone_map.clear(); freed += 64u * 1024u; }
	if (!g_csg_cache.is_empty()) { g_csg_cache.clear(); freed += 64u * 1024u; }
	if (!g_mm_cache.is_empty()) { g_mm_cache.clear(); freed += 32u * 1024u; }
	if (!g_roughness_cache.is_empty()) { g_roughness_cache.clear(); }
	if (!g_failed_textures.is_empty()) { g_failed_textures.clear(); }

	// Sync GPU and immediately drain deferred-free trash buffers.
	GXRendererWii::sync_gpu();

	// Only evict GPU meshes/textures on pass 2 (flush_all), since they live in dedicated GPU pools.
	if (flush_all) {
		while (!g_indexed_mesh_cache.is_empty()) {
			uint64_t best_key = 0;
			uint32_t best_frame = 0xFFFFFFFFu;
			bool found = false;
			for (auto it = g_indexed_mesh_cache.begin(); it != g_indexed_mesh_cache.end(); ++it) {
				if (!found || it->value.last_used < best_frame) {
					best_frame = it->value.last_used;
					best_key = it->key;
					found = true;
				}
			}
			if (!found) {
				break;
			}
			if (CachedIndexedMesh *m = g_indexed_mesh_cache.getptr(best_key)) {
				if (m->has_gpu) {
					uint32_t fb = m->gpu.gpu_bytes;
					GXRendererWii::free_gpu_mesh(m->gpu);
					m->has_gpu = false;
					g_idx_gpu_bytes = (g_idx_gpu_bytes > fb) ? (g_idx_gpu_bytes - fb) : 0;
					freed += fb;
				}
			}
			g_indexed_mesh_cache.erase(best_key);
		}
		if (g_oom_gx_renderer) {
			freed += g_oom_gx_renderer->purge_textures_for_oom(0);
		}
	}

	if (WiiMote *wm_m = WiiMote::get_singleton()) {
		g_free2_bytes = wm_m->get_free_mem2_bytes();
		g_low_mem2 = (g_free2_bytes < 8 * 1024 * 1024);
	}
	SYS_Report("[WII-OOM-PURGE] all=%d need=%u freed=%.2fMB free2=%.2fMB idx=%u\n",
			flush_all ? 1 : 0, flush_all ? 0u : (unsigned)p_needed_bytes,
			(double)freed / 1048576.0, (double)g_free2_bytes / 1048576.0,
			(unsigned)g_indexed_mesh_cache.size());

	s_in_purge = false;
	return freed > 0;
}
#endif

// Wii On-Screen Keyboard state for interactive LineEdit / TextEdit
static ObjectID g_osk_target_id;
static bool g_osk_is_multiline = false;
static bool g_osk_shift = false;

static uint64_t _ensure_gx_texture(const Ref<Texture2D> &p_tex, GXRendererWii &r_gx) {
	if (p_tex.is_null()) {
		return 0;
	}
	uint64_t key = (uint64_t)p_tex->get_instance_id();
	if (g_failed_textures.has(key)) {
		return 0;
	}
	if (!r_gx.has_texture(key)) {
		if (g_render_frame > 30u && g_tex_uploads_this_frame >= 2 && g_stream_usec_this_frame >= 3500u) {
			return 0;
		}
		uint64_t t0 = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
		Ref<Image> img = p_tex->get_image();
		if (img.is_valid() && !img->is_empty()) {
			if (!r_gx.upload_texture(key, img)) {
				g_failed_textures.insert(key);
			}
		} else {
			g_failed_textures.insert(key);
		}
		g_tex_uploads_this_frame++;
		if (OS::get_singleton()) {
			g_stream_usec_this_frame += (OS::get_singleton()->get_ticks_usec() - t0);
		}
	}
	return r_gx.has_texture(key) ? key : 0;
}

static const Vector<GXRendererWii::Vertex3D> *_get_surface_tris(const Ref<Mesh> &p_mesh, int p_surface) {
	uint64_t cache_key = ((uint64_t)p_mesh->get_instance_id() << 8) | (uint64_t)(p_surface & 0xFF);
	if (g_mesh_cache.has(cache_key)) {
		return g_mesh_cache[cache_key].is_empty() ? nullptr : &g_mesh_cache[cache_key];
	}

	Array arrays = p_mesh->surface_get_arrays(p_surface);
	if (arrays.size() <= Mesh::ARRAY_VERTEX) {
		g_mesh_cache[cache_key] = Vector<GXRendererWii::Vertex3D>();
		return nullptr;
	}
	PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
	if (verts.is_empty()) {
		g_mesh_cache[cache_key] = Vector<GXRendererWii::Vertex3D>();
		return nullptr;
	}

	PackedVector3Array norms = arrays.size() > Mesh::ARRAY_NORMAL ? PackedVector3Array(arrays[Mesh::ARRAY_NORMAL]) : PackedVector3Array();
	PackedVector2Array uvs = arrays.size() > Mesh::ARRAY_TEX_UV ? PackedVector2Array(arrays[Mesh::ARRAY_TEX_UV]) : PackedVector2Array();
	PackedColorArray cols = arrays.size() > Mesh::ARRAY_COLOR ? PackedColorArray(arrays[Mesh::ARRAY_COLOR]) : PackedColorArray();
	PackedInt32Array indices = arrays.size() > Mesh::ARRAY_INDEX ? PackedInt32Array(arrays[Mesh::ARRAY_INDEX]) : PackedInt32Array();

	Vector<GXRendererWii::Vertex3D> out;
	auto push_vert = [&](int idx) {
		GXRendererWii::Vertex3D v;
		v.position = verts[idx];
		v.normal = idx < norms.size() ? norms[idx] : Vector3(0, 1, 0);
		v.uv = idx < uvs.size() ? uvs[idx] : Vector2(0, 0);
		Color vc = idx < cols.size() ? cols[idx] : Color(1, 1, 1, 1);
		v.r = (uint8_t)(CLAMP(vc.r, 0.0f, 1.0f) * 255.0f);
		v.g = (uint8_t)(CLAMP(vc.g, 0.0f, 1.0f) * 255.0f);
		v.b = (uint8_t)(CLAMP(vc.b, 0.0f, 1.0f) * 255.0f);
		v.a = (uint8_t)(CLAMP(vc.a, 0.0f, 1.0f) * 255.0f);
		out.push_back(v);
	};

	if (!indices.is_empty()) {
		int max_idx = MIN((int)indices.size(), 120000);
		out.reserve(max_idx);
		for (int i = 0; i + 2 < max_idx; i += 3) {
			int i0 = indices[i], i1 = indices[i + 1], i2 = indices[i + 2];
			if (i0 >= 0 && i0 < verts.size() && i1 >= 0 && i1 < verts.size() && i2 >= 0 && i2 < verts.size()) {
				push_vert(i0);
				push_vert(i1);
				push_vert(i2);
			}
		}
	} else {
		int max_v = MIN((int)verts.size(), 120000);
		out.reserve(max_v);
		for (int i = 0; i + 2 < max_v; i += 3) {
			push_vert(i);
			push_vert(i + 1);
			push_vert(i + 2);
		}
	}

	g_mesh_cache[cache_key] = out;
	return &g_mesh_cache[cache_key];
}

struct DrawItem3D {
	Transform3D xform;
	const Vector<GXRendererWii::Vertex3D> *verts_ptr = nullptr;
	Vector<GXRendererWii::Vertex3D> owned_verts;
	Vector<Vector3> skinned_pos;
	Vector<Vector3> skinned_norm;
	const PackedVector2Array *skinned_uvs = nullptr;
	const PackedInt32Array *skinned_indices = nullptr;
	const Vector<int8_t> *compact_norm = nullptr;
	const Vector<uint16_t> *compact_idx16 = nullptr;
	const GXRendererWii::GpuMesh *gpu_mesh = nullptr;
	bool is_compact = false;
	GXRendererWii::MaterialState mat;
	float cam_dist_sq = 0.0f;
	bool cast_shadow = true;
};

static void _collect_lights_and_env(Node *p_node, Vector<GXRendererWii::LightInfo> &r_lights, GXRendererWii &r_gx, bool &r_found_env) {
	if (!p_node) return;

	if (!r_found_env) {
		if (WorldEnvironment *we = Object::cast_to<WorldEnvironment>(p_node)) {
			Ref<Environment> env = we->get_environment();
			if (env.is_valid()) {
				r_found_env = true;

				// Tonemapping + Adjustments
				GXRendererWii::TonemapState tm;
				tm.mode = (int)env->get_tonemapper();
				tm.exposure = env->get_tonemap_exposure();
				tm.white = env->get_tonemap_white();
				tm.adj_enabled = env->is_adjustment_enabled();
				tm.brightness = env->get_adjustment_brightness();
				tm.contrast = env->get_adjustment_contrast();
				tm.saturation = env->get_adjustment_saturation();
				r_gx.set_tonemap(tm);

				// Background & Skybox
				GXRendererWii::SkyState sky;
				Color sky_avg(0.45f, 0.45f, 0.45f, 1.0f);
				float bg_e = env->get_bg_energy_multiplier();
				Environment::BGMode bgm = env->get_background();
				if (bgm == Environment::BG_COLOR) {
					Color bgc = env->get_bg_color() * bg_e;
					r_gx.set_clear_color(bgc);
					sky_avg = bgc;
				} else if (bgm == Environment::BG_SKY && env->get_sky().is_valid()) {
					sky.rotation = Basis::from_euler(env->get_sky_rotation());
					Ref<Material> sm = env->get_sky()->get_material();
					if (ProceduralSkyMaterial *psm = Object::cast_to<ProceduralSkyMaterial>(sm.ptr())) {
						sky.mode = GXRendererWii::SKY_PROCEDURAL;
						sky.sky_top_color = psm->get_sky_top_color();
						sky.sky_horizon_color = psm->get_sky_horizon_color();
						sky.sky_curve = psm->get_sky_curve();
						sky.sky_energy = psm->get_sky_energy_multiplier();
						sky.ground_bottom_color = psm->get_ground_bottom_color();
						sky.ground_horizon_color = psm->get_ground_horizon_color();
						sky.ground_curve = psm->get_ground_curve();
						sky.ground_energy = psm->get_ground_energy_multiplier();
						sky.sun_angle_max_deg = MIN(psm->get_sun_angle_max(), 35.0f);
						sky.sun_curve = psm->get_sun_curve();
						sky.energy_multiplier = psm->get_energy_multiplier() * bg_e;
						sky.texture_key = _ensure_gx_texture(psm->get_sky_cover(), r_gx);
						sky.cover_modulate = psm->get_sky_cover_modulate();
						Color avg_top = sky.sky_top_color.lerp(sky.sky_horizon_color, 0.5f) * sky.sky_energy;
						Color avg_bot = sky.ground_bottom_color.lerp(sky.ground_horizon_color, 0.5f) * sky.ground_energy;
						sky_avg = avg_top.lerp(avg_bot, 0.35f) * sky.energy_multiplier;
						r_gx.set_clear_color(sky.sky_horizon_color * sky.sky_energy * sky.energy_multiplier);
					} else if (PanoramaSkyMaterial *pan = Object::cast_to<PanoramaSkyMaterial>(sm.ptr())) {
						sky.mode = GXRendererWii::SKY_PANORAMA;
						sky.texture_key = _ensure_gx_texture(pan->get_panorama(), r_gx);
						sky.energy_multiplier = pan->get_energy_multiplier() * bg_e;
						sky_avg = Color(0.50f, 0.52f, 0.56f, 1.0f) * sky.energy_multiplier;
					} else if (PhysicalSkyMaterial *phy = Object::cast_to<PhysicalSkyMaterial>(sm.ptr())) {
						sky.mode = GXRendererWii::SKY_PHYSICAL;
						sky.sky_top_color = phy->get_rayleigh_color();
						sky.sky_horizon_color = phy->get_mie_color().lerp(Color(0.85f, 0.88f, 0.92f, 1.0f), 0.4f);
						sky.sky_curve = 0.25f;
						sky.ground_bottom_color = phy->get_ground_color();
						sky.ground_horizon_color = sky.sky_horizon_color;
						sky.ground_curve = 0.08f;
						sky.energy_multiplier = phy->get_energy_multiplier() * bg_e;
						sky_avg = sky.sky_top_color.lerp(sky.sky_horizon_color, 0.5f) * sky.energy_multiplier;
						r_gx.set_clear_color(sky.sky_horizon_color * sky.energy_multiplier);
					}
				} else if (ProjectSettings::get_singleton()) {
					Color clear = ProjectSettings::get_singleton()->get_setting("rendering/environment/defaults/default_clear_color", Color(0.3f, 0.3f, 0.3f, 1.0f));
					r_gx.set_clear_color(clear);
					sky_avg = clear;
				}
				r_gx.set_sky(sky);

				// Ambient Light (honors AMBIENT_SOURCE_COLOR, SKY, BG, DISABLED + sky_contribution)
				Color amb;
				Environment::AmbientSource asrc = env->get_ambient_source();
				float a_energy = env->get_ambient_light_energy();
				if (asrc == Environment::AMBIENT_SOURCE_COLOR) {
					amb = env->get_ambient_light_color() * a_energy;
				} else if (asrc == Environment::AMBIENT_SOURCE_DISABLED) {
					amb = Color(0.04f, 0.04f, 0.04f, 1.0f);
				} else {
					float sky_c = CLAMP(env->get_ambient_light_sky_contribution(), 0.0f, 1.0f);
					Color base_amb = env->get_ambient_light_color().lerp(sky_avg, sky_c);
					amb = base_amb * MAX(0.35f, a_energy) * 0.85f;
				}
				r_gx.set_ambient_color(Color(CLAMP(amb.r, 0.04f, 1.0f), CLAMP(amb.g, 0.04f, 1.0f), CLAMP(amb.b, 0.04f, 1.0f), 1.0f));

				// Fog (Exponential, Volumetric, or Depth mode) + sky fog tinting (matches Godot 4 fog_sky_affect)
				bool has_fog = env->is_fog_enabled() || env->is_volumetric_fog_enabled();
				if (has_fog) {
					Color fcol = env->is_fog_enabled()
							? (env->get_fog_light_color() * env->get_fog_light_energy())
							: env->get_volumetric_fog_albedo();
					if (env->is_fog_enabled() && env->get_fog_mode() == Environment::FOG_MODE_DEPTH) {
						r_gx.set_fog(true, env->get_fog_depth_begin(), env->get_fog_depth_end(), fcol, false);
					} else {
						float dens = env->is_fog_enabled() ? env->get_fog_density() : 0.0f;
						if (env->is_volumetric_fog_enabled()) {
							dens += env->get_volumetric_fog_density() * 2.5f;
						}
						dens = MAX(0.0005f, dens);
						float fend = CLAMP(6.0f / dens, 28.0f, 350.0f);
						r_gx.set_fog(true, 4.5f, fend, fcol, true);

						// Blend sky and ambient toward fog color according to fog_sky_affect (Godot 4 parity)
						float sky_aff = CLAMP(env->get_fog_sky_affect() * CLAMP(dens * 45.0f, 0.0f, 0.85f), 0.0f, 0.85f);
						if (sky_aff > 0.01f) {
							if (bgm == Environment::BG_SKY) {
								sky.sky_top_color = sky.sky_top_color.lerp(fcol, sky_aff);
								sky.sky_horizon_color = sky.sky_horizon_color.lerp(fcol, sky_aff);
								sky.ground_horizon_color = sky.ground_horizon_color.lerp(fcol, sky_aff);
								sky.ground_bottom_color = sky.ground_bottom_color.lerp(fcol, sky_aff * 0.7f);
								r_gx.set_sky(sky);
								r_gx.set_clear_color(sky.sky_horizon_color * sky.sky_energy * sky.energy_multiplier);
							}
							amb = amb.lerp(fcol, sky_aff * 0.55f);
							r_gx.set_ambient_color(Color(CLAMP(amb.r, 0.04f, 1.0f), CLAMP(amb.g, 0.04f, 1.0f), CLAMP(amb.b, 0.04f, 1.0f), 1.0f));
						}
					}
				} else {
					r_gx.set_fog(false, 12.0f, 65.0f, Color(0.5f, 0.5f, 0.5f, 1.0f), false);
				}
			}
		}
	}

	if (r_lights.size() < 4) {
		if (DirectionalLight3D *dl = Object::cast_to<DirectionalLight3D>(p_node)) {
			if (dl->is_visible_in_tree() && dl->get_layer_mask() != 0) {
				GXRendererWii::LightInfo li;
				li.type = GXRendererWii::LIGHT_DIRECTIONAL;
				li.direction = -dl->get_global_transform().basis.get_column(2).normalized();
				li.color = dl->get_color();
				li.energy = dl->get_param(Light3D::PARAM_ENERGY);
				li.specular = dl->get_param(Light3D::PARAM_SPECULAR);
				li.shadow_enabled = dl->has_shadow();
				r_lights.push_back(li);
			}
		} else if (SpotLight3D *sl = Object::cast_to<SpotLight3D>(p_node)) {
			if (sl->is_visible_in_tree() && sl->get_layer_mask() != 0) {
				GXRendererWii::LightInfo li;
				li.type = GXRendererWii::LIGHT_SPOT;
				li.position = sl->get_global_transform().origin;
				li.direction = -sl->get_global_transform().basis.get_column(2).normalized();
				li.color = sl->get_color();
				li.energy = sl->get_param(Light3D::PARAM_ENERGY);
				li.specular = sl->get_param(Light3D::PARAM_SPECULAR);
				li.range = sl->get_param(Light3D::PARAM_RANGE);
				li.spot_angle_deg = sl->get_param(Light3D::PARAM_SPOT_ANGLE);
				r_lights.push_back(li);
			}
		} else if (OmniLight3D *ol = Object::cast_to<OmniLight3D>(p_node)) {
			if (ol->is_visible_in_tree()) {
				GXRendererWii::LightInfo li;
				li.type = GXRendererWii::LIGHT_OMNI;
				li.position = ol->get_global_transform().origin;
				li.color = ol->get_color();
				li.energy = ol->get_param(Light3D::PARAM_ENERGY);
				li.specular = ol->get_param(Light3D::PARAM_SPECULAR);
				li.range = ol->get_param(Light3D::PARAM_RANGE);
				r_lights.push_back(li);
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_lights_and_env(p_node->get_child(i), r_lights, r_gx, r_found_env);
	}
}

static void _extract_material(const Ref<Material> &p_mat, GXRendererWii::MaterialState &r_ms, GXRendererWii &r_gx, Transform3D &r_xform, const Transform3D &p_cam_xform) {
	r_ms.albedo = Color(1, 1, 1, 1);
	if (BaseMaterial3D *bm = Object::cast_to<BaseMaterial3D>(p_mat.ptr())) {
		r_ms.albedo = bm->get_albedo();
		if (bm->get_feature(BaseMaterial3D::FEATURE_EMISSION)) {
			r_ms.emission = bm->get_emission() * bm->get_emission_energy_multiplier();
		}
		r_ms.metallic = bm->get_metallic();
		r_ms.roughness = bm->get_roughness();
		// Sample average roughness from roughness_texture (glTF sets scalar roughness=1.0 when a map is bound)
		Ref<Texture2D> rtex = bm->get_texture(BaseMaterial3D::TEXTURE_ROUGHNESS);
		if (!r_gx.is_performance_preset() && rtex.is_valid()) {
			uint64_t rkey = (uint64_t)rtex->get_instance_id();
			if (!g_roughness_cache.has(rkey)) {
				float avg_r = 0.25f;
				Ref<Image> rimg = rtex->get_image();
				if (rimg.is_valid() && !rimg->is_empty()) {
					if (rimg->is_compressed()) {
						// Use smallest mip or default glossy value if too large or MEM2 is tight
						bool mem_ok = true;
#ifdef WII_ENABLED
						if (g_low_mem2) {
							mem_ok = false;
						}
#endif
						if (mem_ok && rimg->get_width() <= 256 && rimg->get_height() <= 256) {
							rimg = rimg->duplicate();
							if (rimg.is_valid()) {
								rimg->decompress();
							}
						}
					}
					if (rimg.is_valid() && !rimg->is_compressed()) {
						int rw = rimg->get_width(), rh = rimg->get_height();
						int step_x = MAX(1, rw / 8), step_y = MAX(1, rh / 8);
						float sum = 0.0f;
						int cnt = 0;
						for (int y = 0; y < rh; y += step_y) {
							for (int x = 0; x < rw; x += step_x) {
								sum += rimg->get_pixel(x, y).g;
								cnt++;
							}
						}
						if (cnt > 0) avg_r = sum / (float)cnt;
					}
				}
				g_roughness_cache[rkey] = CLAMP(avg_r, 0.04f, 1.0f);
			}
			r_ms.roughness *= g_roughness_cache[rkey];
		}
		if (bm->get_feature(BaseMaterial3D::FEATURE_CLEARCOAT)) {
			r_ms.roughness = MIN(r_ms.roughness, 0.15f);
		}
		r_ms.specular = bm->get_specular();
		r_ms.unshaded = (bm->get_shading_mode() == BaseMaterial3D::SHADING_MODE_UNSHADED);
		BaseMaterial3D::Transparency tr = bm->get_transparency();
		if (tr == BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR || tr == BaseMaterial3D::TRANSPARENCY_ALPHA_HASH) {
			r_ms.alpha_scissor = true;
			r_ms.alpha_scissor_threshold = bm->get_alpha_scissor_threshold();
			r_ms.transparent = false;
		} else if (tr == BaseMaterial3D::TRANSPARENCY_ALPHA_DEPTH_PRE_PASS) {
			r_ms.transparent = true;
			r_ms.depth_prepass = true;
		} else if (tr == BaseMaterial3D::TRANSPARENCY_ALPHA || r_ms.albedo.a < 0.99f) {
			r_ms.transparent = true;
		}
		r_ms.depth_draw_mode = (int)bm->get_depth_draw_mode();
		r_ms.no_depth_test = bm->get_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST);
		r_ms.disable_fog = bm->get_flag(BaseMaterial3D::FLAG_DISABLE_FOG);
		r_ms.use_vertex_color = bm->get_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR);
		r_ms.cull_mode = (int)bm->get_cull_mode();
		Vector3 uvs = bm->get_uv1_scale();
		Vector3 uvo = bm->get_uv1_offset();
		r_ms.uv_scale = Vector2(uvs.x, uvs.y);
		r_ms.uv_offset = Vector2(uvo.x, uvo.y);
		r_ms.uv1_triplanar = bm->get_flag(BaseMaterial3D::FLAG_UV1_USE_TRIPLANAR);
		r_ms.uv1_world_triplanar = bm->get_flag(BaseMaterial3D::FLAG_UV1_USE_WORLD_TRIPLANAR);
		BaseMaterial3D::TextureFilter tf = bm->get_texture_filter();
		r_ms.nearest_filter = (tf == BaseMaterial3D::TEXTURE_FILTER_NEAREST || tf == BaseMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS || tf == BaseMaterial3D::TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC);
		r_ms.texture_key = _ensure_gx_texture(bm->get_texture(BaseMaterial3D::TEXTURE_ALBEDO), r_gx);
		if (!r_gx.is_performance_preset() && bm->get_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING)) {
			r_ms.normal_texture_key = _ensure_gx_texture(bm->get_texture(BaseMaterial3D::TEXTURE_NORMAL), r_gx);
			r_ms.normal_scale = bm->get_normal_scale();
		}

		BaseMaterial3D::BillboardMode bb = bm->get_billboard_mode();
		if (bb == BaseMaterial3D::BILLBOARD_ENABLED) {
			Vector3 sc = r_xform.basis.get_scale();
			r_xform.basis = p_cam_xform.basis.orthonormalized().scaled(sc);
		} else if (bb == BaseMaterial3D::BILLBOARD_FIXED_Y) {
			Vector3 sc = r_xform.basis.get_scale();
			Vector3 look = p_cam_xform.origin - r_xform.origin;
			look.y = 0.0f;
			if (look.length_squared() > 0.0001f) {
				r_xform.basis = Basis::looking_at(-look.normalized(), Vector3(0, 1, 0)).scaled(sc);
			}
		}
	} else if (ShaderMaterial *sm = Object::cast_to<ShaderMaterial>(p_mat.ptr())) {
		// Cached full GLSL-to-GX-TEV translator for 3D ShaderMaterials
		static HashMap<uint64_t, WiiShaderTev::CompiledProgram> s_glsl3d_cache;
		const WiiShaderTev::CompiledProgram *prog = nullptr;
		if (sm->get_shader().is_valid()) {
			uint64_t sid = (uint64_t)sm->get_shader()->get_instance_id();
			if (const WiiShaderTev::CompiledProgram *cached = s_glsl3d_cache.getptr(sid)) {
				prog = cached;
			} else {
				const String &code = sm->get_shader()->get_code();
				s_glsl3d_cache[sid] = WiiShaderTev::compile(code);
				prog = s_glsl3d_cache.getptr(sid);
			}
		}
		bool uses_time = false;
		if (prog && prog->valid) {
			prog->apply_to_material(r_ms, OS::get_singleton() ? (double)OS::get_singleton()->get_ticks_usec() / 1000000.0 : 0.0);
			uses_time = prog->uses_time;
		}
		struct { bool uses_time; } info = { uses_time };

		Variant vcol = sm->get_shader_parameter("albedo");
		if (vcol.get_type() != Variant::COLOR) vcol = sm->get_shader_parameter("albedo_color");
		if (vcol.get_type() != Variant::COLOR) vcol = sm->get_shader_parameter("color");
		if (vcol.get_type() != Variant::COLOR) vcol = sm->get_shader_parameter("tint");
		if (vcol.get_type() != Variant::COLOR) vcol = sm->get_shader_parameter("modulate");
		if (vcol.get_type() == Variant::COLOR) {
			r_ms.albedo = vcol;
			if (r_ms.albedo.a < 0.99f) r_ms.transparent = true;
		}
		Variant vem = sm->get_shader_parameter("emission");
		if (vem.get_type() != Variant::COLOR) vem = sm->get_shader_parameter("emission_color");
		if (vem.get_type() == Variant::COLOR) {
			r_ms.emission = vem;
			Variant ven = sm->get_shader_parameter("emission_energy");
			if (ven.get_type() == Variant::FLOAT || ven.get_type() == Variant::INT) {
				r_ms.emission *= (float)ven;
			}
		}
		Variant vrough = sm->get_shader_parameter("roughness");
		if (vrough.get_type() == Variant::FLOAT || vrough.get_type() == Variant::INT) {
			r_ms.roughness = (float)vrough;
		}
		Variant vspec = sm->get_shader_parameter("specular");
		if (vspec.get_type() == Variant::FLOAT || vspec.get_type() == Variant::INT) {
			r_ms.specular = (float)vspec;
		}
		Variant vsc = sm->get_shader_parameter("uv1_scale");
		if (vsc.get_type() == Variant::VECTOR3) {
			Vector3 s3 = vsc;
			r_ms.uv_scale = Vector2(s3.x, s3.y);
		} else if (vsc.get_type() == Variant::VECTOR2) {
			r_ms.uv_scale = vsc;
		}
		Variant voff = sm->get_shader_parameter("uv1_offset");
		if (voff.get_type() == Variant::VECTOR3) {
			Vector3 o3 = voff;
			r_ms.uv_offset = Vector2(o3.x, o3.y);
		} else if (voff.get_type() == Variant::VECTOR2) {
			r_ms.uv_offset = voff;
		}
		if (info.uses_time) {
			Variant vspd = sm->get_shader_parameter("scroll_speed");
			if (vspd.get_type() == Variant::VECTOR2) {
				double t_sec = OS::get_singleton() ? ((double)OS::get_singleton()->get_ticks_usec() / 1000000.0) : 0.0;
				r_ms.uv_offset += (Vector2)vspd * (float)t_sec;
			}
		}
		Variant vtex = sm->get_shader_parameter("texture_albedo");
		if (vtex.get_type() != Variant::OBJECT) vtex = sm->get_shader_parameter("albedo_texture");
		if (vtex.get_type() != Variant::OBJECT) vtex = sm->get_shader_parameter("main_tex");
		if (vtex.get_type() != Variant::OBJECT) vtex = sm->get_shader_parameter("tex");
		if (vtex.get_type() == Variant::OBJECT) {
			Ref<Texture2D> stex = Object::cast_to<Texture2D>(vtex.get_validated_object());
			r_ms.texture_key = _ensure_gx_texture(stex, r_gx);
		}
		if (!r_gx.is_performance_preset()) {
			Variant vnrm = sm->get_shader_parameter("texture_normal");
			if (vnrm.get_type() != Variant::OBJECT) vnrm = sm->get_shader_parameter("normal_map");
			if (vnrm.get_type() != Variant::OBJECT) vnrm = sm->get_shader_parameter("normal_texture");
			if (vnrm.get_type() == Variant::OBJECT) {
				Ref<Texture2D> ntex = Object::cast_to<Texture2D>(vnrm.get_validated_object());
				r_ms.normal_texture_key = _ensure_gx_texture(ntex, r_gx);
			}
			Variant vnsc = sm->get_shader_parameter("normal_scale");
			if (vnsc.get_type() != Variant::FLOAT && vnsc.get_type() != Variant::INT) vnsc = sm->get_shader_parameter("normal_map_depth");
			if (vnsc.get_type() != Variant::FLOAT && vnsc.get_type() != Variant::INT) vnsc = sm->get_shader_parameter("normal_depth");
			if (vnsc.get_type() == Variant::FLOAT || vnsc.get_type() == Variant::INT) {
				r_ms.normal_scale = (float)vnsc;
			}
		}
	} else if (WiiMaterial *wm = Object::cast_to<WiiMaterial>(p_mat.ptr())) {
		double t_sec = OS::get_singleton() ? ((double)OS::get_singleton()->get_ticks_usec() / 1000000.0) : 0.0;
		r_ms.albedo = wm->get_albedo_color();
		r_ms.texture_key = _ensure_gx_texture(wm->get_albedo_texture(), r_gx);
		r_ms.normal_texture_key = r_gx.is_performance_preset() ? 0 : _ensure_gx_texture(wm->get_normal_texture(), r_gx);
		r_ms.normal_scale = wm->get_normal_scale();
		r_ms.detail_texture_key = r_gx.is_performance_preset() ? 0 : _ensure_gx_texture(wm->get_detail_texture(), r_gx);
		r_ms.tev_combine_mode = (int)wm->get_tev_combine_mode();
		r_ms.blend_mode = (int)wm->get_blend_mode();
		r_ms.alpha_scissor_threshold = wm->get_alpha_scissor_threshold();
		r_ms.alpha_scissor = (r_ms.blend_mode == WiiMaterial::BLEND_ALPHA_SCISSOR);
		r_ms.transparent = (r_ms.blend_mode == WiiMaterial::BLEND_ALPHA || r_ms.blend_mode == WiiMaterial::BLEND_ADD || r_ms.blend_mode == WiiMaterial::BLEND_MUL || (r_ms.blend_mode == WiiMaterial::BLEND_OPAQUE && r_ms.albedo.a < 0.99f));
		r_ms.cull_mode = (int)wm->get_cull_mode();
		r_ms.uv_scale = wm->get_uv_scale();
		r_ms.uv_offset = wm->get_uv_offset() + wm->get_uv_scroll_speed() * (float)t_sec;
		r_ms.detail_uv_scale = wm->get_detail_uv_scale();
		r_ms.detail_uv_offset = wm->get_detail_uv_offset() + wm->get_detail_scroll_speed() * (float)t_sec;
		r_ms.emission = wm->get_emission_color() * wm->get_emission_energy();
		r_ms.specular = wm->get_specular();
		r_ms.roughness = wm->get_roughness();
		r_ms.unshaded = wm->is_unshaded();
		r_ms.no_depth_test = wm->is_no_depth_test();
		r_ms.disable_fog = wm->is_disable_fog();
		r_ms.nearest_filter = wm->is_nearest_filter();
		r_ms.use_vertex_color = wm->is_use_vertex_color();
	}
}

// Frustum planes point outward. Test the nearest AABB corner against each plane.
static bool _outside_camera_frustum(const AABB &p_local, const Transform3D &p_xform, const Vector<Plane> &p_planes) {
	if (p_planes.size() != 6 || !p_local.has_volume()) {
		return false;
	}
	const AABB world = p_xform.xform(p_local);
	const Vector3 end = world.position + world.size;
	for (int i = 0; i < p_planes.size(); i++) {
		const Plane &plane = p_planes[i];
		const Vector3 nearest(plane.normal.x >= 0 ? world.position.x : end.x,
				plane.normal.y >= 0 ? world.position.y : end.y,
				plane.normal.z >= 0 ? world.position.z : end.z);
		if (plane.distance_to(nearest) > 0.01f) {
			return true;
		}
	}
	return false;
}

struct OpaqueStateSort {
	bool operator()(const DrawItem3D &p_a, const DrawItem3D &p_b) const {
		if (p_a.mat.texture_key != p_b.mat.texture_key) {
			return p_a.mat.texture_key < p_b.mat.texture_key;
		}
		if (p_a.gpu_mesh != p_b.gpu_mesh) {
			return p_a.gpu_mesh < p_b.gpu_mesh;
		}
		return p_a.cam_dist_sq < p_b.cam_dist_sq;
	}
};

struct TransparentDistanceSort {
	bool operator()(const DrawItem3D &p_a, const DrawItem3D &p_b) const {
		return p_a.cam_dist_sq > p_b.cam_dist_sq;
	}
};

static void _collect_3d_items(Node *p_node, GXRendererWii &r_gx, const Transform3D &p_cam_xform, const Vector<Plane> &p_frustum, bool p_shadow_pass, LocalVector<DrawItem3D> &r_opaque, LocalVector<DrawItem3D> &r_transp) {
	if (!p_node) return;
	auto push_item = [&](const DrawItem3D &item) {
		if (item.mat.transparent) {
			r_transp.push_back(item);
		} else {
			r_opaque.push_back(item);
		}
	};

	if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
		if (mi->is_visible_in_tree()) {
			Ref<Mesh> mesh = mi->get_mesh();
			if (mesh.is_valid()) {
				Ref<Skin> skin = mi->get_skin();
				Transform3D base_xform = mi->get_global_transform();
				if (skin.is_valid() ||
						(p_shadow_pass && mi->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF) ||
						!_outside_camera_frustum(mi->get_aabb(), base_xform, p_frustum)) {
					float dist_sq = base_xform.origin.distance_squared_to(p_cam_xform.origin);
					bool cast_sh = (mi->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
					Skeleton3D *skel = skin.is_valid() ? Object::cast_to<Skeleton3D>(mi->get_node_or_null(mi->get_skeleton_path())) : nullptr;
					bool has_skin = (skel && skel->get_bone_count() > 0 && skin.is_valid());
				Vector<Transform3D> bone_xforms;
				int bcount = 0;
				if (has_skin) {
					skel->force_update_all_bone_transforms();
					bcount = skin->get_bind_count();
					bone_xforms.resize(bcount);
					int skel_bones = skel->get_bone_count();
					uint64_t bmap_key = ((uint64_t)skin->get_instance_id() ^ ((uint64_t)skel->get_instance_id() << 1));
					if (!g_skin_bone_map.has(bmap_key) || g_skin_bone_map[bmap_key].size() != bcount) {
						Vector<int> bmap;
						bmap.resize(bcount);
						for (int bi = 0; bi < bcount; bi++) {
							int bone_idx = skin->get_bind_bone(bi);
							if (bone_idx < 0) {
								bone_idx = skel->find_bone(skin->get_bind_name(bi));
							}
							bmap.write[bi] = bone_idx;
						}
						g_skin_bone_map[bmap_key] = bmap;
					}
					const int *bmap_ptr = g_skin_bone_map[bmap_key].ptr();
					Transform3D *bx_w = bone_xforms.ptrw();
					for (int bi = 0; bi < bcount; bi++) {
						int bone_idx = bmap_ptr[bi];
						if (bone_idx >= 0 && bone_idx < skel_bones) {
							bx_w[bi] = skel->get_bone_global_pose(bone_idx) * skin->get_bind_pose(bi);
						} else {
							bx_w[bi] = Transform3D();
						}
					}
				}

				int scount = mesh->get_surface_count();
				for (int s = 0; s < scount; s++) {
					DrawItem3D item;
					item.xform = has_skin ? skel->get_global_transform() : base_xform;
					item.cam_dist_sq = dist_sq;
					item.cast_shadow = cast_sh;
					_extract_material(mi->get_active_material(s), item.mat, r_gx, item.xform, p_cam_xform);

					bool did_skin = false;
					if (has_skin) {
						const CachedSkinSurface *cs = _get_skin_surface(mesh, s);
						if (cs) {
							int vcount = cs->verts.size();
							const Vector3 *vp = cs->verts.ptr();
							const Vector3 *np = cs->norms.is_empty() ? nullptr : cs->norms.ptr();
							int ncount = cs->norms.size();
							const Vector2 *uvp = cs->uvs.is_empty() ? nullptr : cs->uvs.ptr();
							int uvcount = cs->uvs.size();
							const int32_t *bp = cs->bones.ptr();
							const float *wp = cs->weights.ptr();
							int bsize = cs->bones.size();
							int wsize = cs->weights.size();
							int infl = cs->infl;
							int max_k = MIN(infl, 4);
							const Transform3D *bx = bone_xforms.ptr();

							// Skin each unique vertex directly into item.skinned_pos / skinned_norm (zero owned_verts copy!).
							if (item.skinned_pos.resize(vcount) != OK || item.skinned_norm.resize(vcount) != OK) {
								item.skinned_pos.clear();
								item.skinned_norm.clear();
								continue;
							}
							Vector3 *sp_out = item.skinned_pos.ptrw();
							Vector3 *sn_out = item.skinned_norm.ptrw();
							if (sp_out && sn_out) {
								for (int vi = 0; vi < vcount; vi++) {
									const Vector3 &p = vp[vi];
									Vector3 n = (np && vi < ncount) ? np[vi] : Vector3(0, 1, 0);
									int base = vi * infl;
									if (base < bsize && base < wsize) {
										float w0 = wp[base];
										int b0 = bp[base];
										if (w0 >= 0.85f && b0 >= 0 && b0 < bcount) {
											sp_out[vi] = bx[b0].xform(p);
											sn_out[vi] = bx[b0].basis.xform(n);
											continue;
										}
									}
									Vector3 sp(0, 0, 0), sn(0, 0, 0);
									float wsum = 0.0f;
									for (int k = 0; k < max_k; k++) {
										if (base + k >= bsize || base + k >= wsize) break;
										float w = wp[base + k];
										if (w > 0.01f) {
											int b = bp[base + k];
											if (b >= 0 && b < bcount) {
												sp += bx[b].xform(p) * w;
												sn += bx[b].basis.xform(n) * w;
												wsum += w;
											}
										}
									}
									if (wsum > 0.01f) {
										float inv_w = 1.0f / wsum;
										sp_out[vi] = sp * inv_w;
										sn_out[vi] = sn * inv_w;
									} else {
										sp_out[vi] = p;
										sn_out[vi] = n;
									}
								}
								item.skinned_uvs = cs->uvs.is_empty() ? nullptr : &cs->uvs;
								item.skinned_indices = cs->indices.is_empty() ? nullptr : &cs->indices;
								did_skin = true;
							} else {
								item.skinned_pos.clear();
								item.skinned_norm.clear();
							}
						}
					}

					if (!did_skin) {
						const CachedIndexedMesh *idx = _get_indexed_surface(mesh, s);
						if (!idx) continue;
						if (idx->has_gpu) { item.gpu_mesh = &idx->gpu; } else { item.skinned_pos = idx->pos; item.compact_norm = idx->norm_s8.is_empty() ? nullptr : &idx->norm_s8; item.skinned_uvs = idx->uvs.is_empty() ? nullptr : &idx->uvs; item.compact_idx16 = idx->idx16.is_empty() ? nullptr : &idx->idx16; item.skinned_indices = idx->indices.is_empty() ? nullptr : &idx->indices; item.is_compact = true; }
					}
					push_item(item);
				}
				}
			}
		}
#ifdef MODULE_CSG_ENABLED
	} else if (CSGShape3D *csg = Object::cast_to<CSGShape3D>(p_node)) {
		if (csg->is_visible_in_tree() && csg->is_root_shape()) {
			uint64_t ckey = (uint64_t)csg->get_instance_id();
			if (!g_csg_cache.has(ckey)) {
				Array meshes = csg->get_meshes();
				if (meshes.size() >= 2) {
					CachedCSGMesh entry;
					entry.local_xf = meshes[0];
					entry.mesh = meshes[1];
					if (entry.mesh.is_valid()) {
						g_csg_cache[ckey] = entry;
					}
				}
			}
			if (g_csg_cache.has(ckey)) {
				const CachedCSGMesh &ce = g_csg_cache[ckey];
				Ref<Mesh> mesh = ce.mesh;
				if (mesh.is_valid()) {
					Transform3D xform = csg->get_global_transform() * ce.local_xf;
					int scount = mesh->get_surface_count();
					bool csg_sh = (csg->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
					for (int s = 0; s < scount; s++) {
						const Vector<GXRendererWii::Vertex3D> *tris = _get_surface_tris(mesh, s);
						if (!tris || tris->is_empty()) continue;
						DrawItem3D item;
						item.cast_shadow = csg_sh;
						item.xform = xform;
						item.cam_dist_sq = xform.origin.distance_squared_to(p_cam_xform.origin);
						item.verts_ptr = tris;
						Ref<Material> mat = csg->get_material_override();
						if (mat.is_null()) {
							mat = mesh->surface_get_material(s);
						}
						_extract_material(mat, item.mat, r_gx, xform, p_cam_xform);
						push_item(item);
					}
				}
			}
		}
#endif
} else if (MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(p_node)) {
if (mmi->is_visible_in_tree() && mmi->get_multimesh().is_valid()) {
Ref<MultiMesh> mm = mmi->get_multimesh();
Ref<Mesh> mesh = mm->get_mesh();
if (mesh.is_valid()) {
int icount = mm->get_visible_instance_count();
if (icount < 0) icount = mm->get_instance_count();
icount = MIN(icount, 256);
if (icount > 0) {
uint64_t mm_key = (uint64_t)mmi->get_instance_id();
uint64_t mesh_id = (uint64_t)mesh->get_instance_id();
bool use_colors = mm->is_using_colors();
CachedMM &cmm = g_mm_cache[mm_key]; cmm.last_used = g_render_frame;
if (cmm.instance_count != icount || cmm.mesh_id != mesh_id || cmm.use_colors != use_colors || (g_render_frame - cmm.last_refresh) >= 60) {
cmm.instance_count = icount; cmm.mesh_id = mesh_id; cmm.use_colors = use_colors; cmm.last_refresh = g_render_frame;
cmm.bounds = mesh->get_aabb(); cmm.diag = cmm.bounds.size.length();
cmm.max_dist_sq = (cmm.diag < 2.2f) ? (26.0f * 26.0f) : (64.0f * 64.0f);
cmm.xforms.resize(icount);
if (use_colors) cmm.colors.resize(icount); else cmm.colors.clear();
for (int idx = 0; idx < icount; idx++) {
cmm.xforms.write[idx] = mm->get_instance_transform(idx);
if (use_colors) cmm.colors.write[idx] = mm->get_instance_color(idx);
}
}
Transform3D base_xform = mmi->get_global_transform();
Vector3 cam_pos = p_cam_xform.origin;
Vector3 cam_fwd = -p_cam_xform.basis.get_column(2);
float back_pad = -MAX(3.0f, cmm.diag * 1.25f);
bool mmi_sh = (mmi->get_cast_shadows_setting() != GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
float dist_lim_sq = p_shadow_pass ? (24.0f * 24.0f) : cmm.max_dist_sq;
int vis_i[256]; Transform3D vis_xf[256]; float vis_dsq[256]; int vn = 0;
const Transform3D *xfp = cmm.xforms.ptr();
for (int idx = 0; idx < icount; idx++) {
Transform3D xf = base_xform * xfp[idx];
Vector3 d = xf.origin - cam_pos;
float dsq = d.length_squared();
if (dsq > dist_lim_sq) continue;
if (!p_shadow_pass && d.dot(cam_fwd) < back_pad) continue;
if (!p_shadow_pass && _outside_camera_frustum(cmm.bounds, xf, p_frustum)) continue;
vis_i[vn] = idx; vis_xf[vn] = xf; vis_dsq[vn] = dsq; vn++;
}
if (vn > 0) {
int scount = mesh->get_surface_count();
const Color *colp = use_colors ? cmm.colors.ptr() : nullptr;
for (int s = 0; s < scount; s++) {
const CachedIndexedMesh *idxm = _get_indexed_surface(mesh, s);
if (!idxm) continue;
Ref<Material> mat = mmi->get_material_override();
if (mat.is_null()) mat = mesh->surface_get_material(s);
GXRendererWii::MaterialState base_mat;
_extract_material(mat, base_mat, r_gx, base_xform, p_cam_xform);
const PackedVector2Array *uvs_p = idxm->uvs.is_empty() ? nullptr : &idxm->uvs;
const PackedInt32Array *ind_p = idxm->indices.is_empty() ? nullptr : &idxm->indices;
for (int k = 0; k < vn; k++) {
DrawItem3D item;
item.cast_shadow = (mmi_sh && vis_dsq[k] < 576.0f);
item.xform = vis_xf[k];
item.cam_dist_sq = vis_dsq[k];
if (idxm->has_gpu) { item.gpu_mesh = &idxm->gpu; } else { item.skinned_pos = idxm->pos; item.compact_norm = idxm->norm_s8.is_empty() ? nullptr : &idxm->norm_s8; item.skinned_uvs = uvs_p; item.compact_idx16 = idxm->idx16.is_empty() ? nullptr : &idxm->idx16; item.skinned_indices = ind_p; item.is_compact = true; }
item.mat = base_mat;
if (colp) item.mat.albedo = base_mat.albedo * colp[vis_i[k]];
push_item(item);
}
}
}
}
}
}	} else if (Label3D *lbl3 = Object::cast_to<Label3D>(p_node)) {
		if (lbl3->is_visible_in_tree() && !lbl3->get_text().is_empty()) {
			Label3DItem litem;
			litem.pos = lbl3->get_global_transform().origin;
			litem.text = lbl3->get_text();
			litem.color = lbl3->get_modulate();
			litem.font = lbl3->get_font();
			if (litem.font.is_null() && ThemeDB::get_singleton()) {
				litem.font = ThemeDB::get_singleton()->get_fallback_font();
			}
			litem.font_size = CLAMP(lbl3->get_font_size() / 2, 12, 32);
			g_label3d_items.push_back(litem);
		}
	} else if (Sprite3D *sp3 = Object::cast_to<Sprite3D>(p_node)) {
		if (sp3->is_visible_in_tree() && sp3->get_texture().is_valid()) {
			Ref<Texture2D> tex = sp3->get_texture();
			Vector2 tsz = tex->get_size() * sp3->get_pixel_size();
			float hw = tsz.x * 0.5f, hh = tsz.y * 0.5f;
			DrawItem3D item;
			item.xform = sp3->get_global_transform();
			item.cam_dist_sq = item.xform.origin.distance_squared_to(p_cam_xform.origin);
			item.owned_verts.resize(6);
			GXRendererWii::Vertex3D v0{ Vector3(-hw, hh, 0), Vector3(0, 0, 1), Vector2(0, 0), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v1{ Vector3(hw, hh, 0), Vector3(0, 0, 1), Vector2(1, 0), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v2{ Vector3(hw, -hh, 0), Vector3(0, 0, 1), Vector2(1, 1), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v3{ Vector3(-hw, -hh, 0), Vector3(0, 0, 1), Vector2(0, 1), 255, 255, 255, 255 };
			item.owned_verts.write[0] = v0; item.owned_verts.write[1] = v1; item.owned_verts.write[2] = v2;
			item.owned_verts.write[3] = v0; item.owned_verts.write[4] = v2; item.owned_verts.write[5] = v3;
			item.mat.albedo = sp3->get_modulate();
			item.mat.unshaded = true;
			item.mat.transparent = true;
			item.mat.cull_mode = 2;
			item.mat.texture_key = _ensure_gx_texture(tex, r_gx);
			push_item(item);
		}
	} else if (CPUParticles3D *cp3 = Object::cast_to<CPUParticles3D>(p_node)) {
		if (cp3->is_visible_in_tree() && cp3->is_emitting()) {
			int amount = MIN(cp3->get_amount(), 48);
			float life = MAX(0.1f, (float)cp3->get_lifetime());
			float t_now = (float)(OS::get_singleton()->get_ticks_msec() * 0.001);
			Vector3 grav = cp3->get_gravity();
			Vector3 dir = cp3->get_direction().normalized();
			float vel_min = cp3->get_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY);
			float vel_max = MAX(vel_min, cp3->get_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY));
			float spread_deg = cp3->get_spread();
			float scl = MAX(0.12f, cp3->get_param_min(CPUParticles3D::PARAM_SCALE) * 0.24f);
			Transform3D base = cp3->get_global_transform();
			Color pcol = cp3->get_color();
			Ref<Mesh> pmesh = cp3->get_mesh();
			if (pmesh.is_valid() && pmesh->get_surface_count() > 0) {
				Ref<BaseMaterial3D> pmat = pmesh->surface_get_material(0);
				if (pmat.is_valid()) {
					Color mc = pmat->get_albedo();
					if (pmat->get_feature(BaseMaterial3D::FEATURE_EMISSION)) {
						Color em = pmat->get_emission() * pmat->get_emission_energy_multiplier();
						mc = Color(CLAMP(mc.r + em.r, 0.0f, 1.0f), CLAMP(mc.g + em.g, 0.0f, 1.0f), CLAMP(mc.b + em.b, 0.0f, 1.0f), mc.a);
					}
					pcol = pcol * mc;
				}
			}
			Vector<GXRendererWii::Vertex3D> quad;
			quad.resize(6);
			GXRendererWii::Vertex3D v0{ Vector3(-scl, scl, 0), Vector3(0, 0, 1), Vector2(0, 0), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v1{ Vector3(scl, scl, 0), Vector3(0, 0, 1), Vector2(1, 0), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v2{ Vector3(scl, -scl, 0), Vector3(0, 0, 1), Vector2(1, 1), 255, 255, 255, 255 };
			GXRendererWii::Vertex3D v3{ Vector3(-scl, -scl, 0), Vector3(0, 0, 1), Vector2(0, 1), 255, 255, 255, 255 };
			quad.write[0] = v0; quad.write[1] = v1; quad.write[2] = v2;
			quad.write[3] = v0; quad.write[4] = v2; quad.write[5] = v3;
			uint64_t pid = (uint64_t)cp3->get_instance_id();
			if (!g_particle_start_time.has(pid)) {
				g_particle_start_time[pid] = t_now;
			}
			float elapsed_p = MAX(0.0f, t_now - g_particle_start_time[pid]);
			bool one_shot = cp3->get_one_shot();
			float exp_ratio = cp3->get_explosiveness_ratio();
			for (int i = 0; i < amount; i++) {
				float delay = (float)i * (life / (float)amount) * (1.0f - exp_ratio);
				float phase = 0.0f;
				if (one_shot) {
					phase = elapsed_p - delay;
					if (phase < 0.0f || phase >= life) {
						continue;
					}
				} else {
					phase = Math::fmod(elapsed_p + delay, life);
				}
				float ang = (float)i * 2.39996f;
				float elev = ((float)(i % 7) / 3.0f) - 1.0f;
				Vector3 v0_dir;
				if (spread_deg >= 90.0f) {
					float r_xz = Math::sqrt(MAX(0.0f, 1.0f - elev * elev));
					v0_dir = Vector3(Math::cos(ang) * r_xz, elev, Math::sin(ang) * r_xz);
				} else {
					Vector3 spread(Math::cos(ang) * 0.35f, 0.2f, Math::sin(ang) * 0.35f);
					v0_dir = (dir + spread).normalized();
				}
				float spd = Math::lerp(vel_min, vel_max, (float)(i % 5) / 4.0f);
				Vector3 pos = v0_dir * spd * phase + 0.5f * grav * phase * phase;
				DrawItem3D item;
				item.xform = Transform3D(p_cam_xform.basis.orthonormalized(), base.xform(pos));
				item.cam_dist_sq = item.xform.origin.distance_squared_to(p_cam_xform.origin);
				item.owned_verts = quad;
				item.mat.unshaded = true;
				item.mat.transparent = true;
				item.mat.disable_fog = true;
				item.mat.depth_draw_mode = 2;
				item.mat.cull_mode = 2;
				item.mat.albedo = Color(pcol.r, pcol.g, pcol.b, pcol.a * (1.0f - phase / life));
				push_item(item);
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_3d_items(p_node->get_child(i), r_gx, p_cam_xform, p_frustum, p_shadow_pass, r_opaque, r_transp);
	}
}

static float _measure_real_font_width(const Ref<Font> &p_font, int p_font_size, const String &p_text) {
	if (p_text.is_empty()) return 0.0f;
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (p_font.is_valid() && ts) {
		TypedArray<RID> rids = p_font->get_rids();
		if (rids.size() > 0) {
			RID frid = rids[0];
			int fsz = MAX(8, p_font_size);
			float w = 0.0f;
			for (int i = 0; i < p_text.length(); i++) {
				char32_t ch = p_text[i];
				if (ch == '\n') break;
				int32_t glyph = ts->font_get_glyph_index(frid, fsz, ch, 0);
				Vector2 adv = ts->font_get_glyph_advance(frid, fsz, glyph);
				w += adv.x > 0.0f ? adv.x : (float)fsz * 0.5f;
			}
			return w;
		}
	}
	return (float)p_text.length() * (float)p_font_size * 0.55f;
}

static HashMap<uint64_t, Vector2i> g_font_atlas_sizes;
static HashSet<uint64_t> g_font_prewarmed;

static void _draw_real_font_text(GXRendererWii &r_gx, const Ref<Font> &p_font, int p_font_size, const Vector2 &p_pos, const String &p_text, const Color &p_color) {
	if (p_text.is_empty()) {
		return;
	}
	TextServer *ts = TextServerManager::get_singleton() ? TextServerManager::get_singleton()->get_primary_interface().ptr() : nullptr;
	if (p_font.is_valid() && ts) {
		TypedArray<RID> rids = p_font->get_rids();
		if (rids.size() > 0) {
			RID frid = rids[0];
			Vector2i fsz(MAX(8, p_font_size), 0);
			uint64_t base_tkey = 0xF000000000000000ULL ^ ((uint64_t)frid.get_id() << 16) ^ ((uint64_t)fsz.x << 4);
			if (!g_font_prewarmed.has(base_tkey)) {
				g_font_prewarmed.insert(base_tkey);
				for (char32_t ch = 32; ch <= 126; ch++) {
					int32_t g = ts->font_get_glyph_index(frid, fsz.x, ch, 0);
					ts->font_get_glyph_texture_idx(frid, fsz, g);
				}
			}
			float ascent = Math::floor((float)ts->font_get_ascent(frid, fsz.x));
			Vector2 pen(Math::floor(p_pos.x), Math::floor(p_pos.y) + (ascent > 0.0f ? ascent : (float)fsz.x));
			bool drew_any = false;
			for (int i = 0; i < p_text.length(); i++) {
				char32_t ch = p_text[i];
				if (ch == '\n') {
					pen.x = p_pos.x;
					pen.y += (float)fsz.x * 1.25f;
					continue;
				}
				int32_t glyph = ts->font_get_glyph_index(frid, fsz.x, ch, 0);
				Vector2 adv = ts->font_get_glyph_advance(frid, fsz.x, glyph);
				int32_t tex_idx = ts->font_get_glyph_texture_idx(frid, fsz, glyph);
				if (tex_idx >= 0) {
					uint64_t tkey = 0xF000000000000000ULL ^ ((uint64_t)frid.get_id() << 16) ^ ((uint64_t)fsz.x << 4) ^ (uint64_t)tex_idx;
					Vector2i atlas_sz(0, 0);
					if (!r_gx.has_texture(tkey) || !g_font_atlas_sizes.has(tkey)) {
						Ref<Image> atlas = ts->font_get_texture_image(frid, fsz, tex_idx);
						if (atlas.is_valid() && !atlas->is_empty()) {
							if (r_gx.upload_texture(tkey, atlas)) {
								atlas_sz = Vector2i(atlas->get_width(), atlas->get_height());
								g_font_atlas_sizes[tkey] = atlas_sz;
							}
						}
					} else {
						atlas_sz = g_font_atlas_sizes[tkey];
					}
					if (atlas_sz.x > 0 && atlas_sz.y > 0) {
						Vector2 gsz = ts->font_get_glyph_size(frid, fsz, glyph);
						Vector2 gofs = ts->font_get_glyph_offset(frid, fsz, glyph);
						Rect2 uv = ts->font_get_glyph_uv_rect(frid, fsz, glyph);
						if (gsz.x > 0.0f && gsz.y > 0.0f) {
							Rect2 norm_uv(uv.position.x / (float)atlas_sz.x, uv.position.y / (float)atlas_sz.y, uv.size.x / (float)atlas_sz.x, uv.size.y / (float)atlas_sz.y);
							Vector2 gp(Math::floor(pen.x + gofs.x), Math::floor(pen.y + gofs.y));
							r_gx.draw_textured_rect_2d(Rect2(gp, gsz), tkey, norm_uv, p_color);
							drew_any = true;
						}
					}
				}
				pen.x += adv.x > 0.0f ? adv.x : (float)fsz.x * 0.5f;
			}
			if (drew_any) {
				return;
			}
		}
	}
	r_gx.draw_text_2d(p_pos, p_text, MAX(1.2f, (float)p_font_size / 10.0f), p_color);
}

static Rect2 _ctrl_screen_rect(Control *p_ctrl) {
	Rect2 r = p_ctrl->get_rect();
	Transform2D st = p_ctrl->get_screen_transform();
	Vector2 pos = st.xform(Vector2(0, 0));
	Vector2 sz(r.size.x * st.columns[0].length(), r.size.y * st.columns[1].length());
	return Rect2(pos, sz);
}

static void _draw_stylebox_or_default(GXRendererWii &r_gx, Control *p_ctrl, const StringName &p_sb_name, const Rect2 &p_rect, const Color &p_default_bg, const Color &p_default_border, bool p_draw_border) {
	Color bg = p_default_bg;
	Color border = p_default_border;
	float bw = p_draw_border ? 1.5f : 0.0f;
	float radius = 3.0f;
	Ref<StyleBox> sb = p_ctrl->get_theme_stylebox(p_sb_name);
	if (StyleBoxFlat *sbf = Object::cast_to<StyleBoxFlat>(sb.ptr())) {
		bg = sbf->get_bg_color();
		int max_bw = MAX(MAX(sbf->get_border_width(SIDE_LEFT), sbf->get_border_width(SIDE_RIGHT)), MAX(sbf->get_border_width(SIDE_TOP), sbf->get_border_width(SIDE_BOTTOM)));
		if (max_bw > 0) {
			border = sbf->get_border_color();
			bw = (float)max_bw;
		} else {
			bw = 0.0f;
		}
		int cr = MAX(MAX(sbf->get_corner_radius(CORNER_TOP_LEFT), sbf->get_corner_radius(CORNER_TOP_RIGHT)),
				MAX(sbf->get_corner_radius(CORNER_BOTTOM_LEFT), sbf->get_corner_radius(CORNER_BOTTOM_RIGHT)));
		radius = (float)cr;
	}
	r_gx.draw_rounded_rect_2d(p_rect, bg * p_ctrl->get_modulate(), radius);
	if (bw > 0.0f) {
		r_gx.draw_rounded_rect_outline_2d(p_rect, border * p_ctrl->get_modulate(), bw, radius);
	}
}

static bool _wii_btn_debounce_ok() {
	static uint64_t last = 0;
	uint64_t now = Engine::get_singleton() ? Engine::get_singleton()->get_frames_drawn() : 0;
	if (last != 0 && now - last < 20) {
		return false;
	}
	last = now ? now : 1;
	return true;
}

static void _render_label3d_items(Camera3D *p_cam, GXRendererWii &p_gx) {
	if (!p_cam || g_label3d_items.is_empty()) {
		return;
	}
	Transform3D inv_cam = p_cam->get_global_transform().affine_inverse();
	float aspect = p_gx.get_config().widescreen_16_9 ? (16.0f / 9.0f) : (4.0f / 3.0f);
	float tan_half_y = Math::tan(Math::deg_to_rad(p_cam->get_fov()) * 0.5f);
	if (p_cam->get_keep_aspect_mode() == Camera3D::KEEP_WIDTH) {
		tan_half_y /= aspect;
	}
	Size2 vp_sz(p_gx.get_config().widescreen_16_9 ? 854.0f : 640.0f, 480.0f);
	if (p_cam->get_viewport()) {
		Size2 vr = p_cam->get_viewport()->get_visible_rect().size;
		if (vr.y > vr.x) {
			vp_sz = vr;
		}
	}
	for (int i = 0; i < g_label3d_items.size(); i++) {
		const Label3DItem &l = g_label3d_items[i];
		Vector3 local = inv_cam.xform(l.pos);
		if (local.z >= -0.05f) {
			continue;
		}
		float dist = -local.z;
		if (dist > 45.0f) {
			continue;
		}
		float ndc_x = local.x / (dist * tan_half_y * aspect);
		float ndc_y = local.y / (dist * tan_half_y);
		if (Math::abs(ndc_x) > 1.2f || Math::abs(ndc_y) > 1.2f) {
			continue;
		}
		Vector2 sp((ndc_x * 0.5f + 0.5f) * vp_sz.x, (0.5f - ndc_y * 0.5f) * vp_sz.y);
		int px_size = CLAMP((int)((float)l.font_size * 5.0f / dist), 10, 26);
		float tw = _measure_real_font_width(l.font, px_size, l.text);
		_draw_real_font_text(p_gx, l.font, px_size, Vector2(sp.x - tw * 0.5f, sp.y - (float)px_size * 0.5f), l.text, l.color);
	}
	g_label3d_items.clear();
}

struct Glsl2DInfo {
	bool is_screen_space = false;
	bool has_dither = false;
	bool has_scanlines = false;
	bool has_vignette = false;
};

static Glsl2DInfo _analyze_glsl_2d(const Ref<Material> &p_mat) {
	static HashMap<uint64_t, Glsl2DInfo> s_glsl2d_cache;
	Glsl2DInfo info;
	Ref<ShaderMaterial> sm = p_mat;
	if (sm.is_valid() && sm->get_shader().is_valid()) {
		uint64_t sid = (uint64_t)sm->get_shader()->get_instance_id();
		if (const Glsl2DInfo *cached = s_glsl2d_cache.getptr(sid)) {
			return *cached;
		}
		String low = sm->get_shader()->get_code().to_lower();
		info.is_screen_space = low.contains("hint_screen_texture") || low.contains("screen_texture");
		info.has_dither = low.contains("dither") || low.contains("posteriz") || low.contains("color_depth") || low.contains("quantiz");
		info.has_scanlines = low.contains("scanline") || low.contains("grille") || low.contains("crt");
		info.has_vignette = low.contains("vignette");
		s_glsl2d_cache[sid] = info;
	}
	return info;
}

static void _emulate_screen_shader_2d(const Rect2 &p_rect, const Glsl2DInfo &p_info, const Ref<Material> &p_mat, GXRendererWii &r_gx) {
#ifdef WII_ENABLED
	if (p_info.has_dither) {
		GX_SetDither(GX_TRUE);
	}
#endif
	// Subtle GX-native scanline / vignette emulation for CRT post-processing shaders
	if (p_info.has_scanlines && p_rect.size.y > 16.0f) {
		float alpha = 0.08f;
		Ref<ShaderMaterial> sm = p_mat;
		if (sm.is_valid()) {
			Variant v = sm->get_shader_parameter("scanlines_opacity");
			if (v.get_type() != Variant::FLOAT) v = sm->get_shader_parameter("scanline_opacity");
			if (v.get_type() == Variant::FLOAT) alpha = CLAMP((float)v * 0.25f, 0.02f, 0.22f);
		}
		Color sc(0.0f, 0.0f, 0.0f, alpha);
		for (float y = p_rect.position.y; y < p_rect.position.y + p_rect.size.y; y += 4.0f) {
			r_gx.draw_rect_2d(Rect2(p_rect.position.x, y, p_rect.size.x, 1.5f), sc);
		}
	}
	if (p_info.has_vignette && p_rect.size.x > 32.0f && p_rect.size.y > 32.0f) {
		float bw = p_rect.size.x * 0.06f;
		float bh = p_rect.size.y * 0.06f;
		Color vc(0.0f, 0.0f, 0.0f, 0.18f);
		r_gx.draw_rect_2d(Rect2(p_rect.position.x, p_rect.position.y, p_rect.size.x, bh), vc);
		r_gx.draw_rect_2d(Rect2(p_rect.position.x, p_rect.position.y + p_rect.size.y - bh, p_rect.size.x, bh), vc);
		r_gx.draw_rect_2d(Rect2(p_rect.position.x, p_rect.position.y + bh, bw, p_rect.size.y - bh * 2.0f), vc);
		r_gx.draw_rect_2d(Rect2(p_rect.position.x + p_rect.size.x - bw, p_rect.position.y + bh, bw, p_rect.size.y - bh * 2.0f), vc);
	}
}

static void _render_live_2d(Node *p_node, GXRendererWii &r_gx, bool p_ir_valid, const Vector2 &p_ir_pos, bool p_a_just_pressed, bool p_osk_active) {
	if (!p_node) return;
	if (ColorRect *cr = Object::cast_to<ColorRect>(p_node)) {
		if (cr->is_visible_in_tree()) {
			Glsl2DInfo ginfo = _analyze_glsl_2d(cr->get_material());
			if (ginfo.is_screen_space) {
				_emulate_screen_shader_2d(_ctrl_screen_rect(cr), ginfo, cr->get_material(), r_gx);
			} else {
				Color col = cr->get_color() * cr->get_modulate();
				Ref<ShaderMaterial> sm = cr->get_material();
				if (sm.is_valid()) {
					Variant vcol = sm->get_shader_parameter("color");
					if (vcol.get_type() != Variant::COLOR) vcol = sm->get_shader_parameter("tint");
					if (vcol.get_type() == Variant::COLOR) col *= (Color)vcol;
				}
				r_gx.draw_rect_2d(_ctrl_screen_rect(cr), col);
			}
		}
	} else if (TextureRect *tr = Object::cast_to<TextureRect>(p_node)) {
		if (tr->is_visible_in_tree() && tr->get_texture().is_valid()) {
			Glsl2DInfo ginfo = _analyze_glsl_2d(tr->get_material());
			if (ginfo.is_screen_space) {
				_emulate_screen_shader_2d(_ctrl_screen_rect(tr), ginfo, tr->get_material(), r_gx);
			} else {
				uint64_t tkey = _ensure_gx_texture(tr->get_texture(), r_gx);
				if (tkey != 0) {
					Transform2D xf = tr->get_global_transform_with_canvas();
					Vector2 sz = tr->get_size();
					Vector2 p0 = xf.xform(Vector2(0, 0));
					Vector2 p1 = xf.xform(Vector2(sz.x, 0));
					Vector2 p2 = xf.xform(Vector2(sz.x, sz.y));
					Vector2 p3 = xf.xform(Vector2(0, sz.y));
					r_gx.draw_textured_quad_2d(p0, p1, p2, p3, tkey, Rect2(0, 0, 1, 1), tr->get_modulate() * tr->get_self_modulate());
				}
			}
		}
	} else if (Sprite2D *sp = Object::cast_to<Sprite2D>(p_node)) {
		if (sp->is_visible_in_tree()) {
			Glsl2DInfo ginfo = _analyze_glsl_2d(sp->get_material());
			if (!ginfo.is_screen_space) {
				Ref<Texture2D> tex = sp->get_texture();
				Transform2D ct = sp->get_viewport() ? sp->get_viewport()->get_canvas_transform() : Transform2D();
				Vector2 pos = ct.xform(sp->get_global_position());
				Vector2 cam_scale(ct.columns[0].length(), ct.columns[1].length());
				Vector2 sz = (tex.is_valid() ? tex->get_size() * sp->get_global_scale() : Vector2(40, 40)) * cam_scale;
				Rect2 rect = sp->is_centered() ? Rect2(pos - sz * 0.5f, sz) : Rect2(pos, sz);
				uint64_t tkey = _ensure_gx_texture(tex, r_gx);
				if (tkey != 0) {
					r_gx.draw_textured_rect_2d(rect, tkey, Rect2(0, 0, 1, 1), sp->get_modulate() * sp->get_self_modulate());
				}
			}
		}
	} else if (AnimatedSprite2D *asp = Object::cast_to<AnimatedSprite2D>(p_node)) {
		if (asp->is_visible_in_tree() && asp->get_sprite_frames().is_valid()) {
			Ref<SpriteFrames> sf = asp->get_sprite_frames();
			StringName anim = asp->get_animation();
			if (sf->has_animation(anim) && sf->get_frame_count(anim) > 0) {
				Ref<Texture2D> tex = sf->get_frame_texture(anim, asp->get_frame() % sf->get_frame_count(anim));
				if (tex.is_valid()) {
					Vector2 pos = asp->get_global_position();
					Vector2 sz = tex->get_size() * asp->get_global_scale();
					Rect2 rect = asp->is_centered() ? Rect2(pos - sz * 0.5f, sz) : Rect2(pos, sz);
					uint64_t tkey = _ensure_gx_texture(tex, r_gx);
					if (tkey != 0) {
						r_gx.draw_textured_rect_2d(rect, tkey, Rect2(0, 0, 1, 1), asp->get_modulate() * asp->get_self_modulate());
					}
				}
			}
		}
	} else if (CPUParticles2D *cp2 = Object::cast_to<CPUParticles2D>(p_node)) {
		if (cp2->is_visible_in_tree() && cp2->is_emitting()) {
			int amount = MIN(cp2->get_amount(), 48);
			float life = MAX(0.1f, (float)cp2->get_lifetime());
			float t_now = (float)(OS::get_singleton()->get_ticks_msec() * 0.001);
			Vector2 grav = cp2->get_gravity();
			Vector2 dir = cp2->get_direction().normalized();
			float vel = cp2->get_param_min(CPUParticles2D::PARAM_INITIAL_LINEAR_VELOCITY);
			float psz = MAX(3.0f, cp2->get_param_min(CPUParticles2D::PARAM_SCALE) * 8.0f);
			Vector2 base = cp2->get_global_position();
			Color pcol = cp2->get_color() * cp2->get_modulate();
			uint64_t tkey = _ensure_gx_texture(cp2->get_texture(), r_gx);
			for (int i = 0; i < amount; i++) {
				float phase = Math::fmod(t_now + (float)i * (life / (float)amount), life);
				float ang = (float)i * 2.39996f;
				Vector2 v0 = (dir + Vector2(Math::cos(ang), Math::sin(ang)) * 0.35f).normalized() * vel;
				Vector2 pos = base + v0 * phase + 0.5f * grav * phase * phase;
				Color c(pcol.r, pcol.g, pcol.b, pcol.a * (1.0f - phase / life));
				Rect2 r(pos - Vector2(psz * 0.5f, psz * 0.5f), Vector2(psz, psz));
				if (tkey != 0) {
					r_gx.draw_textured_rect_2d(r, tkey, Rect2(0, 0, 1, 1), c);
				} else {
					r_gx.draw_rect_2d(r, c);
				}
			}
		}
	} else if (CheckBox *cb = Object::cast_to<CheckBox>(p_node)) {
		if (cb->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(cb);
			bool hovered = !p_osk_active && p_ir_valid && rect.has_point(p_ir_pos);
			Rect2 box(rect.position + Vector2(2, (rect.size.y - 18.0f) * 0.5f), Vector2(18, 18));
			r_gx.draw_rect_2d(box, hovered ? Color(0.28f, 0.48f, 0.78f, 1.0f) : Color(0.20f, 0.23f, 0.30f, 1.0f));
			if (cb->is_pressed()) {
				r_gx.draw_rect_2d(Rect2(box.position + Vector2(4, 4), Vector2(10, 10)), Color(0.32f, 0.82f, 1.0f, 1.0f));
			}
			_draw_real_font_text(r_gx, cb->get_theme_font(SNAME("font")), cb->get_theme_font_size(SNAME("font_size")), rect.position + Vector2(26, MAX(4.0f, (rect.size.y - 16.0f) * 0.5f)), cb->get_text(), Color(1, 1, 1, 1) * cb->get_modulate());
			if (hovered && p_a_just_pressed && !cb->is_disabled()) {
				cb->set_pressed(!cb->is_pressed());
			}
		}
	} else if (Slider *sl = Object::cast_to<Slider>(p_node)) {
		if (sl->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(sl);
			double span = sl->get_max() - sl->get_min();
			float ratio = span > 0.0001 ? CLAMP((float)((sl->get_value() - sl->get_min()) / span), 0.0f, 1.0f) : 0.0f;
			r_gx.draw_rect_2d(Rect2(rect.position.x, rect.position.y + rect.size.y * 0.35f, rect.size.x, rect.size.y * 0.3f), Color(0.18f, 0.20f, 0.26f, 0.95f));
			r_gx.draw_rect_2d(Rect2(rect.position.x, rect.position.y + rect.size.y * 0.35f, rect.size.x * ratio, rect.size.y * 0.3f), Color(0.25f, 0.68f, 0.96f, 1.0f));
			r_gx.draw_rect_2d(Rect2(rect.position.x + rect.size.x * ratio - 6.0f, rect.position.y, 12.0f, rect.size.y), Color(0.95f, 0.97f, 1.0f, 1.0f));
			if (!p_osk_active && p_ir_valid && rect.has_point(p_ir_pos) && WiiMote::get_singleton() && WiiMote::get_singleton()->is_button_pressed(0, WiiMote::BUTTON_A)) {
				float new_ratio = CLAMP((p_ir_pos.x - rect.position.x) / MAX(1.0f, rect.size.x), 0.0f, 1.0f);
				sl->set_value(sl->get_min() + span * new_ratio);
			}
		}
	} else if (LineEdit *le = Object::cast_to<LineEdit>(p_node)) {
		if (le->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(le);
			bool focused = (g_osk_target_id == le->get_instance_id()) || le->has_focus();
			bool hovered = !p_osk_active && p_ir_valid && rect.has_point(p_ir_pos);
			Color def_border = focused ? Color(0.32f, 0.72f, 1.0f, 1.0f) : (hovered ? Color(0.55f, 0.62f, 0.75f, 1.0f) : Color(0.28f, 0.32f, 0.40f, 0.95f));
			_draw_stylebox_or_default(r_gx, le, focused ? SNAME("focus") : SNAME("normal"), rect, Color(0.10f, 0.12f, 0.16f, 0.95f), def_border, true);
			String raw = le->get_text();
			String disp = raw;
			if (!raw.is_empty() && le->is_secret()) {
				String sc = le->get_secret_character();
				char32_t ch = sc.is_empty() ? '*' : sc[0];
				disp = String::chr(ch).repeat(raw.length());
			}
			bool show_ph = disp.is_empty();
			String txt = show_ph ? le->get_placeholder() : disp;
			if (focused && ((OS::get_singleton()->get_ticks_msec() / 500) % 2 == 0)) {
				txt = (show_ph ? String("") : disp) + "|";
				show_ph = false;
			}
			Color tc = show_ph ? Color(0.55f, 0.58f, 0.65f, 1.0f) : le->get_theme_color(SNAME("font_color"), SNAME("LineEdit"));
			int fsz = MAX(10, le->get_theme_font_size(SNAME("font_size")));
			_draw_real_font_text(r_gx, le->get_theme_font(SNAME("font")), fsz, rect.position + Vector2(6, MAX(4.0f, (rect.size.y - (float)fsz) * 0.5f)), txt, tc * le->get_modulate());
			if (hovered && p_a_just_pressed && le->is_editable()) {
				le->grab_focus();
				g_osk_target_id = le->get_instance_id();
				g_osk_is_multiline = false;
			}
		}
	} else if (TextEdit *te = Object::cast_to<TextEdit>(p_node)) {
		if (te->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(te);
			bool focused = (g_osk_target_id == te->get_instance_id()) || te->has_focus();
			bool hovered = !p_osk_active && p_ir_valid && rect.has_point(p_ir_pos);
			Color def_border = focused ? Color(0.32f, 0.72f, 1.0f, 1.0f) : (hovered ? Color(0.55f, 0.62f, 0.75f, 1.0f) : Color(0.28f, 0.32f, 0.40f, 0.95f));
			_draw_stylebox_or_default(r_gx, te, focused ? SNAME("focus") : SNAME("normal"), rect, Color(0.09f, 0.11f, 0.15f, 0.95f), def_border, true);
			String raw = te->get_text();
			bool show_ph = raw.is_empty();
			String txt = show_ph ? te->get_placeholder() : raw;
			if (focused && ((OS::get_singleton()->get_ticks_msec() / 500) % 2 == 0)) {
				txt = (show_ph ? String("") : raw) + "|";
				show_ph = false;
			}
			Color tc = show_ph ? Color(0.55f, 0.58f, 0.65f, 1.0f) : te->get_theme_color(SNAME("font_color"), SNAME("TextEdit"));
			int fsz = MAX(10, te->get_theme_font_size(SNAME("font_size")));
			_draw_real_font_text(r_gx, te->get_theme_font(SNAME("font")), fsz, rect.position + Vector2(6, 6), txt, tc * te->get_modulate());
			if (hovered && p_a_just_pressed && te->is_editable()) {
				te->grab_focus();
				g_osk_target_id = te->get_instance_id();
				g_osk_is_multiline = true;
			}
		}
	} else if (RichTextLabel *rtl = Object::cast_to<RichTextLabel>(p_node)) {
		if (rtl->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(rtl);
			Color base_fc = rtl->get_theme_color(SNAME("default_color"), SNAME("RichTextLabel")) * rtl->get_modulate();
			Ref<Font> font = rtl->get_theme_font(SNAME("normal_font"));
			int fsz = rtl->get_theme_font_size(SNAME("normal_font_size"));
			if (fsz <= 0) fsz = 16;
			float line_h = (font.is_valid() ? font->get_height(fsz) : (float)fsz) + 2.0f;
			String raw = rtl->is_using_bbcode() ? rtl->get_text() : rtl->get_parsed_text();
			Vector<String> lines = raw.split("\n");
			Color cur_col = base_fc;
			bool centered = false;
			for (int li = 0; li < lines.size(); li++) {
				String line = lines[li];
				// Parse inline [color=...], [/color], [center], [/center] spans
				Vector<String> segs;
				Vector<Color> cols;
				String cur;
				int pos = 0;
				while (pos < line.length()) {
					if (rtl->is_using_bbcode() && line[pos] == '[') {
						int close = line.find("]", pos + 1);
						if (close > pos) {
							if (!cur.is_empty()) {
								segs.push_back(cur);
								cols.push_back(cur_col);
								cur = String();
							}
							String tag = line.substr(pos + 1, close - pos - 1).strip_edges();
							if (tag.begins_with("color=")) {
								cur_col = Color::from_string(tag.substr(6).strip_edges(), base_fc) * rtl->get_modulate();
							} else if (tag == "/color") {
								cur_col = base_fc;
							} else if (tag == "center") {
								centered = true;
							} else if (tag == "/center") {
								centered = false;
							}
							pos = close + 1;
							continue;
						}
					}
					cur += line[pos];
					pos++;
				}
				if (!cur.is_empty()) {
					segs.push_back(cur);
					cols.push_back(cur_col);
				}
				float total_w = 0.0f;
				if (centered && font.is_valid()) {
					for (int si = 0; si < segs.size(); si++) {
						total_w += font->get_string_size(segs[si], HORIZONTAL_ALIGNMENT_LEFT, -1, fsz).x;
					}
				}
				float x = rect.position.x + 2.0f + (centered ? MAX(0.0f, (rect.size.x - total_w) * 0.5f) : 0.0f);
				float y = rect.position.y + 2.0f + li * line_h;
				for (int si = 0; si < segs.size(); si++) {
					_draw_real_font_text(r_gx, font, fsz, Vector2(x, y), segs[si], cols[si]);
					if (font.is_valid()) {
						x += font->get_string_size(segs[si], HORIZONTAL_ALIGNMENT_LEFT, -1, fsz).x;
					} else {
						x += segs[si].length() * (fsz * 0.55f);
					}
				}
			}
		}
	} else if (NinePatchRect *np = Object::cast_to<NinePatchRect>(p_node)) {
		if (np->is_visible_in_tree()) {
			uint64_t tkey = _ensure_gx_texture(np->get_texture(), r_gx);
			r_gx.draw_textured_rect_2d(_ctrl_screen_rect(np), tkey, Rect2(0, 0, 1, 1), np->get_modulate());
		}
	} else if (TextureButton *tbtn = Object::cast_to<TextureButton>(p_node)) {
		if (tbtn->is_visible_in_tree()) {
			// The engine emits "pressed" itself; stop Godot GUI from firing it a second time from the forwarded mouse click.
			if (tbtn->get_mouse_filter() != Control::MOUSE_FILTER_IGNORE) {
				tbtn->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
			}
			Rect2 rect = _ctrl_screen_rect(tbtn);
			bool hovered = !p_osk_active && p_ir_valid && rect.has_point(p_ir_pos);
			Ref<Texture2D> tex = hovered && tbtn->get_texture_hover().is_valid() ? tbtn->get_texture_hover() : tbtn->get_texture_normal();
			uint64_t tkey = _ensure_gx_texture(tex, r_gx);
			Color mod = hovered ? Color(1.1f, 1.1f, 1.1f, 1.0f) * tbtn->get_modulate() : tbtn->get_modulate();
			if (tkey != 0) {
				r_gx.draw_textured_rect_2d(rect, tkey, Rect2(0, 0, 1, 1), mod);
			} else {
				r_gx.draw_rect_2d(rect, Color(0.20f, 0.24f, 0.30f, 0.9f) * mod);
			}
			if (hovered && p_a_just_pressed && !tbtn->is_disabled()) {
				if (_wii_btn_debounce_ok()) {
					tbtn->call_deferred(SNAME("emit_signal"), SNAME("pressed"));
				}
			}
		}
	} else if (TextureProgressBar *tpb = Object::cast_to<TextureProgressBar>(p_node)) {
		if (tpb->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(tpb);
			uint64_t under_key = _ensure_gx_texture(tpb->get_under_texture(), r_gx);
			if (under_key != 0) {
				r_gx.draw_textured_rect_2d(rect, under_key, Rect2(0, 0, 1, 1), tpb->get_tint_under() * tpb->get_modulate());
			}
			double span = tpb->get_max() - tpb->get_min();
			float ratio = span > 0.0001 ? CLAMP((float)((tpb->get_value() - tpb->get_min()) / span), 0.0f, 1.0f) : 0.0f;
			uint64_t prog_key = _ensure_gx_texture(tpb->get_progress_texture(), r_gx);
			Rect2 fill_rect(rect.position, Vector2(rect.size.x * ratio, rect.size.y));
			if (prog_key != 0) {
				r_gx.draw_textured_rect_2d(fill_rect, prog_key, Rect2(0, 0, ratio, 1), tpb->get_tint_progress() * tpb->get_modulate());
			} else {
				r_gx.draw_rect_2d(fill_rect, tpb->get_tint_progress() * tpb->get_modulate());
			}
		}
	} else if (Polygon2D *poly = Object::cast_to<Polygon2D>(p_node)) {
		if (poly->is_visible_in_tree()) {
			PackedVector2Array pts = poly->get_polygon();
			if (pts.size() >= 3) {
				Vector<int> idx = Geometry2D::triangulate_polygon(pts);
				if (idx.size() >= 3) {
					Transform2D ct = poly->get_viewport() ? poly->get_viewport()->get_canvas_transform() : Transform2D();
					Transform2D xf = ct * poly->get_global_transform();
					Vector<Vector2> tris;
					tris.resize(idx.size());
					for (int i = 0; i < idx.size(); i++) {
						tris.write[i] = xf.xform(pts[idx[i]]);
					}
					r_gx.draw_triangles_2d(tris, poly->get_color() * poly->get_modulate());
				}
			}
		}
	} else if (Line2D *ln = Object::cast_to<Line2D>(p_node)) {
		if (ln->is_visible_in_tree()) {
			PackedVector2Array pts = ln->get_points();
			float w = MAX(2.0f, ln->get_width());
			Vector2 base = ln->get_global_position();
			Color c = ln->get_default_color() * ln->get_modulate();
			for (int i = 0; i + 1 < pts.size(); i++) {
				Vector2 a = base + pts[i];
				Vector2 b = base + pts[i + 1];
				Vector2 mn(MIN(a.x, b.x), MIN(a.y, b.y));
				Vector2 sz(MAX(w, Math::abs(b.x - a.x)), MAX(w, Math::abs(b.y - a.y)));
				r_gx.draw_rect_2d(Rect2(mn, sz), c);
			}
		}
	} else if (Button *btn = Object::cast_to<Button>(p_node)) {
		if (btn->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(btn);
			bool hovered = !p_osk_active && p_ir_valid && rect.has_point(p_ir_pos);
			Color def_bg = hovered ? Color(0.24f, 0.44f, 0.72f, 0.95f) : Color(0.16f, 0.19f, 0.25f, 0.92f);
			_draw_stylebox_or_default(r_gx, btn, hovered ? SNAME("hover") : SNAME("normal"), rect, def_bg, Color(0.32f, 0.36f, 0.45f, 0.9f), true);
			Color fc = btn->get_theme_color(SNAME("font_color"), SNAME("Button")) * btn->get_modulate();
			if (btn->is_disabled()) {
				fc.a *= 0.5f;
			}
			int fsz = MAX(10, btn->get_theme_font_size(SNAME("font_size")));
			Ref<Font> fnt = btn->get_theme_font(SNAME("font"));
			float tw = _measure_real_font_width(fnt, fsz, btn->get_text());
			float tx = rect.position.x + MAX(8.0f, (rect.size.x - tw) * 0.5f);
			_draw_real_font_text(r_gx, fnt, fsz, Vector2(tx, rect.position.y + MAX(4.0f, (rect.size.y - (float)fsz) * 0.5f)), btn->get_text(), fc);
			if (hovered && p_a_just_pressed && !btn->is_disabled()) {
				if (_wii_btn_debounce_ok()) {
					btn->call_deferred(SNAME("emit_signal"), SNAME("pressed"));
				}
			}
		}
	} else if (Label *lbl = Object::cast_to<Label>(p_node)) {
		if (lbl->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(lbl);
			float sc = CLAMP(lbl->get_screen_transform().columns[1].length(), 0.45f, 2.0f);
			int fsz = MAX(10, (int)Math::round((float)lbl->get_theme_font_size(SNAME("font_size")) * sc));
			Color fc = lbl->get_theme_color(SNAME("font_color"), SNAME("Label")) * lbl->get_modulate();
			Ref<Font> fnt = lbl->get_theme_font(SNAME("font"));
			float tx = rect.position.x + 2.0f;
			float ty = rect.position.y + 2.0f;
			HorizontalAlignment ha = lbl->get_horizontal_alignment();
			if (ha == HORIZONTAL_ALIGNMENT_CENTER || ha == HORIZONTAL_ALIGNMENT_RIGHT) {
				float tw = _measure_real_font_width(fnt, fsz, lbl->get_text());
				if (ha == HORIZONTAL_ALIGNMENT_CENTER) {
					tx = rect.position.x + MAX(0.0f, (rect.size.x - tw) * 0.5f);
				} else {
					tx = rect.position.x + MAX(0.0f, rect.size.x - tw - 2.0f);
				}
			}
			VerticalAlignment va = lbl->get_vertical_alignment();
			if (va == VERTICAL_ALIGNMENT_CENTER) {
				ty = rect.position.y + MAX(0.0f, (rect.size.y - (float)fsz) * 0.5f);
			} else if (va == VERTICAL_ALIGNMENT_BOTTOM) {
				ty = rect.position.y + MAX(0.0f, rect.size.y - (float)fsz - 2.0f);
			}
			_draw_real_font_text(r_gx, fnt, fsz, Vector2(tx, ty), lbl->get_text(), fc);
		}
	} else if (ProgressBar *pb = Object::cast_to<ProgressBar>(p_node)) {
		if (pb->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(pb);
			_draw_stylebox_or_default(r_gx, pb, SNAME("background"), rect, Color(0.12f, 0.14f, 0.18f, 0.9f), Color(0.28f, 0.32f, 0.40f, 0.9f), false);
			double span = pb->get_max() - pb->get_min();
			float ratio = span > 0.0001 ? CLAMP((float)((pb->get_value() - pb->get_min()) / span), 0.0f, 1.0f) : 0.0f;
			if (ratio > 0.001f) {
				_draw_stylebox_or_default(r_gx, pb, SNAME("fill"), Rect2(rect.position, Vector2(rect.size.x * ratio, rect.size.y)), Color(0.22f, 0.68f, 0.96f, 1.0f), Color(0, 0, 0, 0), false);
			}
		}
	} else if (Panel *pnl = Object::cast_to<Panel>(p_node)) {
		if (pnl->is_visible_in_tree()) {
			_draw_stylebox_or_default(r_gx, pnl, SNAME("panel"), _ctrl_screen_rect(pnl), Color(0.16f, 0.18f, 0.22f, 0.85f), Color(0.30f, 0.34f, 0.42f, 0.85f), false);
		}
	} else if (PanelContainer *pc = Object::cast_to<PanelContainer>(p_node)) {
		if (pc->is_visible_in_tree()) {
			_draw_stylebox_or_default(r_gx, pc, SNAME("panel"), _ctrl_screen_rect(pc), Color(0.16f, 0.18f, 0.22f, 0.85f), Color(0.30f, 0.34f, 0.42f, 0.85f), false);
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_render_live_2d(p_node->get_child(i), r_gx, p_ir_valid, p_ir_pos, p_a_just_pressed, p_osk_active);
	}
}

static void _render_wii_osk(GXRendererWii &r_gx, bool p_ir_valid, const Vector2 &p_ir_pos, bool p_a_just_pressed, bool p_b_just_pressed) {
	if (g_osk_target_id.is_null()) {
		return;
	}
	Object *obj = ObjectDB::get_instance(g_osk_target_id);
	LineEdit *le = Object::cast_to<LineEdit>(obj);
	TextEdit *te = Object::cast_to<TextEdit>(obj);
	if (!le && !te) {
		g_osk_target_id = ObjectID();
		return;
	}

	auto get_str = [&]() -> String { return le ? le->get_text() : te->get_text(); };
	auto set_str = [&](const String &s) {
		if (le) {
			le->set_text(s);
			le->emit_signal("text_changed", s);
		} else {
			te->set_text(s);
			te->emit_signal("text_changed");
		}
	};

	if (p_b_just_pressed) {
		String s = get_str();
		if (!s.is_empty()) {
			set_str(s.substr(0, s.length() - 1));
		}
	}

	Rect2 panel(40, 276, 560, 194);
	r_gx.draw_rect_2d(panel, Color(0.06f, 0.08f, 0.13f, 0.94f));
	r_gx.draw_rect_outline_2d(panel, Color(0.30f, 0.65f, 0.95f, 0.95f), 2.0f);

	static const char *rows[4] = {
		"1234567890",
		"QWERTYUIOP",
		"ASDFGHJKL.",
		"ZXCVBNM,-!"
	};

	for (int r = 0; r < 4; r++) {
		const char *row = rows[r];
		float y = 286.0f + r * 36.0f;
		for (int c = 0; c < 10; c++) {
			Rect2 kr(52.0f + c * 54.0f, y, 48.0f, 30.0f);
			bool hov = p_ir_valid && kr.has_point(p_ir_pos);
			r_gx.draw_rect_2d(kr, hov ? Color(0.24f, 0.54f, 0.88f, 0.98f) : Color(0.15f, 0.18f, 0.26f, 0.95f));
			char ch = row[c];
			if (!g_osk_shift && ch >= 'A' && ch <= 'Z') {
				ch = ch - 'A' + 'a';
			}
			r_gx.draw_text_2d(kr.position + Vector2(18, 8), String::chr(ch), 2.0f, Color(1, 1, 1, 1));
			if (hov && p_a_just_pressed) {
				set_str(get_str() + String::chr(ch));
			}
		}
	}

	// Bottom action row: SHIFT | SPACE | DEL | ENTER | DONE
	struct ActKey { Rect2 r; const char *lbl; int id; };
	ActKey acts[5] = {
		{ Rect2(52, 430, 86, 30), g_osk_shift ? "CAPS*" : "CAPS", 0 },
		{ Rect2(146, 430, 170, 30), "SPACE", 1 },
		{ Rect2(324, 430, 80, 30), "DEL", 2 },
		{ Rect2(412, 430, 86, 30), g_osk_is_multiline ? "NEWLN" : "ENTER", 3 },
		{ Rect2(506, 430, 82, 30), "DONE", 4 },
	};
	for (int i = 0; i < 5; i++) {
		bool hov = p_ir_valid && acts[i].r.has_point(p_ir_pos);
		Color bg = (i == 4) ? (hov ? Color(0.20f, 0.72f, 0.42f, 1.0f) : Color(0.14f, 0.48f, 0.30f, 0.95f)) : (hov ? Color(0.24f, 0.54f, 0.88f, 0.98f) : Color(0.18f, 0.22f, 0.30f, 0.95f));
		r_gx.draw_rect_2d(acts[i].r, bg);
		r_gx.draw_text_2d(acts[i].r.position + Vector2(10, 9), acts[i].lbl, 1.6f, Color(1, 1, 1, 1));
		if (hov && p_a_just_pressed) {
			if (acts[i].id == 0) {
				g_osk_shift = !g_osk_shift;
			} else if (acts[i].id == 1) {
				set_str(get_str() + " ");
			} else if (acts[i].id == 2) {
				String s = get_str();
				if (!s.is_empty()) set_str(s.substr(0, s.length() - 1));
			} else if (acts[i].id == 3) {
				if (g_osk_is_multiline) {
					set_str(get_str() + "\n");
				} else if (le) {
					le->emit_signal("text_submitted", le->get_text());
					g_osk_target_id = ObjectID();
				}
			} else if (acts[i].id == 4) {
				g_osk_target_id = ObjectID();
			}
		}
	}
}

} // namespace

DisplayServer *DisplayServerWii::create_func(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Point2i *p_position, const Size2i &p_resolution, int p_screen, DisplayServerEnums::Context p_context, int64_t p_parent_window, Error &r_error) {
	return memnew(DisplayServerWii(p_rendering_driver, p_mode, p_vsync_mode, p_flags, p_resolution, r_error));
}

Vector<String> DisplayServerWii::get_rendering_drivers_func() {
	Vector<String> drivers;
	drivers.push_back("wii_gx");
	return drivers;
}

void DisplayServerWii::register_wii_driver() {
	register_create_function("wii", create_func, get_rendering_drivers_func);
}

bool DisplayServerWii::has_feature(DisplayServerEnums::Feature p_feature) const {
	switch (p_feature) {
		case DisplayServerEnums::FEATURE_SWAP_BUFFERS:
			return true;
		default:
			return false;
	}
}

Vector<DisplayServerEnums::WindowID> DisplayServerWii::get_window_list() const {
	Vector<DisplayServerEnums::WindowID> list;
	list.push_back(DisplayServerEnums::MAIN_WINDOW_ID);
	return list;
}

void DisplayServerWii::process_events() {
	// WiiMote::poll() is called once per frame in OS_Wii::run(); don't double-poll WPAD_ScanPads() here.
}

void DisplayServerWii::swap_buffers() {
	static bool s_cfg_applied = false;
	if (!s_cfg_applied && WiiMote::get_singleton()) {
		s_cfg_applied = true;
		String cfg_text;
		if (g_embedded_cfg_ptr && g_embedded_cfg_len > 0) {
			cfg_text = String::utf8(g_embedded_cfg_ptr, (int)g_embedded_cfg_len);
		} else {
			const char *cfg_paths[] = { "res://wii_config.ini", "wii_config.ini", "sd:/apps/wiidot/wii_config.ini" };
			for (int i = 0; i < 3; i++) {
				Ref<FileAccess> f = FileAccess::open(cfg_paths[i], FileAccess::READ);
				if (f.is_valid()) {
					cfg_text = f->get_as_text();
					break;
				}
			}
		}
		if (!cfg_text.is_empty()) {
			Vector<String> lines = cfg_text.split("\n");
			for (int i = 0; i < lines.size(); i++) {
				String line = lines[i].strip_edges();
				int eq = line.find("=");
				if (eq > 0) {
					String k = line.substr(0, eq).strip_edges();
					String v = line.substr(eq + 1).strip_edges();
					if (k == "enable_ir_pointer") {
						WiiMote::get_singleton()->set_ir_cursor_visible(v == "true" || v == "1");
					} else if (k == "widescreen_16_9") {
						bool ws = (v == "true" || v == "1");
						WiiMote::get_singleton()->set_widescreen(ws);
						gx_renderer.set_widescreen(ws);
						screen_size = ws ? Size2i(854, 480) : Size2i(640, 480);
					} else if (k == "quality_preset") {
						gx_renderer.set_quality_preset((GXRendererWii::QualityPreset)CLAMP(v.to_int(), 0, 2));
					}
				}
			}
		}
	}

	SceneTree *tree = SceneTree::get_singleton();
	if (tree && tree->get_root()) {
		Window *root = tree->get_root();
		Size2i target_size = screen_size;
		bool portrait_mode = false;
		if (ProjectSettings::get_singleton()) {
			int pw = (int)ProjectSettings::get_singleton()->get_setting("display/window/size/viewport_width", 0);
			int ph = (int)ProjectSettings::get_singleton()->get_setting("display/window/size/viewport_height", 0);
			if (pw > 0 && ph > pw) {
				target_size = Size2i(pw, ph);
				portrait_mode = true;
			}
		}
		gx_renderer.set_2d_logical_size(portrait_mode ? target_size.x : 0, portrait_mode ? target_size.y : 0);
		if (root->get_size() != target_size) {
			root->set_size(target_size);
		}

		static uint32_t env_frame_counter = 0;
		if ((env_frame_counter++ & 3) == 0) {
			Vector<GXRendererWii::LightInfo> lights;
			bool found_env = false;
			_collect_lights_and_env(root, lights, gx_renderer, found_env);
			if (!found_env) {
				GXRendererWii::SkyState no_sky;
				gx_renderer.set_sky(no_sky);
			}
			gx_renderer.set_lights(lights);
		}

		Camera3D *cam = root->get_camera_3d();
		if (!cam) {
			Color clear = ProjectSettings::get_singleton()
					? Color(ProjectSettings::get_singleton()->get_setting("rendering/environment/defaults/default_clear_color", Color(0.3f, 0.3f, 0.3f, 1.0f)))
					: Color(0.3f, 0.3f, 0.3f, 1.0f);
			gx_renderer.set_clear_color(clear);
		}
		if (cam) {
			Transform3D cam_xform = cam->get_global_transform();
			float fov = cam->get_fov();
			float near_p = cam->get_near();
			float far_p = cam->get_far();
			bool is_ortho = (cam->get_projection() == Camera3D::PROJECTION_ORTHOGONAL);
			float ortho_sz = cam->get_size();
			bool keep_w = (cam->get_keep_aspect_mode() == Camera3D::KEEP_WIDTH);

g_render_frame++;
g_bakes_this_frame = 0;
g_tex_uploads_this_frame = 0;
g_stream_usec_this_frame = 0;
// avoid mallinfo lag spikes
if (g_render_frame == 1u || (g_render_frame & 63u) == 0u) {
#ifdef WII_ENABLED
uintptr_t a2hi = (uintptr_t)SYS_GetArena2Hi(), a2lo = (uintptr_t)SYS_GetArena2Lo();
int64_t a2free = (a2hi > a2lo) ? (int64_t)(a2hi - a2lo) : 0;
if (a2free >= 2 * 1024 * 1024) {
g_free2_bytes = a2free;
} else if ((g_render_frame & 255u) == 0u) {
if (WiiMote *wm_m = WiiMote::get_singleton()) {
g_free2_bytes = wm_m->get_free_mem2_bytes();
}
}
g_low_mem2 = (g_free2_bytes < 8 * 1024 * 1024);
#endif
if (g_free2_bytes < 5 * 1024 * 1024) {
if (!g_mesh_cache.is_empty()) g_mesh_cache.clear();
if (!g_skin_cache.is_empty()) { g_skin_cache.clear(); g_skin_bone_map.clear(); }
if (!g_csg_cache.is_empty()) g_csg_cache.clear();
}
}
if ((g_render_frame & 15u) == 0u) {
size_t budget = 7168u * 1024u;
if (g_idx_gpu_bytes > budget) {
_evict_idx_budget(6656u * 1024u, 600u, 30u);
}
uint64_t drop[64]; int dn = 0;
for (auto it = g_mm_cache.begin(); it != g_mm_cache.end() && dn < 64; ++it) {
if ((g_render_frame - it->value.last_used) > (g_low_mem2 ? 60u : 180u)) drop[dn++] = it->key;
}
for (int i = 0; i < dn; i++) g_mm_cache.erase(drop[i]);
}
if (g_mesh_cache.size() > 128) g_mesh_cache.clear();
if (g_skin_cache.size() > 64) { g_skin_cache.clear(); g_skin_bone_map.clear(); }
if (g_csg_cache.size() > 128) g_csg_cache.clear();
if (g_roughness_cache.size() > 128) g_roughness_cache.clear();
if (g_failed_textures.size() > 128) g_failed_textures.clear();
if (g_particle_start_time.size() > 128) g_particle_start_time.clear();
bool shadow_pass = false;
			const Vector<GXRendererWii::LightInfo> &lights = gx_renderer.get_lights();
			for (int i = 0; i < lights.size(); i++) {
				if (!gx_renderer.is_performance_preset() && lights[i].type == GXRendererWii::LIGHT_DIRECTIONAL && lights[i].shadow_enabled) {
					shadow_pass = true;
					break;
				}
			}
			const Vector<Plane> frustum = cam->get_frustum();
			static LocalVector<DrawItem3D> opaque_items;
			static LocalVector<DrawItem3D> transp_items;
			opaque_items.clear();
			transp_items.clear();
			_collect_3d_items(root, gx_renderer, cam_xform, frustum, shadow_pass, opaque_items, transp_items);

			// Realtime Shadow Pass (if main DirectionalLight3D has shadow_enabled)
			bool has_shadow_light = false;
			Vector3 shadow_dir(0.0f, -1.0f, 0.0f);
			const Vector<GXRendererWii::LightInfo> &fl = gx_renderer.get_lights();
			for (int li = 0; li < fl.size(); li++) {
				if (shadow_pass && fl[li].type == GXRendererWii::LIGHT_DIRECTIONAL && fl[li].shadow_enabled) {
					has_shadow_light = true;
					shadow_dir = fl[li].direction;
					break;
				}
			}
			if (has_shadow_light && !opaque_items.is_empty()) {
				gx_renderer.begin_shadow_pass(cam_xform, shadow_dir, 16.0f);
				for (int i = 0; i < opaque_items.size(); i++) {
					const DrawItem3D &it = opaque_items[i];
					if (!it.cast_shadow) continue;
					if (it.gpu_mesh) { gx_renderer.draw_gpu_shadow_caster_3d(it.xform, *it.gpu_mesh); } else if (!it.skinned_pos.is_empty()) { if (it.is_compact && it.compact_idx16) gx_renderer.draw_shadow_caster_indexed16_3d(it.xform, it.skinned_pos, it.compact_idx16); else gx_renderer.draw_shadow_caster_indexed_3d(it.xform, it.skinned_pos, it.skinned_indices);
					} else {
						gx_renderer.draw_shadow_caster_3d(it.xform, it.verts_ptr ? *it.verts_ptr : it.owned_verts);
					}
				}
				gx_renderer.end_shadow_pass();
			} else {
				gx_renderer.clear_shadow_state();
			}

			gx_renderer.begin_3d(cam_xform, fov, near_p, far_p, is_ortho, ortho_sz, keep_w);

			// sort by texture/mesh/depth for GX cache and early-z
			if (opaque_items.size() > 1) {
				opaque_items.sort_custom<OpaqueStateSort>();
			}
			for (uint32_t i = 0; i < opaque_items.size(); i++) {
				const DrawItem3D &it = opaque_items[i];
				if (it.gpu_mesh) { gx_renderer.draw_gpu_mesh_3d(it.xform, *it.gpu_mesh, it.mat); } else if (!it.skinned_pos.is_empty()) { if (it.is_compact) gx_renderer.draw_indexed_mesh_compact_3d(it.xform, it.skinned_pos, it.compact_norm, it.skinned_uvs, it.compact_idx16, it.skinned_indices, it.mat); else gx_renderer.draw_indexed_mesh_3d(it.xform, it.skinned_pos, it.skinned_norm, it.skinned_uvs, it.skinned_indices, it.mat);
				} else {
					gx_renderer.draw_mesh_3d(it.xform, it.verts_ptr ? *it.verts_ptr : it.owned_verts, it.mat);
				}
			}

			gx_renderer.draw_skybox();

			// Back-to-front sort for transparent objects
			transp_items.sort_custom<TransparentDistanceSort>();
			for (int i = 0; i < transp_items.size(); i++) {
				const DrawItem3D &it = transp_items[i];
				if (it.gpu_mesh) { gx_renderer.draw_gpu_mesh_3d(it.xform, *it.gpu_mesh, it.mat); } else if (!it.skinned_pos.is_empty()) { if (it.is_compact) gx_renderer.draw_indexed_mesh_compact_3d(it.xform, it.skinned_pos, it.compact_norm, it.skinned_uvs, it.compact_idx16, it.skinned_indices, it.mat); else gx_renderer.draw_indexed_mesh_3d(it.xform, it.skinned_pos, it.skinned_norm, it.skinned_uvs, it.skinned_indices, it.mat);
				} else {
					gx_renderer.draw_mesh_3d(it.xform, it.verts_ptr ? *it.verts_ptr : it.owned_verts, it.mat);
				}
			}

			gx_renderer.end_3d();
		}

		gx_renderer.begin_2d();
		WiiMote *wm = WiiMote::get_singleton();
		bool ir_valid = wm && wm->is_ir_valid(0);
		Vector2 ir_pos = ir_valid ? wm->get_smoothed_ir_position(0) : Vector2();
		if (ir_valid && portrait_mode) {
			float disp_w = (float)screen_size.x;
			float disp_h = (float)screen_size.y;
			float disp_aspect = disp_w / disp_h;
			float port_aspect = (float)target_size.x / (float)target_size.y;
			float frac = CLAMP(port_aspect / disp_aspect, 0.1f, 1.0f);
			float vp_w = disp_w * frac;
			float vp_x = (disp_w - vp_w) * 0.5f;
			ir_pos.x = ((ir_pos.x - vp_x) / vp_w) * (float)target_size.x;
			ir_pos.y = (ir_pos.y / disp_h) * (float)target_size.y;
		}
		bool a_pressed = wm && (wm->is_button_just_pressed(0, WiiMote::BUTTON_A) || wm->is_gc_button_just_pressed(0, WiiMote::GC_A));
		bool b_pressed = wm && (wm->is_button_just_pressed(0, WiiMote::BUTTON_B) || wm->is_gc_button_just_pressed(0, WiiMote::GC_B));
		bool osk_active = g_osk_target_id.is_valid();
		_render_label3d_items(cam, gx_renderer);
		_render_live_2d(root, gx_renderer, ir_valid, ir_pos, a_pressed, osk_active);
		if (osk_active) {
			_render_wii_osk(gx_renderer, ir_valid, ir_pos, a_pressed, b_pressed);
		}

		if (wm && wm->is_debug_overlay_visible()) {
			int fps = Engine::get_singleton() ? (int)Engine::get_singleton()->get_frames_per_second() : 0;
			static uint32_t s_hp = 0; static int64_t mem1_kb = 0; static double mem2_mb = 0.0;
			if ((s_hp++ % 60) == 0) { mem1_kb = wm->get_free_mem1_bytes() / 1024; int64_t f2 = g_free2_bytes;
#ifdef WII_ENABLED
if ((s_hp % 60) == 1) {
size_t idx_b = 0;
for (auto it = g_indexed_mesh_cache.begin(); it != g_indexed_mesh_cache.end(); ++it) {
idx_b += it->value.has_gpu ? (size_t)it->value.gpu.gpu_bytes : ((size_t)it->value.pos.size() * 12 + (size_t)it->value.norm_s8.size() + (size_t)it->value.uvs.size() * 8 + (size_t)it->value.idx16.size() * 2 + (size_t)it->value.indices.size() * 4);
}
SYS_Report("[WII-MEM] f=%u free2=%.2fMB objs=%d idx=%u(%.2fMB) mm=%u mesh=%u skin=%u csg=%u maxfps=%d\n",
g_render_frame, (double)f2 / 1048576.0, ObjectDB::get_object_count(),
(unsigned)g_indexed_mesh_cache.size(), (double)idx_b / 1048576.0,
(unsigned)g_mm_cache.size(), (unsigned)g_mesh_cache.size(), (unsigned)g_skin_cache.size(), (unsigned)g_csg_cache.size(), Engine::get_singleton() ? Engine::get_singleton()->get_max_fps() : -1);
}
#endif
				g_low_mem2 = (f2 < 8 * 1024 * 1024); mem2_mb = (double)f2 / (1024.0 * 1024.0); }
			String line1 = "MODERN TEV | FPS: " + itos(fps) + (wm->is_widescreen() ? " | 16:9" : " | 4:3");
			String line2 = "HEAP: " + String::num(mem2_mb, 1) + " MB  A1: " + itos(mem1_kb) + "K";
			gx_renderer.draw_rect_2d(Rect2(10, 10, 320, 44), Color(0.05f, 0.08f, 0.14f, 0.82f));
			gx_renderer.draw_text_2d(Vector2(18, 16), line1, 1.5f, Color(0.35f, 0.85f, 1.0f, 1.0f));
			gx_renderer.draw_text_2d(Vector2(18, 34), line2, 1.5f, Color(0.92f, 0.95f, 1.0f, 1.0f));
		}

		if (ir_valid && wm && wm->is_ir_cursor_visible()) {
			float sz = wm->get_ir_cursor_size();
			Color cc = wm->get_ir_cursor_color();
			Ref<Texture2D> cursor_tex = Object::cast_to<Texture2D>(wm->get_ir_cursor_texture().ptr());
			uint64_t tkey = cursor_tex.is_valid() ? _ensure_gx_texture(cursor_tex, gx_renderer) : 0;
			if (tkey != 0) {
				float scale = MAX(0.1f, sz / 12.0f);
				Vector2 draw_sz = cursor_tex->get_size() * scale;
				Vector2 hotspot = wm->get_ir_cursor_hotspot() * scale;
				gx_renderer.draw_textured_rect_2d(Rect2(ir_pos - hotspot, draw_sz), tkey, Rect2(0, 0, 1, 1), cc);
			} else {
				float th = MAX(2.0f, sz * 0.2f);
				gx_renderer.draw_rect_2d(Rect2(ir_pos.x - sz, ir_pos.y - th * 0.5f, sz * 2.0f, th), cc);
				gx_renderer.draw_rect_2d(Rect2(ir_pos.x - th * 0.5f, ir_pos.y - sz, th, sz * 2.0f), cc);
			}
		}
		gx_renderer.end_2d();
	}

	gx_renderer.end_frame();
	gx_renderer.begin_frame();
}

DisplayServerWii::DisplayServerWii(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Size2i &p_resolution, Error &r_error) {
	RasterizerDummy::make_current();

	GXRendererWii::Config cfg;
	cfg.width = p_resolution.width > 0 ? p_resolution.width : 640;
	cfg.height = p_resolution.height > 0 ? p_resolution.height : 480;
	cfg.enable_3d = true;
	cfg.enable_2d = true;
	cfg.enable_fog = false;
	cfg.preset = GXRendererWii::QUALITY_PERFORMANCE;

	if (!gx_renderer.initialize(cfg)) {
		r_error = ERR_CANT_CREATE;
		return;
	}

	if (ProjectSettings::get_singleton()) {
		Color clear = ProjectSettings::get_singleton()->get_setting("rendering/environment/defaults/default_clear_color", Color(0.3f, 0.3f, 0.3f, 1.0f));
		gx_renderer.set_clear_color(clear);
	}

	bool ws = gx_renderer.get_config().widescreen_16_9;
	screen_size = ws ? Size2i(854, 480) : Size2i(640, 480);
#ifdef WII_ENABLED
	g_oom_gx_renderer = &gx_renderer;
	godot_wii_set_oom_purge_callback(_wii_emergency_oom_purge);
#endif
	gx_renderer.begin_frame();
	r_error = OK;
}

DisplayServerWii::~DisplayServerWii() {
#ifdef WII_ENABLED
	godot_wii_set_oom_purge_callback(nullptr);
	g_oom_gx_renderer = nullptr;
#endif
	g_mesh_cache.clear();
	g_mm_cache.clear();
	GXRendererWii::sync_gpu();
	for (auto it = g_indexed_mesh_cache.begin(); it != g_indexed_mesh_cache.end(); ++it) { if (it->value.has_gpu) GXRendererWii::free_gpu_mesh(it->value.gpu); }
	g_indexed_mesh_cache.clear();
	g_idx_gpu_bytes = 0;
	g_skin_cache.clear();
	g_failed_textures.clear();
	gx_renderer.shutdown();
}
