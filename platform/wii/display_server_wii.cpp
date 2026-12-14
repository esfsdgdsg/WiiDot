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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/geometry_2d.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "scene/2d/animated_sprite_2d.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/2d/line_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/cpu_particles_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/multimesh_instance_3d.h"
#include "scene/3d/sprite_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/nine_patch_rect.h"
#include "scene/gui/panel.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/slider.h"
#include "scene/gui/texture_button.h"
#include "scene/gui/texture_progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/environment.h"
#include "scene/resources/font.h"
#include "scene/resources/material.h"
#include "servers/text/text_server.h"
#include "scene/resources/mesh.h"
#include "scene/resources/sky.h"
#include "scene/resources/3d/sky_material.h"
#include "servers/rendering/dummy/rasterizer_dummy.h"

namespace {

static HashMap<uint64_t, Vector<GXRendererWii::Vertex3D>> g_mesh_cache;

static uint64_t _ensure_gx_texture(const Ref<Texture2D> &p_tex, GXRendererWii &r_gx) {
	if (p_tex.is_null()) {
		return 0;
	}
	uint64_t key = (uint64_t)p_tex->get_instance_id();
	if (!r_gx.has_texture(key)) {
		Ref<Image> img = p_tex->get_image();
		if (img.is_valid() && !img->is_empty()) {
			r_gx.upload_texture(key, img);
		}
	}
	return r_gx.has_texture(key) ? key : 0;
}

static const Vector<GXRendererWii::Vertex3D> *_get_surface_tris(const Ref<Mesh> &p_mesh, int p_surface) {
	uint64_t cache_key = ((uint64_t)p_mesh->get_instance_id() << 8) | (uint64_t)(p_surface & 0xFF);
	if (g_mesh_cache.has(cache_key)) {
		return &g_mesh_cache[cache_key];
	}

	Array arrays = p_mesh->surface_get_arrays(p_surface);
	if (arrays.size() <= Mesh::ARRAY_VERTEX) {
		return nullptr;
	}
	PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
	if (verts.is_empty()) {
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
		v.color = idx < cols.size() ? cols[idx] : Color(1, 1, 1, 1);
		out.push_back(v);
	};

	if (!indices.is_empty()) {
		int max_idx = MIN((int)indices.size(), 12000);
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
		int max_v = MIN((int)verts.size(), 12000);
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

static void _collect_lights_and_env(Node *p_node, Vector<GXRendererWii::LightInfo> &r_lights, GXRendererWii &r_gx) {
	if (!p_node) return;

	if (WorldEnvironment *we = Object::cast_to<WorldEnvironment>(p_node)) {
		Ref<Environment> env = we->get_environment();
		if (env.is_valid()) {
			if (env->get_background() == Environment::BG_COLOR) {
				r_gx.set_clear_color(env->get_bg_color());
			} else if (env->get_background() == Environment::BG_SKY && env->get_sky().is_valid()) {
				Ref<Material> sm = env->get_sky()->get_material();
				if (ProceduralSkyMaterial *psm = Object::cast_to<ProceduralSkyMaterial>(sm.ptr())) {
					r_gx.set_clear_color(psm->get_sky_top_color().lerp(psm->get_sky_horizon_color(), 0.5f));
				}
			}
			Color amb;
			if (env->get_ambient_source() == Environment::AMBIENT_SOURCE_COLOR) {
				amb = env->get_ambient_light_color() * env->get_ambient_light_energy();
			} else if (env->get_ambient_source() == Environment::AMBIENT_SOURCE_DISABLED) {
				amb = Color(0.05f, 0.05f, 0.05f, 1.0f);
			} else {
				// AMBIENT_SOURCE_BG / AMBIENT_SOURCE_SKY (Godot default): use bright neutral/sky ambient
				amb = Color(0.45f, 0.45f, 0.45f, 1.0f) * MAX(0.3f, env->get_ambient_light_energy());
			}
			r_gx.set_ambient_color(Color(CLAMP(amb.r, 0.05f, 1.0f), CLAMP(amb.g, 0.05f, 1.0f), CLAMP(amb.b, 0.05f, 1.0f), 1.0f));
			r_gx.set_fog(env->is_fog_enabled(), 12.0f, 65.0f, env->get_fog_light_color());
		}
	} else if (r_lights.size() < 4) {
		if (DirectionalLight3D *dl = Object::cast_to<DirectionalLight3D>(p_node)) {
			if (dl->is_visible_in_tree()) {
				GXRendererWii::LightInfo li;
				li.type = GXRendererWii::LIGHT_DIRECTIONAL;
				li.direction = -dl->get_global_transform().basis.get_column(2).normalized();
				li.color = dl->get_color();
				li.energy = dl->get_param(Light3D::PARAM_ENERGY);
				r_lights.push_back(li);
			}
		} else if (SpotLight3D *sl = Object::cast_to<SpotLight3D>(p_node)) {
			if (sl->is_visible_in_tree()) {
				GXRendererWii::LightInfo li;
				li.type = GXRendererWii::LIGHT_SPOT;
				li.position = sl->get_global_transform().origin;
				li.direction = -sl->get_global_transform().basis.get_column(2).normalized();
				li.color = sl->get_color();
				li.energy = sl->get_param(Light3D::PARAM_ENERGY);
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
				li.range = ol->get_param(Light3D::PARAM_RANGE);
				r_lights.push_back(li);
			}
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_lights_and_env(p_node->get_child(i), r_lights, r_gx);
	}
}

static void _render_live_3d(Node *p_node, GXRendererWii &r_gx) {
	if (!p_node) return;
	if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
		if (mi->is_visible_in_tree()) {
			Ref<Mesh> mesh = mi->get_mesh();
			if (mesh.is_valid()) {
				Transform3D xform = mi->get_global_transform();
				int scount = mesh->get_surface_count();
				for (int s = 0; s < scount; s++) {
					const Vector<GXRendererWii::Vertex3D> *tris = _get_surface_tris(mesh, s);
					if (!tris || tris->is_empty()) continue;

					GXRendererWii::MaterialState mat_state;
					mat_state.albedo = Color(1, 1, 1, 1); // Neutral Godot default material color
					Ref<Material> mat = mi->get_active_material(s);
					if (BaseMaterial3D *bm = Object::cast_to<BaseMaterial3D>(mat.ptr())) {
						mat_state.albedo = bm->get_albedo();
						if (bm->get_feature(BaseMaterial3D::FEATURE_EMISSION)) {
							mat_state.emission = bm->get_emission() * bm->get_emission_energy_multiplier();
						}
						mat_state.metallic = bm->get_metallic();
						mat_state.roughness = bm->get_roughness();
						mat_state.unshaded = (bm->get_shading_mode() == BaseMaterial3D::SHADING_MODE_UNSHADED);
						mat_state.transparent = (bm->get_transparency() != BaseMaterial3D::TRANSPARENCY_DISABLED) || (mat_state.albedo.a < 0.99f);
						mat_state.cull_mode = (int)bm->get_cull_mode();
						mat_state.texture_key = _ensure_gx_texture(bm->get_texture(BaseMaterial3D::TEXTURE_ALBEDO), r_gx);
					}
					r_gx.draw_mesh_3d(xform, *tris, mat_state);
				}
			}
		}
	} else if (MultiMeshInstance3D *mmi = Object::cast_to<MultiMeshInstance3D>(p_node)) {
		if (mmi->is_visible_in_tree() && mmi->get_multimesh().is_valid()) {
			Ref<MultiMesh> mm = mmi->get_multimesh();
			Ref<Mesh> mesh = mm->get_mesh();
			if (mesh.is_valid()) {
				Transform3D base_xform = mmi->get_global_transform();
				int icount = mm->get_visible_instance_count();
				if (icount < 0) icount = mm->get_instance_count();
				icount = MIN(icount, 128);
				int scount = mesh->get_surface_count();
				for (int s = 0; s < scount; s++) {
					const Vector<GXRendererWii::Vertex3D> *tris = _get_surface_tris(mesh, s);
					if (!tris || tris->is_empty()) continue;
					GXRendererWii::MaterialState mat_state;
					Ref<Material> mat = mmi->get_material_override();
					if (mat.is_null()) mat = mesh->surface_get_material(s);
					if (BaseMaterial3D *bm = Object::cast_to<BaseMaterial3D>(mat.ptr())) {
						mat_state.albedo = bm->get_albedo();
						mat_state.texture_key = _ensure_gx_texture(bm->get_texture(BaseMaterial3D::TEXTURE_ALBEDO), r_gx);
					}
					for (int idx = 0; idx < icount; idx++) {
						GXRendererWii::MaterialState inst_mat = mat_state;
						if (mm->is_using_colors()) {
							inst_mat.albedo = inst_mat.albedo * mm->get_instance_color(idx);
						}
						r_gx.draw_mesh_3d(base_xform * mm->get_instance_transform(idx), *tris, inst_mat);
					}
				}
			}
		}
	} else if (Sprite3D *sp3 = Object::cast_to<Sprite3D>(p_node)) {
		if (sp3->is_visible_in_tree() && sp3->get_texture().is_valid()) {
			Ref<Texture2D> tex = sp3->get_texture();
			Vector2 tsz = tex->get_size() * sp3->get_pixel_size();
			float hw = tsz.x * 0.5f;
			float hh = tsz.y * 0.5f;
			Vector<GXRendererWii::Vertex3D> quad;
			quad.resize(6);
			GXRendererWii::Vertex3D v0{ Vector3(-hw, hh, 0), Vector3(0, 0, 1), Vector2(0, 0), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v1{ Vector3(hw, hh, 0), Vector3(0, 0, 1), Vector2(1, 0), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v2{ Vector3(hw, -hh, 0), Vector3(0, 0, 1), Vector2(1, 1), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v3{ Vector3(-hw, -hh, 0), Vector3(0, 0, 1), Vector2(0, 1), Color(1, 1, 1, 1) };
			quad.write[0] = v0; quad.write[1] = v1; quad.write[2] = v2;
			quad.write[3] = v0; quad.write[4] = v2; quad.write[5] = v3;
			GXRendererWii::MaterialState mat_state;
			mat_state.albedo = sp3->get_modulate();
			mat_state.unshaded = true;
			mat_state.transparent = true;
			mat_state.cull_mode = 2; // CULL_DISABLED
			mat_state.texture_key = _ensure_gx_texture(tex, r_gx);
			r_gx.draw_mesh_3d(sp3->get_global_transform(), quad, mat_state);
		}
	} else if (CPUParticles3D *cp3 = Object::cast_to<CPUParticles3D>(p_node)) {
		if (cp3->is_visible_in_tree() && cp3->is_emitting()) {
			int amount = MIN(cp3->get_amount(), 48);
			float life = MAX(0.1f, (float)cp3->get_lifetime());
			float t_now = (float)(OS::get_singleton()->get_ticks_msec() * 0.001);
			Vector3 grav = cp3->get_gravity();
			Vector3 dir = cp3->get_direction().normalized();
			float vel = cp3->get_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY);
			float scl = MAX(0.05f, cp3->get_param_min(CPUParticles3D::PARAM_SCALE)) * 0.15f;
			Transform3D base = cp3->get_global_transform();
			Color pcol = cp3->get_color();
			Vector<GXRendererWii::Vertex3D> quad;
			quad.resize(6);
			GXRendererWii::Vertex3D v0{ Vector3(-scl, scl, 0), Vector3(0, 0, 1), Vector2(0, 0), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v1{ Vector3(scl, scl, 0), Vector3(0, 0, 1), Vector2(1, 0), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v2{ Vector3(scl, -scl, 0), Vector3(0, 0, 1), Vector2(1, 1), Color(1, 1, 1, 1) };
			GXRendererWii::Vertex3D v3{ Vector3(-scl, -scl, 0), Vector3(0, 0, 1), Vector2(0, 1), Color(1, 1, 1, 1) };
			quad.write[0] = v0; quad.write[1] = v1; quad.write[2] = v2;
			quad.write[3] = v0; quad.write[4] = v2; quad.write[5] = v3;
			GXRendererWii::MaterialState mat_state;
			mat_state.unshaded = true;
			mat_state.transparent = true;
			mat_state.cull_mode = 2;
			for (int i = 0; i < amount; i++) {
				float phase = Math::fmod(t_now + (float)i * (life / (float)amount), life);
				float ang = (float)i * 2.39996f;
				Vector3 spread(Math::cos(ang) * 0.35f, 0.2f, Math::sin(ang) * 0.35f);
				Vector3 v0_dir = (dir + spread).normalized() * vel;
				Vector3 pos = v0_dir * phase + 0.5f * grav * phase * phase;
				mat_state.albedo = Color(pcol.r, pcol.g, pcol.b, pcol.a * (1.0f - phase / life));
				r_gx.draw_mesh_3d(Transform3D(Basis(), base.xform(pos)), quad, mat_state);
			}
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_render_live_3d(p_node->get_child(i), r_gx);
	}
}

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
			if (!r_gx.has_texture(base_tkey)) {
				// pre-warm ascii 32..126 once so the font atlas doesn't miss glyphs later
				for (char32_t ch = 32; ch <= 126; ch++) {
					int32_t g = ts->font_get_glyph_index(frid, fsz.x, ch, 0);
					ts->font_get_glyph_texture_idx(frid, fsz, g);
				}
			}
			float ascent = (float)ts->font_get_ascent(frid, fsz.x);
			Vector2 pen = p_pos + Vector2(0, ascent > 0.0f ? ascent : (float)fsz.x);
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
					Ref<Image> atlas = ts->font_get_texture_image(frid, fsz, tex_idx);
					if (atlas.is_valid() && !atlas->is_empty()) {
						uint64_t tkey = 0xF000000000000000ULL ^ ((uint64_t)frid.get_id() << 16) ^ ((uint64_t)fsz.x << 4) ^ (uint64_t)tex_idx;
						if (!r_gx.has_texture(tkey)) {
							r_gx.upload_texture(tkey, atlas);
						}
						Vector2 gsz = ts->font_get_glyph_size(frid, fsz, glyph);
						Vector2 gofs = ts->font_get_glyph_offset(frid, fsz, glyph);
						Rect2 uv = ts->font_get_glyph_uv_rect(frid, fsz, glyph);
						if (gsz.x > 0.0f && gsz.y > 0.0f && atlas->get_width() > 0 && atlas->get_height() > 0) {
							Rect2 norm_uv(uv.position.x / atlas->get_width(), uv.position.y / atlas->get_height(), uv.size.x / atlas->get_width(), uv.size.y / atlas->get_height());
							r_gx.draw_textured_rect_2d(Rect2(pen + gofs, gsz), tkey, norm_uv, p_color);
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

static void _render_live_2d(Node *p_node, GXRendererWii &r_gx, bool p_ir_valid, const Vector2 &p_ir_pos, bool p_a_just_pressed) {
	if (!p_node) return;
	if (ColorRect *cr = Object::cast_to<ColorRect>(p_node)) {
		if (cr->is_visible_in_tree()) {
			r_gx.draw_rect_2d(cr->get_global_rect(), cr->get_color() * cr->get_modulate());
		}
	} else if (TextureRect *tr = Object::cast_to<TextureRect>(p_node)) {
		if (tr->is_visible_in_tree()) {
			uint64_t tkey = _ensure_gx_texture(tr->get_texture(), r_gx);
			r_gx.draw_textured_rect_2d(tr->get_global_rect(), tkey, Rect2(0, 0, 1, 1), tr->get_modulate());
		}
	} else if (Sprite2D *sp = Object::cast_to<Sprite2D>(p_node)) {
		if (sp->is_visible_in_tree()) {
			// skip fullscreen desktop GLSL screen-texture quads (Wii GX can't run GLSL)
			Ref<ShaderMaterial> sm = sp->get_material();
			bool is_screen_shader = sm.is_valid() && sm->get_shader().is_valid() && sm->get_shader()->get_code().contains("hint_screen_texture");
			if (!is_screen_shader) {
				Ref<Texture2D> tex = sp->get_texture();
				Transform2D ct = sp->get_viewport() ? sp->get_viewport()->get_canvas_transform() : Transform2D();
				Vector2 pos = ct.xform(sp->get_global_position());
				Vector2 cam_scale(ct.columns[0].length(), ct.columns[1].length());
				Vector2 sz = (tex.is_valid() ? tex->get_size() * sp->get_global_scale() : Vector2(40, 40)) * cam_scale;
				Rect2 rect = sp->is_centered() ? Rect2(pos - sz * 0.5f, sz) : Rect2(pos, sz);
				uint64_t tkey = _ensure_gx_texture(tex, r_gx);
				r_gx.draw_textured_rect_2d(rect, tkey, Rect2(0, 0, 1, 1), sp->get_modulate());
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
					r_gx.draw_textured_rect_2d(rect, _ensure_gx_texture(tex, r_gx), Rect2(0, 0, 1, 1), asp->get_modulate());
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
			Rect2 rect = cb->get_global_rect();
			bool hovered = p_ir_valid && rect.has_point(p_ir_pos);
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
			Rect2 rect = sl->get_global_rect();
			double span = sl->get_max() - sl->get_min();
			float ratio = span > 0.0001 ? CLAMP((float)((sl->get_value() - sl->get_min()) / span), 0.0f, 1.0f) : 0.0f;
			r_gx.draw_rect_2d(Rect2(rect.position.x, rect.position.y + rect.size.y * 0.35f, rect.size.x, rect.size.y * 0.3f), Color(0.18f, 0.20f, 0.26f, 0.95f));
			r_gx.draw_rect_2d(Rect2(rect.position.x, rect.position.y + rect.size.y * 0.35f, rect.size.x * ratio, rect.size.y * 0.3f), Color(0.25f, 0.68f, 0.96f, 1.0f));
			r_gx.draw_rect_2d(Rect2(rect.position.x + rect.size.x * ratio - 6.0f, rect.position.y, 12.0f, rect.size.y), Color(0.95f, 0.97f, 1.0f, 1.0f));
			if (p_ir_valid && rect.has_point(p_ir_pos) && WiiMote::get_singleton() && WiiMote::get_singleton()->is_button_pressed(0, WiiMote::BUTTON_A)) {
				float new_ratio = CLAMP((p_ir_pos.x - rect.position.x) / MAX(1.0f, rect.size.x), 0.0f, 1.0f);
				sl->set_value(sl->get_min() + span * new_ratio);
			}
		}
	} else if (LineEdit *le = Object::cast_to<LineEdit>(p_node)) {
		if (le->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(le);
			r_gx.draw_rect_2d(rect, Color(0.10f, 0.12f, 0.16f, 0.95f) * le->get_modulate());
			String txt = le->get_text().is_empty() ? le->get_placeholder() : le->get_text();
			Color tc = le->get_text().is_empty() ? Color(0.55f, 0.58f, 0.65f, 1.0f) : Color(1, 1, 1, 1);
			_draw_real_font_text(r_gx, le->get_theme_font(SNAME("font")), le->get_theme_font_size(SNAME("font_size")), rect.position + Vector2(6, MAX(4.0f, (rect.size.y - 16.0f) * 0.5f)), txt, tc * le->get_modulate());
		}
	} else if (RichTextLabel *rtl = Object::cast_to<RichTextLabel>(p_node)) {
		if (rtl->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(rtl);
			_draw_real_font_text(r_gx, rtl->get_theme_font(SNAME("normal_font")), rtl->get_theme_font_size(SNAME("normal_font_size")), rect.position + Vector2(2, 2), rtl->get_parsed_text(), Color(1, 1, 1, 1) * rtl->get_modulate());
		}
	} else if (NinePatchRect *np = Object::cast_to<NinePatchRect>(p_node)) {
		if (np->is_visible_in_tree()) {
			uint64_t tkey = _ensure_gx_texture(np->get_texture(), r_gx);
			r_gx.draw_textured_rect_2d(np->get_global_rect(), tkey, Rect2(0, 0, 1, 1), np->get_modulate());
		}
	} else if (TextureButton *tbtn = Object::cast_to<TextureButton>(p_node)) {
		if (tbtn->is_visible_in_tree()) {
			Rect2 rect = tbtn->get_global_rect();
			bool hovered = p_ir_valid && rect.has_point(p_ir_pos);
			Ref<Texture2D> tex = hovered && tbtn->get_texture_hover().is_valid() ? tbtn->get_texture_hover() : tbtn->get_texture_normal();
			uint64_t tkey = _ensure_gx_texture(tex, r_gx);
			Color mod = hovered ? Color(1.1f, 1.1f, 1.1f, 1.0f) * tbtn->get_modulate() : tbtn->get_modulate();
			if (tkey != 0) {
				r_gx.draw_textured_rect_2d(rect, tkey, Rect2(0, 0, 1, 1), mod);
			} else {
				r_gx.draw_rect_2d(rect, Color(0.20f, 0.24f, 0.30f, 0.9f) * mod);
			}
			if (hovered && p_a_just_pressed && !tbtn->is_disabled()) {
				tbtn->emit_signal("pressed");
			}
		}
	} else if (TextureProgressBar *tpb = Object::cast_to<TextureProgressBar>(p_node)) {
		if (tpb->is_visible_in_tree()) {
			Rect2 rect = tpb->get_global_rect();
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
			bool hovered = p_ir_valid && rect.has_point(p_ir_pos);
			Color bg = hovered ? Color(0.24f, 0.44f, 0.72f, 0.95f) : Color(0.16f, 0.19f, 0.25f, 0.92f);
			r_gx.draw_rect_2d(rect, bg * btn->get_modulate());
			_draw_real_font_text(r_gx, btn->get_theme_font(SNAME("font")), btn->get_theme_font_size(SNAME("font_size")), rect.position + Vector2(8, MAX(4.0f, (rect.size.y - 16.0f) * 0.5f)), btn->get_text(), Color(1, 1, 1, 1) * btn->get_modulate());
			if (hovered && p_a_just_pressed && !btn->is_disabled()) {
				btn->emit_signal("pressed");
			}
		}
	} else if (Label *lbl = Object::cast_to<Label>(p_node)) {
		if (lbl->is_visible_in_tree()) {
			Rect2 rect = _ctrl_screen_rect(lbl);
			float sc = CLAMP(lbl->get_screen_transform().columns[1].length(), 0.45f, 2.0f);
			int fsz = MAX(10, (int)Math::round((float)lbl->get_theme_font_size(SNAME("font_size")) * sc));
			Color fc = lbl->get_theme_color(SNAME("font_color"), SNAME("Label")) * lbl->get_modulate();
			_draw_real_font_text(r_gx, lbl->get_theme_font(SNAME("font")), fsz, rect.position + Vector2(2, 2), lbl->get_text(), fc);
		}
	} else if (ProgressBar *pb = Object::cast_to<ProgressBar>(p_node)) {
		if (pb->is_visible_in_tree()) {
			Rect2 rect = pb->get_global_rect();
			r_gx.draw_rect_2d(rect, Color(0.12f, 0.14f, 0.18f, 0.9f));
			double span = pb->get_max() - pb->get_min();
			float ratio = span > 0.0001 ? CLAMP((float)((pb->get_value() - pb->get_min()) / span), 0.0f, 1.0f) : 0.0f;
			r_gx.draw_rect_2d(Rect2(rect.position, Vector2(rect.size.x * ratio, rect.size.y)), Color(0.22f, 0.68f, 0.96f, 1.0f) * pb->get_modulate());
		}
	} else if (Panel *pnl = Object::cast_to<Panel>(p_node)) {
		if (pnl->is_visible_in_tree()) {
			r_gx.draw_rect_2d(pnl->get_global_rect(), Color(0.16f, 0.18f, 0.22f, 0.85f) * pnl->get_modulate());
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_render_live_2d(p_node->get_child(i), r_gx, p_ir_valid, p_ir_pos, p_a_just_pressed);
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
	if (WiiMote::get_singleton()) {
		WiiMote::get_singleton()->poll();
	}
}

void DisplayServerWii::swap_buffers() {
	SceneTree *tree = SceneTree::get_singleton();
	if (tree && tree->get_root()) {
		Window *root = tree->get_root();

		Vector<GXRendererWii::LightInfo> lights;
		_collect_lights_and_env(root, lights, gx_renderer);
		gx_renderer.set_lights(lights);

		Camera3D *cam = root->get_camera_3d();
		Transform3D cam_xform = cam ? cam->get_global_transform() : Transform3D(Basis(), Vector3(0, 1.5f, 5.0f));
		float fov = cam ? cam->get_fov() : 75.0f;
		float near_p = cam ? cam->get_near() : 0.05f;
		float far_p = cam ? cam->get_far() : 4000.0f;

		gx_renderer.begin_3d(cam_xform, fov, near_p, far_p);
		_render_live_3d(root, gx_renderer);
		gx_renderer.end_3d();

		gx_renderer.begin_2d();
		WiiMote *wm = WiiMote::get_singleton();
		bool ir_valid = wm && wm->is_ir_valid(0);
		Vector2 ir_pos = ir_valid ? wm->get_smoothed_ir_position(0) : Vector2();
		bool a_pressed = wm && wm->is_button_just_pressed(0, WiiMote::BUTTON_A);
		_render_live_2d(root, gx_renderer, ir_valid, ir_pos, a_pressed);

		if (wm && wm->is_debug_overlay_visible()) {
			int fps = Engine::get_singleton() ? (int)Engine::get_singleton()->get_frames_per_second() : 0;
			int64_t mem1_kb = wm->get_free_mem1_bytes() / 1024;
			double mem2_mb = (double)wm->get_free_mem2_bytes() / (1024.0 * 1024.0);
			String line1 = "MODERN TEV | FPS: " + itos(fps) + (wm->is_widescreen() ? " | 16:9" : " | 4:3");
			String line2 = "MEM1: " + itos(mem1_kb) + " KB  MEM2: " + String::num(mem2_mb, 1) + " MB";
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
	cfg.preset = GXRendererWii::QUALITY_BALANCED;

	if (!gx_renderer.initialize(cfg)) {
		r_error = ERR_CANT_CREATE;
		return;
	}

	if (ProjectSettings::get_singleton()) {
		Color clear = ProjectSettings::get_singleton()->get_setting("rendering/environment/defaults/default_clear_color", Color(0.3f, 0.3f, 0.3f, 1.0f));
		gx_renderer.set_clear_color(clear);
	}

	screen_size = Size2i(gx_renderer.get_config().width, gx_renderer.get_config().height);
	gx_renderer.begin_frame();
	r_error = OK;
}

DisplayServerWii::~DisplayServerWii() {
	g_mesh_cache.clear();
	gx_renderer.shutdown();
}
