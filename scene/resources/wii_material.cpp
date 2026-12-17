/**************************************************************************/
/*  wii_material.cpp                                                      */
/**************************************************************************/

#include "wii_material.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

void WiiMaterial::_update_preview_shader() {
#ifndef WII_ENABLED
	RS *rs = RS::get_singleton();
	if (!rs) {
		return;
	}
	String modes;
	if (unshaded) {
		modes += "render_mode unshaded;\n";
	}
	if (blend_mode == BLEND_ADD) {
		modes += "render_mode blend_add;\n";
	} else if (blend_mode == BLEND_MUL) {
		modes += "render_mode blend_mul;\n";
	}
	if (cull_mode == CULL_FRONT) {
		modes += "render_mode cull_front;\n";
	} else if (cull_mode == CULL_DISABLED) {
		modes += "render_mode cull_disabled;\n";
	}
	if (no_depth_test) {
		modes += "render_mode depth_test_disabled;\n";
	}
	String code = "shader_type spatial;\n" + modes +
			"uniform vec4 albedo_color : source_color = vec4(1.0);\n"
			"uniform sampler2D albedo_texture : source_color, hint_default_white;\n"
			"uniform sampler2D detail_texture : source_color, hint_default_white;\n"
			"uniform sampler2D normal_texture : hint_normal;\n"
			"uniform float normal_scale = 1.0;\n"
			"uniform int tev_combine = 0;\n"
			"uniform vec2 uv_scale = vec2(1.0);\n"
			"uniform vec2 uv_offset = vec2(0.0);\n"
			"uniform vec2 uv_scroll = vec2(0.0);\n"
			"uniform vec2 detail_uv_scale = vec2(1.0);\n"
			"uniform vec2 detail_uv_offset = vec2(0.0);\n"
			"uniform vec2 detail_scroll = vec2(0.0);\n"
			"uniform vec4 emission_color : source_color = vec4(0.0);\n"
			"uniform float emission_energy = 0.0;\n"
			"uniform float specular_val = 0.5;\n"
			"uniform float roughness_val = 1.0;\n"
			"uniform float alpha_scissor = -1.0;\n"
			"uniform bool has_detail = false;\n"
			"uniform bool has_normal = false;\n"
			"void fragment() {\n"
			"  vec2 uv1 = UV * uv_scale + uv_offset + uv_scroll * TIME;\n"
			"  vec4 tex = texture(albedo_texture, uv1) * albedo_color;\n"
			"  if (has_detail) {\n"
			"    vec2 uv2 = UV * detail_uv_scale + detail_uv_offset + detail_scroll * TIME;\n"
			"    vec4 det = texture(detail_texture, uv2);\n"
			"    if (tev_combine == 1) tex.rgb += det.rgb;\n"
			"    else if (tev_combine == 2 || tev_combine == 3) tex.rgb = mix(tex.rgb, det.rgb, det.a);\n"
			"    else if (tev_combine == 4) tex = det;\n"
			"    else tex *= det;\n"
			"  }\n"
			"  ALBEDO = tex.rgb;\n"
			"  if (alpha_scissor >= 0.0) { ALPHA = tex.a; ALPHA_SCISSOR_THRESHOLD = alpha_scissor; }\n"
			"  else if (tex.a < 0.999) { ALPHA = tex.a; }\n"
			"  if (has_normal) { NORMAL_MAP = texture(normal_texture, uv1).rgb; NORMAL_MAP_DEPTH = normal_scale; }\n"
			"  EMISSION = emission_color.rgb * emission_energy;\n"
			"  SPECULAR = specular_val;\n"
			"  ROUGHNESS = roughness_val;\n"
			"}\n";
	if (preview_shader.is_null()) {
		preview_shader = rs->shader_create();
	}
	rs->shader_set_code(preview_shader, code);
	if (get_rid().is_valid()) {
		rs->material_set_shader(get_rid(), preview_shader);
		rs->material_set_param(get_rid(), "albedo_color", albedo_color);
		rs->material_set_param(get_rid(), "albedo_texture", albedo_texture.is_valid() ? Variant(albedo_texture->get_rid()) : Variant());
		rs->material_set_param(get_rid(), "detail_texture", detail_texture.is_valid() ? Variant(detail_texture->get_rid()) : Variant());
		rs->material_set_param(get_rid(), "normal_texture", normal_texture.is_valid() ? Variant(normal_texture->get_rid()) : Variant());
		rs->material_set_param(get_rid(), "normal_scale", normal_scale);
		rs->material_set_param(get_rid(), "tev_combine", (int)tev_combine_mode);
		rs->material_set_param(get_rid(), "uv_scale", uv_scale);
		rs->material_set_param(get_rid(), "uv_offset", uv_offset);
		rs->material_set_param(get_rid(), "uv_scroll", uv_scroll_speed);
		rs->material_set_param(get_rid(), "detail_uv_scale", detail_uv_scale);
		rs->material_set_param(get_rid(), "detail_uv_offset", detail_uv_offset);
		rs->material_set_param(get_rid(), "detail_scroll", detail_scroll_speed);
		rs->material_set_param(get_rid(), "emission_color", emission_color);
		rs->material_set_param(get_rid(), "emission_energy", emission_energy);
		rs->material_set_param(get_rid(), "specular_val", specular);
		rs->material_set_param(get_rid(), "roughness_val", roughness);
		rs->material_set_param(get_rid(), "alpha_scissor", blend_mode == BLEND_ALPHA_SCISSOR ? alpha_scissor_threshold : -1.0f);
		rs->material_set_param(get_rid(), "has_detail", detail_texture.is_valid());
		rs->material_set_param(get_rid(), "has_normal", normal_texture.is_valid());
	}
#endif
}

