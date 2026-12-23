/**************************************************************************/
/*  wii_shader_tev.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#pragma once

#include "gx_renderer_wii.h"

#include "core/math/color.h"
#include "core/math/vector2.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "core/variant/variant.h"

// Translates Godot Shader Language (spatial / canvas_item) and GLSL-like
// snippets into Wii GX fixed-function MaterialState + TEV combiner settings.
//
// Because the Nintendo Wii GX GPU has no programmable vertex/fragment shaders,
// this translator extracts render_mode flags, uniform defaults, common built-in
// assignments (ALBEDO, EMISSION, ALPHA, ALPHA_SCISSOR_THRESHOLD, METALLIC,
// ROUGHNESS, SPECULAR, NORMAL_MAP_DEPTH, UV scroll/scale), and common TEV
// combine patterns so as many Godot shaders as possible render accurately on
// real Wii hardware.
class WiiShaderTev {
public:
	enum ShaderType {
		SHADER_SPATIAL = 0,
		SHADER_CANVAS_ITEM = 1,
		SHADER_PARTICLES = 2,
		SHADER_SKY = 3,
		SHADER_FOG = 4,
	};

	enum UniformType {
		UNIFORM_BOOL = 0,
		UNIFORM_INT = 1,
		UNIFORM_FLOAT = 2,
		UNIFORM_VEC2 = 3,
		UNIFORM_VEC3 = 4,
		UNIFORM_VEC4 = 5,
		UNIFORM_COLOR = 6,
		UNIFORM_SAMPLER2D = 7,
	};

	struct UniformInfo {
		String name;
		UniformType type = UNIFORM_FLOAT;
		Variant default_value;
		bool is_color = false;
		bool filter_nearest = false;
		bool repeat_disable = false;
		float hint_min = 0.0f;
		float hint_max = 1.0f;
	};

	// Hardware-aligned Wii GX TEV stage descriptor (up to 16 stages).
	enum TevColorArg {
		TEV_CC_CPREV = 0,
		TEV_CC_APREV = 1,
		TEV_CC_C0 = 2,
		TEV_CC_A0 = 3,
		TEV_CC_C1 = 4,
		TEV_CC_A1 = 5,
		TEV_CC_C2 = 6,
		TEV_CC_A2 = 7,
		TEV_CC_TEXC = 8,
		TEV_CC_TEXA = 9,
		TEV_CC_RASC = 10,
		TEV_CC_RASA = 11,
		TEV_CC_ONE = 12,
		TEV_CC_HALF = 13,
		TEV_CC_KONST = 14,
		TEV_CC_ZERO = 15,
	};

	enum TevAlphaArg {
		TEV_CA_APREV = 0,
		TEV_CA_A0 = 1,
		TEV_CA_A1 = 2,
		TEV_CA_A2 = 3,
		TEV_CA_TEXA = 4,
		TEV_CA_RASA = 5,
		TEV_CA_KONST = 6,
		TEV_CA_ZERO = 7,
	};

	enum TevOp {
		TEV_OP_ADD = 0,
		TEV_OP_SUB = 1,
		TEV_OP_COMP_R8_GT = 8,
		TEV_OP_COMP_R8_EQ = 9,
		TEV_OP_COMP_GR16_GT = 10,
		TEV_OP_COMP_RGB8_GT = 14,
	};

	enum TevReg {
		TEV_REG_PREV = 0,
		TEV_REG_0 = 1,
		TEV_REG_1 = 2,
		TEV_REG_2 = 3,
	};

	struct TevStage {
		int texcoord = 0; // 0..7 or -1 for none
		int texmap = 0;   // 0..7 or -1 for none
		int channel = 0;  // 0=COLOR0A0, -1=COLORNULL

		// Color equation: D + ((1-C)*A + C*B)  (or SUB variant)
		TevColorArg color_a = TEV_CC_ZERO;
		TevColorArg color_b = TEV_CC_ZERO;
		TevColorArg color_c = TEV_CC_ZERO;
		TevColorArg color_d = TEV_CC_CPREV;
		TevOp color_op = TEV_OP_ADD;
		int color_scale = 0; // 0=1x, 1=2x, 2=4x, 3=0.5x
		bool color_clamp = true;
		TevReg color_out = TEV_REG_PREV;

		// Alpha equation
		TevAlphaArg alpha_a = TEV_CA_ZERO;
		TevAlphaArg alpha_b = TEV_CA_ZERO;
		TevAlphaArg alpha_c = TEV_CA_ZERO;
		TevAlphaArg alpha_d = TEV_CA_APREV;
		TevOp alpha_op = TEV_OP_ADD;
		int alpha_scale = 0;
		bool alpha_clamp = true;
		TevReg alpha_out = TEV_REG_PREV;

		int kcolor_sel = 0; // 0..3 selects kcolor[0..3]
		String comment;
	};

	struct CompiledProgram {
		bool valid = false;
		ShaderType shader_type = SHADER_SPATIAL;
		String source_code;
		String error_message;

		// Extracted render modes
		bool unshaded = false;
		bool transparent = false;
		bool alpha_scissor = false;
		float alpha_scissor_threshold = 0.5f;
		int cull_mode = 0;       // 0=BACK, 1=FRONT, 2=NONE
		int blend_mode = 0;      // 0=OPAQUE, 1=ALPHA, 2=ADD, 3=MUL, 4=ALPHA_SCISSOR
		int depth_draw_mode = 0; // 0=OPAQUE_ONLY, 1=ALWAYS, 2=DISABLED
		bool no_depth_test = false;
		bool disable_fog = false;
		bool nearest_filter = false;
		bool use_vertex_color = false;
		bool toon_diffuse = false;
		bool toon_specular = false;
		bool has_rim = false;
		float rim_amount = 0.0f;
		float rim_tint = 0.5f;

		// TEV combiner & material defaults
		int tev_combine_mode = 0; // 0=MODULATE, 1=ADD, 2=BLEND, 3=DECAL, 4=REPLACE
		Color albedo = Color(1, 1, 1, 1);
		Color emission = Color(0, 0, 0, 0);
		float emission_energy = 1.0f;
		float metallic = 0.0f;
		float roughness = 1.0f;
		float specular = 0.5f;
		float normal_scale = 1.0f;
		Vector2 uv_scale = Vector2(1.0f, 1.0f);
		Vector2 uv_offset = Vector2(0.0f, 0.0f);
		Vector2 uv_scroll_speed = Vector2(0.0f, 0.0f);
		Vector2 detail_uv_scale = Vector2(1.0f, 1.0f);
		Vector2 detail_uv_offset = Vector2(0.0f, 0.0f);

		// Uniform table & live parameter overrides
		Vector<UniformInfo> uniforms;
		HashMap<String, Variant> params;

		// Generated Wii GX TEV pipeline (up to 16 hardware stages)
		Vector<TevStage> tev_stages;
		Color kcolors[4] = {
			Color(1, 1, 1, 1),
			Color(0, 0, 0, 1),
			Color(0.5f, 0.5f, 0.5f, 1),
			Color(1, 1, 1, 1),
		};
		bool uses_invert = false;
		bool uses_mix = false;
		bool uses_grayscale = false;
		bool uses_detail_tex = false;
		bool uses_emission_tex = false;
		bool uses_fresnel = false;
		bool uses_step_or_toon = false;

		// True if shader uses TIME-based animation (UV scroll, pulse, etc.)
		bool uses_time = false;
		// True if shader contains unsupported constructs (looping noise, custom raymarch, etc.)
		bool has_approximations = false;
		Vector<String> warnings;

		void set_param(const String &p_name, const Variant &p_value);
		Variant get_param(const String &p_name, const Variant &p_default = Variant()) const;

		// Apply compiled shader state + live uniform overrides + TIME animation
		// directly onto a GXRendererWii::MaterialState.
		void apply_to_material(GXRendererWii::MaterialState &r_mat, double p_time_sec = 0.0) const;

		// Program the Wii GX hardware TEV stages directly (no-op off Wii).
		void apply_gx_tev() const;

		// Return a human-readable dump of the generated TEV stage graph.
		String dump_tev_ir() const;
	};

	// Compile Godot shader code (or GLSL fragment/vertex snippet) into a TEV program.
	static CompiledProgram compile(const String &p_code);

	// Convenience helper: compile and immediately apply to a MaterialState.
	static bool compile_and_apply(const String &p_code, GXRendererWii::MaterialState &r_mat, double p_time_sec = 0.0);

private:
	static String _strip_comments(const String &p_code);
	static void _parse_shader_type(const String &p_code, CompiledProgram &r_prog);
	static void _parse_render_modes(const String &p_code, CompiledProgram &r_prog);
	static void _parse_uniforms(const String &p_code, CompiledProgram &r_prog);
	static void _parse_body_hints(const String &p_code, CompiledProgram &r_prog);
	static void _build_tev_stages(CompiledProgram &r_prog);
	static bool _parse_vec_literal(const String &p_expr, int p_count, float *r_out);
	static bool _parse_float_literal(const String &p_expr, float &r_out);
	static String _extract_rhs(const String &p_line, const String &p_lhs);
};
