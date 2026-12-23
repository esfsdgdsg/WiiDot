/**************************************************************************/
/*  wii_shader_tev.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "wii_shader_tev.h"

#include "core/math/math_funcs.h"

void WiiShaderTev::CompiledProgram::set_param(const String &p_name, const Variant &p_value) {
	params[p_name] = p_value;
}

Variant WiiShaderTev::CompiledProgram::get_param(const String &p_name, const Variant &p_default) const {
	const Variant *found = params.getptr(p_name);
	if (found) {
		return *found;
	}
	for (int i = 0; i < uniforms.size(); i++) {
		if (uniforms[i].name == p_name) {
			return uniforms[i].default_value;
		}
	}
	return p_default;
}

void WiiShaderTev::CompiledProgram::apply_to_material(GXRendererWii::MaterialState &r_mat, double p_time_sec) const {
	if (!valid) {
		return;
	}

	r_mat.unshaded = unshaded;
	r_mat.transparent = transparent || (blend_mode == 1 || blend_mode == 2 || blend_mode == 3);
	r_mat.alpha_scissor = alpha_scissor;
	r_mat.alpha_scissor_threshold = alpha_scissor_threshold;
	r_mat.cull_mode = cull_mode;
	r_mat.blend_mode = blend_mode;
	r_mat.depth_draw_mode = depth_draw_mode;
	r_mat.no_depth_test = no_depth_test;
	r_mat.disable_fog = disable_fog;
	r_mat.nearest_filter = nearest_filter;
	r_mat.use_vertex_color = use_vertex_color;
	r_mat.tev_combine_mode = tev_combine_mode;

	r_mat.albedo = albedo;
	r_mat.emission = Color(emission.r * emission_energy, emission.g * emission_energy, emission.b * emission_energy, emission.a);
	r_mat.metallic = metallic;
	r_mat.roughness = roughness;
	r_mat.specular = specular;
	r_mat.normal_scale = normal_scale;

	r_mat.uv_scale = uv_scale;
	r_mat.uv_offset = uv_offset + uv_scroll_speed * (float)p_time_sec;
	r_mat.detail_uv_scale = detail_uv_scale;
	r_mat.detail_uv_offset = detail_uv_offset;

	// Apply live uniform overrides for well-known Godot shader parameter names.
	auto apply_color = [&](const char *p_key, Color &r_dst) {
		const Variant *v = params.getptr(p_key);
		if (!v) {
			return;
		}
		if (v->get_type() == Variant::COLOR) {
			r_dst = (Color)*v;
		} else if (v->get_type() == Variant::VECTOR3) {
			Vector3 vec = (Vector3)*v;
			r_dst = Color(vec.x, vec.y, vec.z, 1.0f);
		} else if (v->get_type() == Variant::VECTOR4) {
			Vector4 vec = (Vector4)*v;
			r_dst = Color(vec.x, vec.y, vec.z, vec.w);
		}
	};

	apply_color("albedo", r_mat.albedo);
	apply_color("albedo_color", r_mat.albedo);
	apply_color("tint", r_mat.albedo);
	apply_color("color", r_mat.albedo);
	apply_color("modulate", r_mat.albedo);
	apply_color("base_color", r_mat.albedo);

	apply_color("emission", r_mat.emission);
	apply_color("emission_color", r_mat.emission);

	auto apply_float = [&](const char *p_key, float &r_dst) {
		const Variant *v = params.getptr(p_key);
		if (v && (v->get_type() == Variant::FLOAT || v->get_type() == Variant::INT)) {
			r_dst = (float)*v;
		}
	};

	float em_e = emission_energy;
	apply_float("emission_energy", em_e);
	apply_float("emission_energy_multiplier", em_e);
	if (em_e != emission_energy) {
		r_mat.emission.r *= em_e;
		r_mat.emission.g *= em_e;
		r_mat.emission.b *= em_e;
	}

	apply_float("metallic", r_mat.metallic);
	apply_float("roughness", r_mat.roughness);
	apply_float("specular", r_mat.specular);
	apply_float("normal_scale", r_mat.normal_scale);
	apply_float("alpha_scissor_threshold", r_mat.alpha_scissor_threshold);

	const Variant *uv_s = params.getptr("uv_scale");
	if (uv_s && uv_s->get_type() == Variant::VECTOR2) {
		r_mat.uv_scale = (Vector2)*uv_s;
	}
	const Variant *uv_o = params.getptr("uv_offset");
	if (uv_o && uv_o->get_type() == Variant::VECTOR2) {
		r_mat.uv_offset = (Vector2)*uv_o + uv_scroll_speed * (float)p_time_sec;
	}
	const Variant *uv_spd = params.getptr("uv_scroll_speed");
	if (uv_spd && uv_spd->get_type() == Variant::VECTOR2) {
		Vector2 spd = (Vector2)*uv_spd;
		r_mat.uv_offset = uv_offset + spd * (float)p_time_sec;
	}
	const Variant *scroll = params.getptr("scroll_speed");
	if (scroll && scroll->get_type() == Variant::VECTOR2) {
		Vector2 spd = (Vector2)*scroll;
		r_mat.uv_offset = uv_offset + spd * (float)p_time_sec;
	}
}

String WiiShaderTev::_strip_comments(const String &p_code) {
	String out;
	int n = p_code.length();
	int i = 0;
	while (i < n) {
		char32_t c = p_code[i];
		char32_t next = (i + 1 < n) ? p_code[i + 1] : 0;
		if (c == '/' && next == '/') {
			i += 2;
			while (i < n && p_code[i] != '\n') {
				i++;
			}
			continue;
		}
		if (c == '/' && next == '*') {
			i += 2;
			while (i + 1 < n && !(p_code[i] == '*' && p_code[i + 1] == '/')) {
				i++;
			}
			i += 2;
			continue;
		}
		out += c;
		i++;
	}
	return out;
}

void WiiShaderTev::_parse_shader_type(const String &p_code, CompiledProgram &r_prog) {
	int idx = p_code.find("shader_type");
	if (idx < 0) {
		r_prog.shader_type = SHADER_SPATIAL;
		return;
	}
	int end = p_code.find_char(';', idx);
	String stmt = (end > idx) ? p_code.substr(idx + 11, end - (idx + 11)).strip_edges() : String();
	if (stmt == "canvas_item") {
		r_prog.shader_type = SHADER_CANVAS_ITEM;
	} else if (stmt == "particles") {
		r_prog.shader_type = SHADER_PARTICLES;
	} else if (stmt == "sky") {
		r_prog.shader_type = SHADER_SKY;
	} else if (stmt == "fog") {
		r_prog.shader_type = SHADER_FOG;
	} else {
		r_prog.shader_type = SHADER_SPATIAL;
	}
}

void WiiShaderTev::_parse_render_modes(const String &p_code, CompiledProgram &r_prog) {
	int idx = p_code.find("render_mode");
	if (idx < 0) {
		return;
	}
	int end = p_code.find_char(';', idx);
	if (end <= idx) {
		return;
	}
	String modes_str = p_code.substr(idx + 11, end - (idx + 11));
	Vector<String> modes = modes_str.split(",", false);
	for (int i = 0; i < modes.size(); i++) {
		String m = modes[i].strip_edges();
		if (m == "unshaded") {
			r_prog.unshaded = true;
		} else if (m == "cull_disabled") {
			r_prog.cull_mode = 2;
		} else if (m == "cull_front") {
			r_prog.cull_mode = 1;
		} else if (m == "cull_back") {
			r_prog.cull_mode = 0;
		} else if (m == "depth_draw_always") {
			r_prog.depth_draw_mode = 1;
		} else if (m == "depth_draw_never") {
			r_prog.depth_draw_mode = 2;
		} else if (m == "depth_draw_opaque") {
			r_prog.depth_draw_mode = 0;
		} else if (m == "depth_test_disabled") {
			r_prog.no_depth_test = true;
		} else if (m == "blend_add") {
			r_prog.blend_mode = 2;
			r_prog.transparent = true;
		} else if (m == "blend_mul") {
			r_prog.blend_mode = 3;
			r_prog.transparent = true;
		} else if (m == "blend_mix") {
			r_prog.blend_mode = 1;
			r_prog.transparent = true;
		} else if (m == "fog_disabled") {
			r_prog.disable_fog = true;
		} else if (m == "diffuse_toon") {
			r_prog.toon_diffuse = true;
		} else if (m == "specular_toon") {
			r_prog.toon_specular = true;
		} else if (m == "ambient_light_disabled" || m == "shadows_disabled" || m == "vertex_lighting") {
			// Accepted natively / approximated by GX lighting.
		}
	}
}

bool WiiShaderTev::_parse_float_literal(const String &p_expr, float &r_out) {
	String s = p_expr.strip_edges();
	if (s.ends_with("f") || s.ends_with("F")) {
		s = s.substr(0, s.length() - 1);
	}
	if (s.is_valid_float()) {
		r_out = (float)s.to_float();
		return true;
	}
	return false;
}

bool WiiShaderTev::_parse_vec_literal(const String &p_expr, int p_count, float *r_out) {
	int lp = p_expr.find_char('(');
	int rp = p_expr.rfind_char(')');
	if (lp < 0 || rp <= lp) {
		return false;
	}
	String inner = p_expr.substr(lp + 1, rp - lp - 1);
	Vector<String> parts = inner.split(",", false);
	if (parts.size() == 1) {
		float v = 0.0f;
		if (!_parse_float_literal(parts[0], v)) {
			return false;
		}
		for (int i = 0; i < p_count; i++) {
			r_out[i] = v;
		}
		return true;
	}
	if (parts.size() < p_count) {
		return false;
	}
	for (int i = 0; i < p_count; i++) {
		if (!_parse_float_literal(parts[i], r_out[i])) {
			return false;
		}
	}
	return true;
}

String WiiShaderTev::_extract_rhs(const String &p_line, const String &p_lhs) {
	int idx = p_line.find(p_lhs);
	if (idx < 0) {
		return String();
	}
	int eq = p_line.find_char('=', idx + p_lhs.length());
	if (eq < 0) {
		return String();
	}
	int semi = p_line.find_char(';', eq);
	String rhs = (semi > eq) ? p_line.substr(eq + 1, semi - eq - 1) : p_line.substr(eq + 1);
	return rhs.strip_edges();
}

void WiiShaderTev::_parse_uniforms(const String &p_code, CompiledProgram &r_prog) {
	Vector<String> lines = p_code.split("\n", false);
	for (int i = 0; i < lines.size(); i++) {
		String line = lines[i].strip_edges();
		if (!line.begins_with("uniform ")) {
			continue;
		}
		int semi = line.find_char(';');
		if (semi >= 0) {
			line = line.substr(0, semi).strip_edges();
		}

		// Strip "uniform "
		String rest = line.substr(8).strip_edges();
		int sp = rest.find_char(' ');
		if (sp < 0) {
			continue;
		}
		String type_str = rest.substr(0, sp).strip_edges();
		String after_type = rest.substr(sp + 1).strip_edges();

		// Extract name (stop at ':', '=', or whitespace)
		int name_end = after_type.length();
		for (int k = 0; k < after_type.length(); k++) {
			char32_t ch = after_type[k];
			if (ch == ':' || ch == '=' || ch == ' ' || ch == '\t') {
				name_end = k;
				break;
			}
		}
		if (name_end <= 0) {
			continue;
		}

		UniformInfo info;
		info.name = after_type.substr(0, name_end).strip_edges();
		if (after_type.contains("source_color")) {
			info.is_color = true;
		}
		if (after_type.contains("filter_nearest")) {
			info.filter_nearest = true;
			r_prog.nearest_filter = true;
		}
		if (after_type.contains("repeat_disable")) {
			info.repeat_disable = true;
		}

		int eq = after_type.find_char('=');
		String def_expr = (eq >= 0) ? after_type.substr(eq + 1).strip_edges() : String();

		if (type_str == "bool") {
			info.type = UNIFORM_BOOL;
			info.default_value = (def_expr == "true");
		} else if (type_str == "int") {
			info.type = UNIFORM_INT;
			info.default_value = def_expr.is_valid_int() ? (int)def_expr.to_int() : 0;
		} else if (type_str == "float") {
			info.type = UNIFORM_FLOAT;
			float fv = 0.0f;
			info.default_value = _parse_float_literal(def_expr, fv) ? fv : 0.0f;
		} else if (type_str == "vec2") {
			info.type = UNIFORM_VEC2;
			float v[2] = { 0.0f, 0.0f };
			_parse_vec_literal(def_expr, 2, v);
			info.default_value = Vector2(v[0], v[1]);
		} else if (type_str == "vec3") {
			info.type = info.is_color ? UNIFORM_COLOR : UNIFORM_VEC3;
			float v[3] = { 1.0f, 1.0f, 1.0f };
			_parse_vec_literal(def_expr, 3, v);
			if (info.is_color) {
				info.default_value = Color(v[0], v[1], v[2], 1.0f);
			} else {
				info.default_value = Vector3(v[0], v[1], v[2]);
			}
		} else if (type_str == "vec4") {
			info.type = info.is_color ? UNIFORM_COLOR : UNIFORM_VEC4;
			float v[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			_parse_vec_literal(def_expr, 4, v);
			if (info.is_color) {
				info.default_value = Color(v[0], v[1], v[2], v[3]);
			} else {
				info.default_value = Vector4(v[0], v[1], v[2], v[3]);
			}
		} else if (type_str == "sampler2D") {
			info.type = UNIFORM_SAMPLER2D;
		} else {
			continue;
		}

		r_prog.uniforms.push_back(info);
		if (info.default_value.get_type() != Variant::NIL) {
			r_prog.params[info.name] = info.default_value;
		}
	}
}

void WiiShaderTev::_parse_body_hints(const String &p_code, CompiledProgram &r_prog) {
	// Detect vertex color usage.
	if (p_code.contains("COLOR")) {
		r_prog.use_vertex_color = true;
	}

	// Detect TIME usage.
	if (p_code.contains("TIME")) {
		r_prog.uses_time = true;
	}

	// Detect alpha scissor / discard.
	if (p_code.contains("ALPHA_SCISSOR_THRESHOLD") || p_code.contains("discard;")) {
		r_prog.alpha_scissor = true;
		r_prog.blend_mode = 4; // ALPHA_SCISSOR
		String rhs = _extract_rhs(p_code, "ALPHA_SCISSOR_THRESHOLD");
		float thr = 0.5f;
		if (!rhs.is_empty() && _parse_float_literal(rhs, thr)) {
			r_prog.alpha_scissor_threshold = thr;
		}
	}

	// Detect simple TEV combine hints & GLSL patterns.
	if (p_code.contains("EMISSION") && (p_code.contains("+=") || p_code.contains("emission"))) {
		r_prog.tev_combine_mode = 1; // ADD
	}
	if (p_code.contains("emission_tex") || p_code.contains("EMISSION_TEXTURE")) {
		r_prog.uses_emission_tex = true;
	}
	if (p_code.contains("detail_tex") || p_code.contains("DETAIL_ALBEDO") || p_code.contains("detail_albedo")) {
		r_prog.uses_detail_tex = true;
	}
	if (p_code.contains("mix(")) {
		r_prog.uses_mix = true;
	}
	if (p_code.contains("1.0 - ") || p_code.contains("1. - ") || p_code.contains("1.0-")) {
		r_prog.uses_invert = true;
	}
	if (p_code.contains("0.299") || p_code.contains("0.2126") || p_code.contains("grayscale") || p_code.contains("luma")) {
		r_prog.uses_grayscale = true;
	}
	if (p_code.contains("fresnel") || (p_code.contains("dot(") && p_code.contains("NORMAL") && p_code.contains("VIEW"))) {
		r_prog.uses_fresnel = true;
		r_prog.has_rim = true;
	}
	if (p_code.contains("step(") || p_code.contains("smoothstep(") || r_prog.toon_diffuse) {
		r_prog.uses_step_or_toon = true;
	}
	if (p_code.contains("RIM")) {
		r_prog.has_rim = true;
		String rhs = _extract_rhs(p_code, "RIM");
		float rv = 0.5f;
		if (!rhs.is_empty() && _parse_float_literal(rhs, rv)) {
			r_prog.rim_amount = rv;
		}
	}

	// Extract constant ALBEDO / EMISSION / METALLIC / ROUGHNESS / SPECULAR literals.
	String albedo_rhs = _extract_rhs(p_code, "ALBEDO");
	if (!albedo_rhs.is_empty() && albedo_rhs.begins_with("vec3")) {
		float v[3] = { 1, 1, 1 };
		if (_parse_vec_literal(albedo_rhs, 3, v)) {
			r_prog.albedo = Color(v[0], v[1], v[2], r_prog.albedo.a);
		}
	}

	String em_rhs = _extract_rhs(p_code, "EMISSION");
	if (!em_rhs.is_empty() && em_rhs.begins_with("vec3")) {
		float v[3] = { 0, 0, 0 };
		if (_parse_vec_literal(em_rhs, 3, v)) {
			r_prog.emission = Color(v[0], v[1], v[2], 1.0f);
		}
	}

	float fval = 0.0f;
	String met_rhs = _extract_rhs(p_code, "METALLIC");
	if (!met_rhs.is_empty() && _parse_float_literal(met_rhs, fval)) {
		r_prog.metallic = fval;
	}
	String rough_rhs = _extract_rhs(p_code, "ROUGHNESS");
	if (!rough_rhs.is_empty() && _parse_float_literal(rough_rhs, fval)) {
		r_prog.roughness = fval;
	}
	String spec_rhs = _extract_rhs(p_code, "SPECULAR");
	if (!spec_rhs.is_empty() && _parse_float_literal(spec_rhs, fval)) {
		r_prog.specular = fval;
	}
	String nrm_rhs = _extract_rhs(p_code, "NORMAL_MAP_DEPTH");
	if (!nrm_rhs.is_empty() && _parse_float_literal(nrm_rhs, fval)) {
		r_prog.normal_scale = fval;
	}

	// Flag constructs that require approximation on fixed-function GX.
	if (p_code.contains("for (") || p_code.contains("for(") || p_code.contains("while (") || p_code.contains("while(")) {
		r_prog.has_approximations = true;
		r_prog.warnings.push_back("Loops cannot execute on fixed-function Wii GX TEV; using material approximation.");
	}
	if (p_code.contains("SCREEN_TEXTURE") || p_code.contains("hint_screen_texture")) {
		r_prog.has_approximations = true;
		r_prog.warnings.push_back("Screen-space refraction/post-processing is approximated on Wii GX.");
	}
	if (p_code.contains("DEPTH_TEXTURE") || p_code.contains("hint_depth_texture")) {
		r_prog.has_approximations = true;
		r_prog.warnings.push_back("Depth texture reads are not supported natively on Wii GX TEV.");
	}
}

WiiShaderTev::CompiledProgram WiiShaderTev::compile(const String &p_code) {
	CompiledProgram prog;
	prog.source_code = p_code;
	if (p_code.strip_edges().is_empty()) {
		prog.error_message = "Empty shader source.";
		return prog;
	}

	String clean = _strip_comments(p_code);
	_parse_shader_type(clean, prog);
	_parse_render_modes(clean, prog);
	_parse_uniforms(clean, prog);
	_parse_body_hints(clean, prog);

	// Sync well-known uniform defaults into top-level fields.
	const Variant *alb = prog.params.getptr("albedo");
	if (!alb) alb = prog.params.getptr("albedo_color");
	if (!alb) alb = prog.params.getptr("base_color");
	if (alb && alb->get_type() == Variant::COLOR) {
		prog.albedo = (Color)*alb;
	}
	const Variant *em = prog.params.getptr("emission");
	if (!em) em = prog.params.getptr("emission_color");
	if (em && em->get_type() == Variant::COLOR) {
		prog.emission = (Color)*em;
	}
	const Variant *uv_s = prog.params.getptr("uv_scale");
	if (uv_s && uv_s->get_type() == Variant::VECTOR2) {
		prog.uv_scale = (Vector2)*uv_s;
	}
	const Variant *uv_spd = prog.params.getptr("uv_scroll_speed");
	if (!uv_spd) uv_spd = prog.params.getptr("scroll_speed");
	if (uv_spd && uv_spd->get_type() == Variant::VECTOR2) {
		prog.uv_scroll_speed = (Vector2)*uv_spd;
		prog.uses_time = true;
	}

	_build_tev_stages(prog);
	prog.valid = true;
	return prog;
}

void WiiShaderTev::_build_tev_stages(CompiledProgram &r_prog) {
	r_prog.tev_stages.clear();
	r_prog.kcolors[0] = r_prog.albedo;
	r_prog.kcolors[1] = Color(r_prog.emission.r * r_prog.emission_energy,
			r_prog.emission.g * r_prog.emission_energy,
			r_prog.emission.b * r_prog.emission_energy, 1.0f);
	r_prog.kcolors[2] = Color(0.5f, 0.5f, 0.5f, 0.5f);
	r_prog.kcolors[3] = Color(r_prog.rim_amount, r_prog.rim_amount, r_prog.rim_amount, 1.0f);

	auto push_stage = [&](const TevStage &p_stage) {
		if (r_prog.tev_stages.size() < 16) {
			r_prog.tev_stages.push_back(p_stage);
		}
	};

	// Stage 0: Base texture * albedo kcolor0 (or raster color)
	{
		TevStage s;
		s.texcoord = 0;
		s.texmap = 0;
		s.channel = 0;
		s.color_a = TEV_CC_ZERO;
		s.color_b = TEV_CC_TEXC;
		s.color_c = TEV_CC_KONST;
		s.color_d = TEV_CC_ZERO;
		s.color_op = TEV_OP_ADD;
		s.alpha_a = TEV_CA_ZERO;
		s.alpha_b = TEV_CA_TEXA;
		s.alpha_c = TEV_CA_KONST;
		s.alpha_d = TEV_CA_ZERO;
		s.kcolor_sel = 0;
		s.comment = "base_tex * albedo";
		push_stage(s);
	}

	// Stage 1: Vertex color / lighting modulation (unless unshaded without vertex color)
	if (!r_prog.unshaded || r_prog.use_vertex_color) {
		TevStage s;
		s.texcoord = -1;
		s.texmap = -1;
		s.channel = 0;
		s.color_a = TEV_CC_ZERO;
		s.color_b = TEV_CC_CPREV;
		s.color_c = TEV_CC_RASC;
		s.color_d = TEV_CC_ZERO;
		s.alpha_a = TEV_CA_ZERO;
		s.alpha_b = TEV_CA_APREV;
		s.alpha_c = TEV_CA_RASA;
		s.alpha_d = TEV_CA_ZERO;
		s.comment = r_prog.unshaded ? "modulate vertex COLOR" : "modulate lighting/RASC";
		push_stage(s);
	}

	// Optional detail texture stage (texmap 1)
	if (r_prog.uses_detail_tex) {
		TevStage s;
		s.texcoord = 1;
		s.texmap = 1;
		s.channel = -1;
		if (r_prog.uses_mix) {
			s.color_a = TEV_CC_CPREV;
			s.color_b = TEV_CC_TEXC;
			s.color_c = TEV_CC_TEXA;
			s.color_d = TEV_CC_ZERO;
			s.comment = "detail_tex mix(prev, detail, detail.a)";
		} else {
			s.color_a = TEV_CC_ZERO;
			s.color_b = TEV_CC_CPREV;
			s.color_c = TEV_CC_TEXC;
			s.color_d = TEV_CC_ZERO;
			s.color_scale = 1; // 2x signed-style detail multiply
			s.comment = "detail_tex 2x modulate";
		}
		s.alpha_a = TEV_CA_ZERO;
		s.alpha_b = TEV_CA_ZERO;
		s.alpha_c = TEV_CA_ZERO;
		s.alpha_d = TEV_CA_APREV;
		push_stage(s);
	}

	// Optional toon/cel quantization approximation (compare R > 0.5 -> boost)
	if (r_prog.uses_step_or_toon) {
		TevStage s;
		s.texcoord = -1;
		s.texmap = -1;
		s.channel = 0;
		s.color_a = TEV_CC_HALF;
		s.color_b = TEV_CC_ONE;
		s.color_c = TEV_CC_RASC;
		s.color_d = TEV_CC_ZERO;
		s.color_op = TEV_OP_COMP_R8_GT;
		s.color_scale = 0;
		s.alpha_d = TEV_CA_APREV;
		s.kcolor_sel = 2;
		s.comment = "toon/step quantize";
		push_stage(s);
	}

	// Optional invert stage (1.0 - prev)
	if (r_prog.uses_invert) {
		TevStage s;
		s.texcoord = -1;
		s.texmap = -1;
		s.channel = -1;
		s.color_a = TEV_CC_CPREV;
		s.color_b = TEV_CC_ZERO;
		s.color_c = TEV_CC_ZERO;
		s.color_d = TEV_CC_ONE;
		s.color_op = TEV_OP_SUB; // 1.0 - CPREV
		s.alpha_d = TEV_CA_APREV;
		s.comment = "invert (1.0 - prev)";
		push_stage(s);
	}

	// Optional grayscale/luma approximation (dot via HALF blend)
	if (r_prog.uses_grayscale) {
		TevStage s;
		s.texcoord = -1;
		s.texmap = -1;
		s.channel = -1;
		s.color_a = TEV_CC_CPREV;
		s.color_b = TEV_CC_HALF;
		s.color_c = TEV_CC_HALF;
		s.color_d = TEV_CC_ZERO;
		s.alpha_d = TEV_CA_APREV;
		s.kcolor_sel = 2;
		s.comment = "desaturate/grayscale approx";
		push_stage(s);
	}

	// Optional rim / fresnel additive highlight
	if (r_prog.has_rim || r_prog.uses_fresnel) {
		TevStage s;
		s.texcoord = -1;
		s.texmap = -1;
		s.channel = 0;
		s.color_a = TEV_CC_ZERO;
		s.color_b = TEV_CC_KONST;
		s.color_c = TEV_CC_RASA;
		s.color_d = TEV_CC_CPREV;
		s.kcolor_sel = 3;
		s.alpha_d = TEV_CA_APREV;
		s.comment = "rim/fresnel additive";
		push_stage(s);
	}

	// Optional emission / glow additive stage
	if (r_prog.emission.r > 0.001f || r_prog.emission.g > 0.001f || r_prog.emission.b > 0.001f || r_prog.uses_emission_tex) {
		TevStage s;
		s.texcoord = r_prog.uses_emission_tex ? 2 : -1;
		s.texmap = r_prog.uses_emission_tex ? 2 : -1;
		s.channel = -1;
		s.color_a = TEV_CC_ZERO;
		s.color_b = r_prog.uses_emission_tex ? TEV_CC_TEXC : TEV_CC_KONST;
		s.color_c = TEV_CC_ONE;
		s.color_d = TEV_CC_CPREV;
		s.kcolor_sel = 1;
		s.alpha_d = TEV_CA_APREV;
		s.comment = r_prog.uses_emission_tex ? "add emission_tex" : "add emission kcolor1";
		push_stage(s);
	}
}

void WiiShaderTev::CompiledProgram::apply_gx_tev() const {
#ifdef WII_ENABLED
	if (!valid || tev_stages.is_empty()) {
		return;
	}
	int count = tev_stages.size();
	if (count > 16) {
		count = 16;
	}
	for (int k = 0; k < 4; k++) {
		GXColor kc;
		kc.r = (u8)CLAMP(kcolors[k].r * 255.0f, 0.0f, 255.0f);
		kc.g = (u8)CLAMP(kcolors[k].g * 255.0f, 0.0f, 255.0f);
		kc.b = (u8)CLAMP(kcolors[k].b * 255.0f, 0.0f, 255.0f);
		kc.a = (u8)CLAMP(kcolors[k].a * 255.0f, 0.0f, 255.0f);
		GX_SetTevKColor(GX_KCOLOR0 + k, kc);
	}
	GX_SetNumTevStages((u8)count);
	for (int i = 0; i < count; i++) {
		const TevStage &s = tev_stages[i];
		u8 stage_id = (u8)(GX_TEVSTAGE0 + i);
		u8 tc = (s.texcoord >= 0) ? (u8)(GX_TEXCOORD0 + s.texcoord) : GX_TEXCOORDNULL;
		u8 tm = (s.texmap >= 0) ? (u8)(GX_TEXMAP0 + s.texmap) : GX_TEXMAP_NULL;
		u8 ch = (s.channel >= 0) ? GX_COLOR0A0 : GX_COLORNULL;
		GX_SetTevOrder(stage_id, tc, tm, ch);
		GX_SetTevKColorSel(stage_id, (u8)(GX_TEV_KCSEL_K0 + (s.kcolor_sel & 3)));
		GX_SetTevKAlphaSel(stage_id, (u8)(GX_TEV_KASEL_K0_A + (s.kcolor_sel & 3)));
		GX_SetTevColorIn(stage_id, (u8)s.color_a, (u8)s.color_b, (u8)s.color_c, (u8)s.color_d);
		GX_SetTevColorOp(stage_id, (u8)s.color_op, GX_TB_ZERO, (u8)s.color_scale, s.color_clamp ? GX_TRUE : GX_FALSE, (u8)s.color_out);
		GX_SetTevAlphaIn(stage_id, (u8)s.alpha_a, (u8)s.alpha_b, (u8)s.alpha_c, (u8)s.alpha_d);
		GX_SetTevAlphaOp(stage_id, (u8)s.alpha_op, GX_TB_ZERO, (u8)s.alpha_scale, s.alpha_clamp ? GX_TRUE : GX_FALSE, (u8)s.alpha_out);
	}
#endif
}

String WiiShaderTev::CompiledProgram::dump_tev_ir() const {
	String out = String("WiiShaderTev IR (stages=") + itos(tev_stages.size()) + "):\n";
	for (int i = 0; i < tev_stages.size(); i++) {
		const TevStage &s = tev_stages[i];
		out += String("  [") + itos(i) + "] " + s.comment +
				" | tc=" + itos(s.texcoord) + " tm=" + itos(s.texmap) +
				" | c=(" + itos(s.color_a) + "," + itos(s.color_b) + "," + itos(s.color_c) + "," + itos(s.color_d) + ")" +
				" op=" + itos(s.color_op) + " k=" + itos(s.kcolor_sel) + "\n";
	}
	return out;
}

bool WiiShaderTev::compile_and_apply(const String &p_code, GXRendererWii::MaterialState &r_mat, double p_time_sec) {
	CompiledProgram prog = compile(p_code);
	if (!prog.valid) {
		return false;
	}
	prog.apply_to_material(r_mat, p_time_sec);
	return true;
}