void WiiMaterial::set_albedo_color(const Color &p_color) { albedo_color = p_color; _update_preview_shader(); }
void WiiMaterial::set_albedo_texture(const Ref<Texture2D> &p_tex) { albedo_texture = p_tex; _update_preview_shader(); }
void WiiMaterial::set_normal_texture(const Ref<Texture2D> &p_tex) { normal_texture = p_tex; _update_preview_shader(); }
void WiiMaterial::set_normal_scale(float p_scale) { normal_scale = p_scale; _update_preview_shader(); }
void WiiMaterial::set_detail_texture(const Ref<Texture2D> &p_tex) { detail_texture = p_tex; _update_preview_shader(); }
void WiiMaterial::set_tev_combine_mode(TevCombineMode p_mode) { tev_combine_mode = p_mode; _update_preview_shader(); }
void WiiMaterial::set_blend_mode(BlendMode p_mode) { blend_mode = p_mode; _update_preview_shader(); }
void WiiMaterial::set_alpha_scissor_threshold(float p_thresh) { alpha_scissor_threshold = p_thresh; _update_preview_shader(); }
void WiiMaterial::set_cull_mode(CullMode p_mode) { cull_mode = p_mode; _update_preview_shader(); }
void WiiMaterial::set_uv_scale(const Vector2 &p_scale) { uv_scale = p_scale; _update_preview_shader(); }
void WiiMaterial::set_uv_offset(const Vector2 &p_offset) { uv_offset = p_offset; _update_preview_shader(); }
void WiiMaterial::set_uv_scroll_speed(const Vector2 &p_speed) { uv_scroll_speed = p_speed; _update_preview_shader(); }
void WiiMaterial::set_detail_uv_scale(const Vector2 &p_scale) { detail_uv_scale = p_scale; _update_preview_shader(); }
void WiiMaterial::set_detail_uv_offset(const Vector2 &p_offset) { detail_uv_offset = p_offset; _update_preview_shader(); }
void WiiMaterial::set_detail_scroll_speed(const Vector2 &p_speed) { detail_scroll_speed = p_speed; _update_preview_shader(); }
void WiiMaterial::set_emission_color(const Color &p_color) { emission_color = p_color; _update_preview_shader(); }
void WiiMaterial::set_emission_energy(float p_energy) { emission_energy = p_energy; _update_preview_shader(); }
void WiiMaterial::set_specular(float p_specular) { specular = p_specular; _update_preview_shader(); }
void WiiMaterial::set_roughness(float p_roughness) { roughness = p_roughness; _update_preview_shader(); }
void WiiMaterial::set_unshaded(bool p_unshaded) { unshaded = p_unshaded; _update_preview_shader(); }
void WiiMaterial::set_no_depth_test(bool p_no_depth) { no_depth_test = p_no_depth; _update_preview_shader(); }
void WiiMaterial::set_disable_fog(bool p_disable) { disable_fog = p_disable; _update_preview_shader(); }
void WiiMaterial::set_nearest_filter(bool p_nearest) { nearest_filter = p_nearest; _update_preview_shader(); }
void WiiMaterial::set_use_vertex_color(bool p_use) { use_vertex_color = p_use; _update_preview_shader(); }

void WiiMaterial::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_albedo_color", "color"), &WiiMaterial::set_albedo_color);
	ClassDB::bind_method(D_METHOD("get_albedo_color"), &WiiMaterial::get_albedo_color);
	ClassDB::bind_method(D_METHOD("set_albedo_texture", "texture"), &WiiMaterial::set_albedo_texture);
	ClassDB::bind_method(D_METHOD("get_albedo_texture"), &WiiMaterial::get_albedo_texture);
	ClassDB::bind_method(D_METHOD("set_normal_texture", "texture"), &WiiMaterial::set_normal_texture);
	ClassDB::bind_method(D_METHOD("get_normal_texture"), &WiiMaterial::get_normal_texture);
	ClassDB::bind_method(D_METHOD("set_normal_scale", "scale"), &WiiMaterial::set_normal_scale);
	ClassDB::bind_method(D_METHOD("get_normal_scale"), &WiiMaterial::get_normal_scale);
	ClassDB::bind_method(D_METHOD("set_detail_texture", "texture"), &WiiMaterial::set_detail_texture);
	ClassDB::bind_method(D_METHOD("get_detail_texture"), &WiiMaterial::get_detail_texture);
	ClassDB::bind_method(D_METHOD("set_tev_combine_mode", "mode"), &WiiMaterial::set_tev_combine_mode);
	ClassDB::bind_method(D_METHOD("get_tev_combine_mode"), &WiiMaterial::get_tev_combine_mode);
	ClassDB::bind_method(D_METHOD("set_blend_mode", "mode"), &WiiMaterial::set_blend_mode);
	ClassDB::bind_method(D_METHOD("get_blend_mode"), &WiiMaterial::get_blend_mode);
	ClassDB::bind_method(D_METHOD("set_alpha_scissor_threshold", "threshold"), &WiiMaterial::set_alpha_scissor_threshold);
	ClassDB::bind_method(D_METHOD("get_alpha_scissor_threshold"), &WiiMaterial::get_alpha_scissor_threshold);
	ClassDB::bind_method(D_METHOD("set_cull_mode", "mode"), &WiiMaterial::set_cull_mode);
	ClassDB::bind_method(D_METHOD("get_cull_mode"), &WiiMaterial::get_cull_mode);
	ClassDB::bind_method(D_METHOD("set_uv_scale", "scale"), &WiiMaterial::set_uv_scale);
	ClassDB::bind_method(D_METHOD("get_uv_scale"), &WiiMaterial::get_uv_scale);
	ClassDB::bind_method(D_METHOD("set_uv_offset", "offset"), &WiiMaterial::set_uv_offset);
	ClassDB::bind_method(D_METHOD("get_uv_offset"), &WiiMaterial::get_uv_offset);
	ClassDB::bind_method(D_METHOD("set_uv_scroll_speed", "speed"), &WiiMaterial::set_uv_scroll_speed);
	ClassDB::bind_method(D_METHOD("get_uv_scroll_speed"), &WiiMaterial::get_uv_scroll_speed);
	ClassDB::bind_method(D_METHOD("set_detail_uv_scale", "scale"), &WiiMaterial::set_detail_uv_scale);
	ClassDB::bind_method(D_METHOD("get_detail_uv_scale"), &WiiMaterial::get_detail_uv_scale);
	ClassDB::bind_method(D_METHOD("set_detail_uv_offset", "offset"), &WiiMaterial::set_detail_uv_offset);
	ClassDB::bind_method(D_METHOD("get_detail_uv_offset"), &WiiMaterial::get_detail_uv_offset);
	ClassDB::bind_method(D_METHOD("set_detail_scroll_speed", "speed"), &WiiMaterial::set_detail_scroll_speed);
	ClassDB::bind_method(D_METHOD("get_detail_scroll_speed"), &WiiMaterial::get_detail_scroll_speed);
	ClassDB::bind_method(D_METHOD("set_emission_color", "color"), &WiiMaterial::set_emission_color);
	ClassDB::bind_method(D_METHOD("get_emission_color"), &WiiMaterial::get_emission_color);
	ClassDB::bind_method(D_METHOD("set_emission_energy", "energy"), &WiiMaterial::set_emission_energy);
	ClassDB::bind_method(D_METHOD("get_emission_energy"), &WiiMaterial::get_emission_energy);
	ClassDB::bind_method(D_METHOD("set_specular", "specular"), &WiiMaterial::set_specular);
	ClassDB::bind_method(D_METHOD("get_specular"), &WiiMaterial::get_specular);
	ClassDB::bind_method(D_METHOD("set_roughness", "roughness"), &WiiMaterial::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &WiiMaterial::get_roughness);
	ClassDB::bind_method(D_METHOD("set_unshaded", "unshaded"), &WiiMaterial::set_unshaded);
	ClassDB::bind_method(D_METHOD("is_unshaded"), &WiiMaterial::is_unshaded);
	ClassDB::bind_method(D_METHOD("set_no_depth_test", "no_depth"), &WiiMaterial::set_no_depth_test);
	ClassDB::bind_method(D_METHOD("is_no_depth_test"), &WiiMaterial::is_no_depth_test);
	ClassDB::bind_method(D_METHOD("set_disable_fog", "disable"), &WiiMaterial::set_disable_fog);
	ClassDB::bind_method(D_METHOD("is_disable_fog"), &WiiMaterial::is_disable_fog);
	ClassDB::bind_method(D_METHOD("set_nearest_filter", "nearest"), &WiiMaterial::set_nearest_filter);
	ClassDB::bind_method(D_METHOD("is_nearest_filter"), &WiiMaterial::is_nearest_filter);
	ClassDB::bind_method(D_METHOD("set_use_vertex_color", "use"), &WiiMaterial::set_use_vertex_color);
	ClassDB::bind_method(D_METHOD("is_use_vertex_color"), &WiiMaterial::is_use_vertex_color);

	ADD_GROUP("Albedo", "albedo_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "albedo_color"), "set_albedo_color", "get_albedo_color");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "albedo_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_albedo_texture", "get_albedo_texture");

	ADD_GROUP("TEV Detail / Stage 1", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "detail_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_detail_texture", "get_detail_texture");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "tev_combine_mode", PROPERTY_HINT_ENUM, "Modulate,Add,Blend,Decal,Replace"), "set_tev_combine_mode", "get_tev_combine_mode");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "detail_uv_scale"), "set_detail_uv_scale", "get_detail_uv_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "detail_uv_offset"), "set_detail_uv_offset", "get_detail_uv_offset");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "detail_scroll_speed"), "set_detail_scroll_speed", "get_detail_scroll_speed");

	ADD_GROUP("Normal Map", "normal_");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "normal_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_normal_texture", "get_normal_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_scale", PROPERTY_HINT_RANGE, "-4,4,0.05"), "set_normal_scale", "get_normal_scale");

	ADD_GROUP("UV & Scroll", "uv_");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "uv_scale"), "set_uv_scale", "get_uv_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "uv_offset"), "set_uv_offset", "get_uv_offset");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "uv_scroll_speed"), "set_uv_scroll_speed", "get_uv_scroll_speed");

	ADD_GROUP("Blend & Render State", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blend_mode", PROPERTY_HINT_ENUM, "Opaque,Alpha Blend,Additive,Multiply,Alpha Scissor"), "set_blend_mode", "get_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "alpha_scissor_threshold", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_alpha_scissor_threshold", "get_alpha_scissor_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cull_mode", PROPERTY_HINT_ENUM, "Back,Front,Disabled"), "set_cull_mode", "get_cull_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "unshaded"), "set_unshaded", "is_unshaded");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "no_depth_test"), "set_no_depth_test", "is_no_depth_test");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "disable_fog"), "set_disable_fog", "is_disable_fog");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "nearest_filter"), "set_nearest_filter", "is_nearest_filter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_vertex_color"), "set_use_vertex_color", "is_use_vertex_color");

	ADD_GROUP("Lighting & Emission", "");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "emission_color"), "set_emission_color", "get_emission_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_energy", PROPERTY_HINT_RANGE, "0,8,0.05"), "set_emission_energy", "get_emission_energy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "specular", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_specular", "get_specular");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_roughness", "get_roughness");

	BIND_ENUM_CONSTANT(TEV_COMBINE_MODULATE);
	BIND_ENUM_CONSTANT(TEV_COMBINE_ADD);
	BIND_ENUM_CONSTANT(TEV_COMBINE_BLEND);
	BIND_ENUM_CONSTANT(TEV_COMBINE_DECAL);
	BIND_ENUM_CONSTANT(TEV_COMBINE_REPLACE);
	BIND_ENUM_CONSTANT(BLEND_OPAQUE);
	BIND_ENUM_CONSTANT(BLEND_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_ADD);
	BIND_ENUM_CONSTANT(BLEND_MUL);
	BIND_ENUM_CONSTANT(BLEND_ALPHA_SCISSOR);
	BIND_ENUM_CONSTANT(CULL_BACK);
	BIND_ENUM_CONSTANT(CULL_FRONT);
	BIND_ENUM_CONSTANT(CULL_DISABLED);
}

WiiMaterial::WiiMaterial() {
	_update_preview_shader();
}

WiiMaterial::~WiiMaterial() {
#ifndef WII_ENABLED
	if (preview_shader.is_valid() && RS::get_singleton()) {
		RS::get_singleton()->free_rid(preview_shader);
	}
#endif
}
